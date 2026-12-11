/*
 * RecompLauncher's achievements (kernel/achievements.h), with the Recomp
 * Achievements library (third_party/rl_achievements, docs/SPEC.md there).
 *
 * The game's list on the launcher's side is a "native" PS3 list: each trophy
 * by its id, the platinum (id 0) left out. So all the game sends is:
 *
 *   - hello, once at start, as "dod3-recomp" (the game's id at RecompLauncher)
 *     and this build's version;
 *   - native_list, right after: each trophy's name, description and grade,
 *     read from the player's own TROPHY.TRP before connecting (so it goes as
 *     one message). The launcher fills a hosted list's missing names from it
 *     (and with no hosted list, it is the list): without it, a trophy shows
 *     as "Achievement <id>". The grade goes as a gamerscore the launcher
 *     brings onto its scale: bronze 10 -> 5 points, silver 25 -> 10, gold 50
 *     -> 25 (a hosted list's own points come first);
 *   - native <id> for each trophy as the game earns it (the platinum is not in
 *     the list and is not sent);
 *   - native <id> earlier for the trophies already earned before this start,
 *     once the game has registered its trophies (a few seconds into the boot):
 *     the launcher keeps those as Casual;
 *   - save_loaded when the game loads its save. Drakengard 3 loads its one
 *     save folder (every slot) once, at boot, through cellSaveDataAutoLoad2;
 *     a start with no save yet loads nothing and sends nothing;
 *   - casual "cheats" when a cheat of the launcher's Cheats tab is on (Final
 *     Song Auto-Play included). The cheats are set before the game starts
 *     and cannot be turned on while it runs, so this is decided once, at
 *     start.
 *
 * A thread reads the launcher's messages about 60 times a second (the only
 * one the game uses is "quiet": the launcher shows its own pop-up, so the
 * game's is left out). Nothing of this runs, and no handler is registered,
 * when RL_SESSION is not set.
 */
#include "kernel/achievements.h"

#ifdef DOD3_RL_ACHIEVEMENTS

#include "rl_achievements.h"
#include "trophy_host.h"   /* ps3recomp: the trophies the game earned before */
#include "ppu_recomp.h"
#include "ps3emu/nid.h"
#include "app_version.h"   /* gen/: DOD3_VER_MAJOR, ... */
#include "util.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

extern "C" {
typedef void (*hle_ctx_fn)(ppu_context*);
void ps3_hle_register_ctx(uint32_t nid, const char* name, hle_ctx_fn fn);
extern uint8_t* vm_base;
/* libs/system/cellSaveData.c. The two callbacks and the buffer are guest
 * addresses, passed through as the toolkit's own HLE adapter passes them. */
int32_t cellSaveDataAutoLoad2(uint32_t version, const char* dirName, uint32_t errDialog, void* setBuf,
                              void* funcStat, void* funcFile, uint32_t container, void* userdata);
extern const char* ppu_vfs_root;       /* runtime/ppu/ppu_fs.cpp: the folder holding PS3_GAME */
int32_t ps3_sysutil_language(void);    /* libs/system/cellSysutil.h: the language the trophies are read in */
}
bool dod3_cheats_any();   /* patches/cheats.cpp */

namespace {

std::atomic<bool> s_on{ false };      /* connected to the launcher */
bool s_preview = false;               /* DOD3_RL_ACH_PREVIEW=1 */
std::mutex s_mu;
bool s_sent[TROPHY_PACK_MAX];         /* sent as earned in this run */

/* The save's folder as cellSaveData.c finds it: $PS3_SAVEDATA_ROOT, else
 * $PS3_GAMEDATA_ROOT's savedata, else gamedata's beside the working folder. A
 * load with a PARAM.SFO there is a save loaded; without one the game starts
 * a new save. */
bool save_exists(const char* dir)
{
    std::filesystem::path root;
    if (const std::filesystem::path s = dod3::env_path("PS3_SAVEDATA_ROOT"); !s.empty())
        root = s;
    else if (const std::filesystem::path g = dod3::env_path("PS3_GAMEDATA_ROOT"); !g.empty())
        root = g / "dev_hdd0/home/00000001/savedata";
    else
        root = "./gamedata/dev_hdd0/home/00000001/savedata";
    std::error_code ec;
    return std::filesystem::exists(root / std::filesystem::u8path(dir) / "PARAM.SFO", ec);
}

/* cellSaveDataAutoLoad2(version, dirName, errDialog, setBuf, funcStat,
 * funcFile, container, userdata): the toolkit's, then the launcher is told
 * when it loaded a save. */
void save_auto_load2(ppu_context* ctx)
{
    const uint32_t dir = (uint32_t)ctx->gpr[4];
    char name[64] = { 0 };
    for (int i = 0; dir && i < 63 && vm_base[dir + i]; i++) name[i] = (char)vm_base[dir + i];
    const bool had = name[0] && save_exists(name);
    const int32_t rc = cellSaveDataAutoLoad2(
        (uint32_t)ctx->gpr[3], (const char*)(uintptr_t)dir, (uint32_t)ctx->gpr[5],
        (void*)(uintptr_t)(uint32_t)ctx->gpr[6], (void*)(uintptr_t)(uint32_t)ctx->gpr[7],
        (void*)(uintptr_t)(uint32_t)ctx->gpr[8], (uint32_t)ctx->gpr[9], (void*)(uintptr_t)(uint32_t)ctx->gpr[10]);
    ctx->gpr[3] = (uint64_t)(int64_t)rc;
    if (rc == 0 && had) {
        fprintf(stderr, "[achievements] save loaded (%s)\n", name);
        rl_ach_save_loaded();
    }
}

/* The trophies' names for the launcher (native_list), from the pack the game
 * will register: found the way sceNpTrophy finds it ($PS3_VFS_ROOT, the
 * folder holding PS3_GAME, the working folder) and read in the same
 * language. Before rl_ach_init, so the library sends them as one message once
 * it connects (each define after that sends the whole list again). */
void define_names()
{
    const char* dirs[3];
    int n = 0;
    if (const char* e = getenv("PS3_VFS_ROOT"); e && *e) dirs[n++] = e;
    if (ppu_vfs_root && *ppu_vfs_root) dirs[n++] = ppu_vfs_root;
    dirs[n++] = ".";
    for (int i = 0; i < n; i++) {
        char path[1024];
        if (trophy_pack_find(dirs[i], "NPWR04682_00", path, sizeof path) != 0 &&
            trophy_pack_find(dirs[i], nullptr, path, sizeof path) != 0)
            continue;
        TrophyPack* pk = trophy_pack_load(path, (int)ps3_sysutil_language());
        if (!pk) continue;
        int k = 0;
        for (int id = 1; id < TROPHY_PACK_MAX; id++) {   /* the platinum (0) is not in the list */
            const TrophyPackTrophy* t = trophy_pack_trophy(pk, id);
            if (!t || t->grade == 'P') continue;
            const uint32_t gamerscore = t->grade == 'G' ? 50 : t->grade == 'S' ? 25 : 10;
            rl_ach_native_define((uint32_t)id, t->name, t->detail, gamerscore);
            k++;
        }
        fprintf(stderr, "[achievements] %d trophy names (%s) for the launcher's list, from %s\n", k,
                pk->language_file, path);
        trophy_pack_free(pk);
        return;
    }
    fprintf(stderr, "[achievements] no trophy pack found: the launcher has the trophies' numbers only\n");
}

/* The trophies earned before this start, once the game has registered them. */
bool send_earlier()
{
    TrophyUnlocks u;
    if (trophy_host_snapshot(nullptr, &u) != 0) return false;   /* not registered yet */
    int n = 0;
    std::lock_guard<std::mutex> lk(s_mu);
    for (int id = 1; id < TROPHY_PACK_MAX; id++)
        if (u.unlocked[id] && !s_sent[id]) {
            rl_ach_native_earlier((uint32_t)id);
            n++;
        }
    fprintf(stderr, "[achievements] %d trophies earned before, sent as earlier\n", n);
    return true;
}

void reader()
{
    bool earlier = false;
    for (unsigned tick = 0; rl_ach_connected(); tick++) {
        rl_ach_frame();
        if (!earlier && tick % 30 == 0) earlier = send_earlier();
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    fprintf(stderr, "[achievements] the launcher closed the channel\n");
    s_on.store(false);
}

}  // namespace

void dod3_achievements_start()
{
#ifdef __ANDROID__
    /* RecompLauncher for Android opens the app with RL_SESSION as an extra of
     * its intent ("tcp:<port>:<key>", a port on the device), not in the
     * environment: rl_ach_init reads it through SDL's activity, and does
     * nothing when there is none. The connection needs the INTERNET
     * permission (tools/package_android.sh). */
    const char* session = getenv("RL_SESSION");
    const bool from_env = session && *session;
#else
    const char* session = getenv("RL_SESSION");
    if (!session || !*session) return;
#endif
    char ver[32];
    snprintf(ver, sizeof ver, "%d.%d.%d", DOD3_VER_MAJOR, DOD3_VER_MINOR, DOD3_VER_PATCH);
    rl_ach_set_info("dod3-recomp", ver);
    define_names();   /* before the connection: one native_list, right after hello */
    if (!rl_ach_init("ps3", nullptr, nullptr)) {
#ifdef __ANDROID__
        if (from_env)
#endif
        fprintf(stderr, "[achievements] RL_SESSION is set, but the launcher's pipe did not answer\n");
        return;
    }
    const char* p = getenv("DOD3_RL_ACH_PREVIEW");
    s_preview = p && atoi(p) == 1;
    s_on.store(true);
    fprintf(stderr, "[achievements] connected to RecompLauncher\n");
    if (dod3_cheats_any()) {
        fprintf(stderr, "[achievements] a cheat is on: this run's trophies count as Casual\n");
        rl_ach_casual("cheats");
    }
    std::thread(reader).detach();
}

void dod3_achievements_hle()
{
    if (!s_on.load()) return;
    ps3_hle_register_ctx(ps3_compute_nid("cellSaveDataAutoLoad2"), "cellSaveDataAutoLoad2", save_auto_load2);
}

void dod3_achievements_trophy(int id, bool preview)
{
    if (!s_on.load() || id <= 0 || id >= TROPHY_PACK_MAX) return;   /* the platinum is not in the list */
    if (preview && !s_preview) return;
    {
        std::lock_guard<std::mutex> lk(s_mu);
        s_sent[id] = true;
    }
    rl_ach_native((uint32_t)id);
}

bool dod3_achievements_quiet()
{
    return s_on.load() && rl_ach_quiet_toasts();
}

#else   /* built without the library (a console): nothing to talk to */

void dod3_achievements_start() {}
void dod3_achievements_hle() {}
void dod3_achievements_trophy(int, bool) {}
bool dod3_achievements_quiet() { return false; }

#endif
