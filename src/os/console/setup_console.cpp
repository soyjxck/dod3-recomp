/*
 * A games console: the title's two folders, and the game in them.
 *
 * The counterpart of os/win32/setup_win.cpp, os/macos/setup_mac.mm and
 * os/linux/setup_linux.cpp where there is no window to set anything up in
 * (PS3RECOMP_HOST_CONSOLE: ps3recomp's runtime/platform/host_console.h). A
 * console gives a title no current folder to fall back on, so everything here
 * is a whole path under one of two folders:
 *
 * The CONTENT folder: what the title was shipped with and the game that was
 * put beside it before it ran. It may be a package or a mounted image, and
 * nothing is ever written under it.
 *
 *   dod3.default.ini                the settings the title comes with
 *   shaders/override/               the port's own post-processing shader
 *   game/disc/                      the installed game, as the setup lays it
 *   elf/EBOOT_101.ELF               out on a computer (src/install/install.h),
 *                                   copied over or packed in: nothing is
 *                                   installed here
 *
 * The DATA folder: everything the title writes.
 *
 *   dod3.ini                        the settings (see below)
 *   dod3.log                        the log, where the console keeps one
 *   gamedata/                       the saves (dev_hdd0/home/00000001/
 *                                   savedata), the trophies, the sound
 *                                   decoder's stand-in
 *   game/disc/game/BLES00000DATA/   the game's own install of its data: what
 *                                   it writes there itself (below)
 *   game/patch101/                  the game's script package with the
 *                                   Settings pages added, made at a first start
 *   hdd1/                           the game's cache partition
 *   cache/spirv/                    the game's shaders, translated once
 *   radv-shader-cache/              the Vulkan driver's own cache
 *
 * They are one folder where the console lets a title write beside its files
 * (a PlayStation 5 title run from a folder) and two where it does not; the
 * code below is the same for both. Where they are two, the game may also be
 * in the data folder instead of the content (a PlayStation 4: the package
 * holds the port alone, and the game is copied to /data/dod3 once).
 *
 * The game-data install. On first boot the game copies COOKEDSOUND and
 * COOKEDPS3 (5 GB) from the disc to /dev_hdd0/game/BLES00000DATA, and a
 * computer's setup makes them links onto the disc's folders instead
 * (dod3setup::gamedata_layout). A console has no links, its content may be
 * read-only, and a title's writing is slow: so there the two folders are not
 * on the disk at all. The port's file layer (src/kernel/mods.cpp) answers
 * every path in them with the disc's own file, and sends the rest of the
 * BLES00000DATA tree -- the few small files the game does write there -- to
 * the data folder.
 *
 * The settings. There is no launcher to write dod3.ini, so:
 *   - the title comes with dod3.default.ini (src/os/console/dod3.ini, which
 *     tools/package_ps5.sh puts beside the executable under that name), every
 *     line a setting that means something on a console. When the data folder
 *     has no dod3.ini, the first start makes it from that file. The title
 *     never ships a dod3.ini itself: a new version is copied over the old
 *     folder, and must not overwrite the player's settings;
 *   - the game's own Settings menu (Graphics, System, Advanced Graphics and
 *     Picture Settings: src/ui/settings_menu.cpp) writes the data folder's
 *     file, and makes it when it is missing;
 *   - it is a text file: fetched, edited and sent back.
 * Without the file the game runs on its defaults.
 *
 * With the game missing the title says what it looked for (in the log: no
 * frame has been shown yet) and ends.
 */
#include "install/device.h"    /* the device setup's platform side, at the end of this file */
#include "install/install.h"
#include "lang.h"
#include "ui/ui.h"             /* the launcher, the device setup */
#include "util.h"

#include "host_console.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/vfs.h>   /* statfs (the write test, under a console's rules on Linux) */
#endif
#include <chrono>
#include <string>
#include <system_error>
#include <vector>

#ifndef PS3RECOMP_HOST_CONSOLE
#error "src/os/console is for a console build (the runtime's PS3RECOMP_CONSOLE)"
#endif

void dod3_vfs_data_root(const char* dir);   /* src/kernel/mods.cpp */

namespace {

std::string s_content, s_data;   /* the two folders, without the slash at their ends */

std::string trimmed(const char* dir)
{
    std::string s = dir ? dir : "";
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    return s;
}

std::string in_content(const char* rel) { return s_content + "/" + rel; }
std::string in_data(const char* rel) { return s_data + "/" + rel; }

}  // namespace

/* The title's content folder, without the slash at its end. */
extern "C" const char* dod3_console_content_dir(void)
{
    if (s_content.empty()) s_content = trimmed(ps3_console_content_dir());
    return s_content.c_str();
}

/* The title's data folder, without the slash at its end. */
extern "C" const char* dod3_console_data_dir(void)
{
    if (s_data.empty()) s_data = trimmed(ps3_console_data_dir());
    return s_data.c_str();
}

/* The folder the game is in, or goes into: the content when the game is there,
 * or when content and data are one folder; else the data folder. That is a
 * PlayStation 4's: its package is read-only (/app0) and holds the port alone,
 * and the game is copied to /data/dod3, or installed there by the device
 * setup, beside what the title writes; an update of the port is then a small
 * package that leaves the game alone. Asked once: a game installed later goes
 * where this said. */
extern "C" const char* dod3_console_game_dir(void)
{
    using namespace dod3setup;
    static std::string s_game;
    if (s_game.empty()) {
        const std::string content = dod3_console_content_dir(), data = dod3_console_data_dir();
        s_game = content;
        if (content != data && !installed(fs::u8path(content)).ready()) s_game = data;
    }
    return s_game.c_str();
}

/* The settings the title comes with, the first time: dod3.ini is made from
 * dod3.default.ini. (A title packed before that name has a dod3.ini of its
 * own, which is used when it is not the data folder's file.) Before the
 * launcher, which shows and writes the file. */
extern "C" void dod3_console_settings(void)
{
    using namespace dod3setup;
    std::error_code ec;
    const fs::path content = fs::u8path(dod3_console_content_dir());
    const fs::path data = fs::u8path(dod3_console_data_dir());
    if (fs::exists(data / "dod3.ini", ec)) return;
    fs::path from;
    if (fs::exists(content / "dod3.default.ini", ec)) from = content / "dod3.default.ini";
    else if (s_content != s_data && fs::exists(content / "dod3.ini", ec)) from = content / "dod3.ini";
    if (from.empty()) return;
    fs::copy_file(from, data / "dod3.ini", ec);
    fprintf(stderr, "[setup] dod3.ini: %s %s\n", ec ? "could not be made from" : "made from", dod3::utf8(from).c_str());
}

/* What is shown before the game (on the console's display: ui_console.cpp).
 * With no game to start yet, the device setup (src/ui/device_setup.cpp): it
 * installs the game from the player's own files in the title's install
 * folder or on a USB drive, and its Play starts the game. Else the launcher
 * (src/ui/launcher.cpp), at every start unless dod3.ini says DOD3_LAUNCHER =
 * 0, and then too when R1 is held as the title starts; its Game Files entry
 * opens the device setup again, for DLC. 0 to start the game, nonzero to end
 * the title. Their Vulkan objects are all gone again when this returns,
 * before the game's renderer makes its own. */
extern "C" int dod3_console_launcher(void)
{
    using namespace dod3setup;
    /* (the game's folder: the content, or a PlayStation 4's data folder) */
    const fs::path base = fs::u8path(dod3_console_game_dir());
    ps3_console_pad pad;
    const bool r1 = ps3_console_pad_read(0, &pad) && (pad.buttons & PS3_CONSOLE_PAD_R1);
    /* the install folder is there from the first start on, whichever page
     * opens: the player's files go into it from outside the title */
    std::error_code ec;
    fs::create_directories(base / "install", ec);
    if (!installed(base).ready()) {
        fprintf(stderr, "[setup] the game is not installed yet: the device setup, in %s\n", dod3::utf8(base).c_str());
        const int r = run_device_setup(base);
        fprintf(stderr, "[setup] the device setup: %s\n", r == 0 ? "Play" : r < 0 ? "no picture" : "Quit");
        return r == 0 ? 0 : 1;
    }
    if (!launcher_wanted(r1)) return 0;
    fprintf(stderr, "[setup] the launcher\n");
    const int r = run_launcher_loop(base);
    fprintf(stderr, "[setup] the launcher: %s\n", r == 0 ? "Play" : "Quit");
    return r == 0 ? 0 : 1;   /* (ui/setup_shared.h: kPlay is 0) */
}

/* 0 to start the game: it is in the content folder, the data folder is laid
 * out, and the runtime has been told where everything is (a variable already
 * set is left: a test's). Nonzero when the game is not there, the reason
 * logged. */
extern "C" int dod3_console_setup(void)
{
    using namespace dod3setup;
    std::error_code ec;
    const fs::path content = fs::u8path(dod3_console_content_dir());
    const fs::path data = fs::u8path(dod3_console_data_dir());
    const bool one = s_content == s_data;
    fprintf(stderr, "[setup] the title's content: %s\n", s_content.c_str());
    fprintf(stderr, "[setup] the title's data:    %s%s\n", s_data.c_str(), one ? " (the same folder)" : "");

    /* Where the game is: in the content (a folder with the game copied in, or a
     * package with the game packed in), or else in the data folder
     * (dod3_console_game_dir, above). */
    const std::string game_s = dod3_console_game_dir();
    const fs::path game_dir = fs::u8path(game_s);
    const auto in_game = [&](const char* rel) { return game_s + "/" + rel; };
    const Status have = installed(game_dir);
    if (!have.ready()) {
        fprintf(stderr,
                "[setup] the game is not in the title's folder. It is installed on a computer (the Windows, macOS\n"
                "[setup] or Linux release's setup) and its files copied or packed in, or by the title's own setup:\n"
                "[setup]   %s   %s\n"
                "[setup]   %s   %s\n"
                "[setup]   %s   %s\n",
                in_game("game/disc/PS3_GAME").c_str(), have.disc ? "found" : "MISSING (the disc's files)",
                in_game("game/disc/game/BLES00000").c_str(),
                have.update || !update_required() ? "found" : "MISSING (the 1.01 update)",
                in_game(eboot_path()).c_str(), have.eboot ? "found" : "MISSING (the game's executable)");
        return 1;
    }
    if (game_dir != content)
        fprintf(stderr, "[setup] the game: in the data folder, %s\n", game_s.c_str());

    /* the data folder's layout; each of these is small */
    const fs::path gamedata_install = data / "game/disc/game/BLES00000DATA";
    const fs::path cooked = gamedata_install / "USRDIR/FIOS-UNREALENGINE3/SQEX03GAME";
    for (const fs::path& d : { data / "gamedata", data / "cache", data / "hdd1", data / "radv-shader-cache",
                               /* (the two folders the file layer answers with the disc's: here so
                                * that a listing of the folder above them shows them) */
                               cooked / "COOKEDSOUND", cooked / "COOKEDPS3" }) {
        fs::create_directories(d, ec);
        if (!fs::is_directory(d, ec)) {
            fprintf(stderr, "[setup] the title's data folder cannot be written: %s could not be made\n",
                    dod3::utf8(d).c_str());
            return 1;
        }
    }
    if (!fs::exists(gamedata_install / "ICON0.PNG", ec))
        fs::copy_file(game_dir / "game/disc/PS3_GAME/ICON0.PNG", gamedata_install / "ICON0.PNG", ec);

    /* the game is read from where it is (above)... */
    dod3_setenv("PS3_VFS_ROOT", in_game("game/disc").c_str(), 0);
    /* ...and what it writes goes to the data: the saves (<this>/dev_hdd0/home/
     * 00000001/savedata) and the trophies, */
    dod3_setenv("PS3_GAMEDATA_ROOT", in_data("gamedata").c_str(), 0);
    /* its cache partition (/dev_hdd1), */
    dod3_setenv("PS3_HDD1_ROOT", in_data("hdd1").c_str(), 0);
    /* what it writes under its game tree (the file layer's rules, above), */
    dod3_vfs_data_root(in_data("game/disc").c_str());
    /* the script package the port makes (src/patches/menu_patch.cpp), */
    dod3_setenv("DOD3_MENU_OVERLAY_DIR", in_data("game/patch101").c_str(), 0);
    /* and the Vulkan driver's cache of compiled pipelines (Mesa's; a
     * PlayStation 5's driver would put it in the content otherwise). */
    dod3_setenv("MESA_SHADER_CACHE_DIR", in_data("radv-shader-cache").c_str(), 0);
    /* A list of the game's pipelines, if the title's content has one (the
     * draw engine's guest list, docs/CONSOLES.md): built from the first second
     * on, in the background, instead of as each is first drawn. */
    if (fs::exists(content / "shaders/guest/guest_pipelines.txt", ec))
        dod3_setenv("RSX_GUEST_PREWARM", in_content("shaders/guest").c_str(), 0);
    else if (fs::exists(game_dir / "shaders/guest/guest_pipelines.txt", ec))
        dod3_setenv("RSX_GUEST_PREWARM", in_game("shaders/guest").c_str(), 0);
    /* (Mesa lets that cache grow to 1 GB; a console's data folder may have a
     * fixed size, tools/package_ps5.sh: half of that) */
    dod3_setenv("MESA_SHADER_CACHE_MAX_SIZE", "512M", 0);
    return 0;
}

/* ---- the device setup's platform side (install/device.h) ---------------------
 * A console: the install folder is `install` in the title's folder, where an
 * FTP program or the console's file manager puts the player's files, and it
 * is the only place looked in by itself. There is no picker of the system's:
 * the pages' own folder list starts from the title's folder and from where
 * the console mounts USB drives. */
namespace dod3setup {

bool device_mode() { return true; }

namespace {
/* where a console mounts USB drives, if a title sees them at all */
std::vector<Place> usb_places()
{
    std::vector<Place> v;
#if defined(__PROSPERO__) || defined(__ORBIS__)
    for (int i = 0; i < 8; i++)
        v.push_back({ fs::path("/mnt/usb" + std::to_string(i)), dod3::trf("USB drive {1}", i + 1) });
#endif
    return v;
}
}  // namespace

std::vector<ScanRoot> device_roots(const fs::path& base)
{
    std::error_code ec;
    const fs::path own = base / "install";
    fs::create_directories(own, ec);
    return { { own, dod3::tr("Install folder"), true, 2, 0 } };
}

namespace {
/* The title's id in its sce_sys/param.json ("titleId": "PPSA93100"); "" when
 * the text names none. */
std::string param_title_id(const std::string& json)
{
    const size_t key = json.find("\"titleId\"");
    if (key == std::string::npos) return std::string();
    const size_t colon = json.find(':', key + 9);
    const size_t open = colon == std::string::npos ? colon : json.find('"', colon + 1);
    const size_t close = open == std::string::npos ? open : json.find('"', open + 1);
    if (close == std::string::npos) return std::string();
    const std::string id = json.substr(open + 1, close - open - 1);
    for (const char c : id)
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return std::string();
    return id;
}

/* A path in the title's folder as the player finds it from outside the
 * title. A PlayStation 5 title sees its folder as /app0 whatever it is; an
 * FTP program and the console's file managers see it where the loader took
 * it from, which the title is not told. That is /data/homebrew/<the title's
 * id> where the title was copied as docs/CONSOLES.md says, and it is the
 * path given here. Any other path is the player's too. */
std::string seen_from_outside(const std::string& path, const std::string& title_id)
{
    if (path.compare(0, 6, "/app0/") != 0 || title_id.empty()) return path;
    return "/data/homebrew/" + title_id + path.substr(5);
}

std::string read_text(const fs::path& p)
{
    std::string s;
    if (FILE* f = dod3::open_file(p, "rb")) {
        char buf[4096];
        for (size_t n; s.size() < (1u << 16) && (n = fread(buf, 1, sizeof buf, f)) > 0;) s.append(buf, n);
        fclose(f);
    }
    return s;
}
}  // namespace

InstallFolder device_install_folder(const fs::path& base)
{
    const fs::path own = base / "install";
    return { own, seen_from_outside(dod3::utf8(own), param_title_id(read_text(base / "sce_sys/param.json"))) };
}

uint64_t device_free_bytes(const fs::path& base) { return free_bytes(base); }

bool device_can_pick(DevicePick) { return false; }
bool device_pick_start(DevicePick) { return false; }
PickState device_pick_poll(std::vector<fs::path>*) { return PickState::Cancelled; }

std::vector<Place> device_places(const fs::path& base)
{
    std::error_code ec;
    std::vector<Place> v = { { base, dod3::tr("The game's folder") } };
    for (const Place& p : usb_places())
        if (fs::is_directory(p.id, ec)) v.push_back(p);
#if !defined(__PROSPERO__) && !defined(__ORBIS__)
    v.push_back({ fs::path("/"), dod3::tr("This device") });   /* a console's rules on a computer (hosttest) */
#endif
    return v;
}

bool device_may_delete(const fs::path&, bool own) { return own; }
std::string device_pick_hint(DevicePick) { return std::string(); }
/* While installing: a console holds a title's own writing back once it has
 * written a gigabyte or so (docs/CONSOLES.md), which the page's "a few
 * minutes" does not allow for. Said where it is so (and under a console's
 * rules on a computer, so the line is seen in its tests). */
std::string device_note(DevicePage page)
{
    if (page != DevicePage::Installing) return std::string();
    return dod3::tr("A console writes slowly after the first gigabyte: installing the whole game here can take hours. "
                    "Keep the console on until it is done.");
}
void device_keep_awake(bool) {}   /* a console does not sleep under a running title */
float device_density() { return 0; }

int device_selftest()
{
    int bad = 0;
    auto check = [&](bool ok, const char* what) {
        printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
        bad += !ok;
    };
    const std::string json = "{\n  \"masterVersion\": \"01.00\",\n  \"titleId\": \"PPSA93100\",\n  \"versionFileUri\": \"\"\n}\n";
    check(param_title_id(json) == "PPSA93100", "param.json: the title's id");
    check(param_title_id("{ \"titleId\" : \"ABCD12345\" }") == "ABCD12345", "param.json: spaces around the colon");
    check(param_title_id("{ \"contentId\": \"UP9000-PPSA93100_00-X\" }").empty(), "param.json: no title id");
    check(param_title_id("{ \"titleId\": \"../etc\" }").empty(), "param.json: an id that is not one");
    check(param_title_id("{ \"titleId\": \"PPSA93100").empty(), "param.json: cut off");
    check(seen_from_outside("/app0/install", "PPSA93100") == "/data/homebrew/PPSA93100/install",
          "the install folder as an FTP program shows it");
    check(seen_from_outside("/app0/install", "") == "/app0/install", "no title id: the path as the title sees it");
    check(seen_from_outside("/app0install", "PPSA93100") == "/app0install", "a folder that only begins like /app0");
    check(seen_from_outside("/download0/install", "PPSA93100") == "/download0/install", "another folder is left as it is");

    /* a made-up title folder: the install folder is made, is the only root
     * and the scan's own; the folder list starts at the title's folder */
    std::error_code ec;
    const fs::path top = fs::temp_directory_path(ec) / ("dod3-selftest-console-" + std::to_string((unsigned long long)dod3_now_us()));
    const fs::path base = top / "title";
    fs::create_directories(base / "sce_sys", ec);
    if (FILE* f = dod3::open_file(base / "sce_sys/param.json", "wb")) {
        fwrite(json.data(), 1, json.size(), f);
        fclose(f);
    }
    const std::vector<ScanRoot> roots = device_roots(base);
    check(roots.size() == 1 && roots[0].id == base / "install" && roots[0].own, "the install folder is the only place looked in");
    check(fs::is_directory(base / "install", ec), "the install folder is made");
    const InstallFolder folder = device_install_folder(base);
    check(folder.id == base / "install" && folder.shown == dod3::utf8(base / "install"),
          "a title folder that is not /app0 is shown as it is");
    const std::vector<Place> places = device_places(base);
    check(!places.empty() && places[0].id == base, "the folder list starts at the title's folder");
    check(!device_can_pick(DevicePick::Folder) && !device_can_pick(DevicePick::Files), "no pickers of the system's");
    check(device_may_delete(base / "install/a.pkg", true) && !device_may_delete(top / "elsewhere/a.pkg", false),
          "only what lies in the install folder may be deleted");
#if defined(__PROSPERO__)
    check(device_free_bytes(base) == 0, "the free space is not known (install.h: free_bytes)");
#else
    check(device_free_bytes(base) > 0, "free space where the game is installed to");
#endif
    fs::remove_all(top, ec);
    return bad;
}

}  // namespace dod3setup

/* ---- the write test -----------------------------------------------------------
 * A measurement, started by hand: with a file named writetest.txt in the
 * title's data folder (put there by FTP), the next start first writes 2 GiB,
 * 8 MiB at a time (the installer's piece), into the title's folder as the
 * console's file system names it (/data/homebrew/<the title's id>), when the
 * title can reach it, then into the data folder (/app0 for a title run from
 * its folder). Each is timed every 256 MiB, without and with the fsync at its
 * end, and deleted afterwards; the free space is logged each way it can be
 * asked. Then writetest.txt is removed and the game starts as always. Removing
 * writetest.txt while the test runs stops it. Its lines in the log begin with
 * [writetest]. */
namespace dod3setup {
namespace {

constexpr uint64_t kTestPiece = 8ull << 20, kTestStep = 256ull << 20, kTestSize = 2048ull << 20;

double seconds_since(std::chrono::steady_clock::time_point t)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

double mib_per_s(uint64_t bytes, double s) { return s > 0 ? bytes / 1048576.0 / s : 0; }

bool file_there(const std::string& p)
{
    struct stat st;   /* (access() is refused to a PlayStation 5 title) */
    return stat(p.c_str(), &st) == 0;
}

void log_space(const std::string& dir)
{
    std::error_code ec;
    const fs::space_info s = fs::space(fs::u8path(dir), ec);
    if (ec)
        fprintf(stderr, "[writetest] %s: fs::space: %s\n", dir.c_str(), ec.message().c_str());
    else
        fprintf(stderr, "[writetest] %s: fs::space: %.2f GiB available, %.2f GiB free of %.2f GiB\n", dir.c_str(),
                s.available / 1073741824.0, s.free / 1073741824.0, s.capacity / 1073741824.0);
#if defined(__linux__)
    struct statfs f;
    if (statfs(dir.c_str(), &f) != 0)
        fprintf(stderr, "[writetest] %s: statfs: %s\n", dir.c_str(), strerror(errno));
    else
        fprintf(stderr, "[writetest] %s: statfs: %.2f GiB available (%llu blocks of %llu bytes)\n", dir.c_str(),
                (double)f.f_bavail * f.f_bsize / 1073741824.0, (unsigned long long)f.f_bavail,
                (unsigned long long)f.f_bsize);
#elif defined(__PROSPERO__)
    fprintf(stderr, "[writetest] %s: statfs: not open to a title (only libkernel_sys exports it); statvfs, which "
                    "fs::space asks, is the platform layer's stand-in: 16 GiB free on every disk\n", dir.c_str());
#endif
}

/* 2 GiB into a new file in dir, then the file deleted. false when the test
 * was stopped (writetest.txt removed). */
bool write_leg(const std::string& dir, const char* name, const std::string& switch_file, const std::vector<char>& buf)
{
    const std::string path = dir + "/" + name;
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        fprintf(stderr, "[writetest] %s cannot be made: %s\n", path.c_str(), strerror(errno));
        return true;
    }
    fprintf(stderr, "[writetest] %s: %llu MiB, %llu MiB a write\n", path.c_str(),
            (unsigned long long)(kTestSize >> 20), (unsigned long long)(kTestPiece >> 20));
    const auto start = std::chrono::steady_clock::now();
    auto step = start;
    uint64_t done = 0;
    int err = 0;
    bool stopped = false;
    while (done < kTestSize && !err) {
        if (!file_there(switch_file)) {
            stopped = true;
            break;
        }
        for (size_t off = 0; off < kTestPiece;) {
            const ssize_t n = write(fd, buf.data() + off, kTestPiece - off);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) {
                err = n < 0 ? errno : EIO;
                break;
            }
            off += (size_t)n;
        }
        if (err) break;
        done += kTestPiece;
        if (done % kTestStep == 0) {
            fprintf(stderr, "[writetest]   %5llu MiB  %7.1f MiB/s for these 256 MiB, %7.1f MiB/s so far, %.1f s\n",
                    (unsigned long long)(done >> 20), mib_per_s(kTestStep, seconds_since(step)),
                    mib_per_s(done, seconds_since(start)), seconds_since(start));
            step = std::chrono::steady_clock::now();
        }
    }
    const double written = seconds_since(start);
    double synced = written;
    if (!err && !stopped) {
        if (fsync(fd) != 0) fprintf(stderr, "[writetest]   fsync: %s\n", strerror(errno));
        synced = seconds_since(start);
    }
    close(fd);
    if (err)
        fprintf(stderr, "[writetest]   the write failed after %llu MiB: %s\n", (unsigned long long)(done >> 20),
                strerror(err));
    else if (stopped)
        fprintf(stderr, "[writetest]   stopped after %llu MiB: writetest.txt was removed\n",
                (unsigned long long)(done >> 20));
    else
        fprintf(stderr,
                "[writetest]   %llu MiB: %.1f s, %.1f MiB/s without the fsync; %.1f s, %.1f MiB/s with it "
                "(the fsync %.2f s)\n",
                (unsigned long long)(done >> 20), written, mib_per_s(done, written), synced,
                mib_per_s(done, synced), synced - written);
    const bool gone = unlink(path.c_str()) == 0 || !file_there(path);
    fprintf(stderr, "[writetest]   %s %s\n", path.c_str(), gone ? "deleted" : "COULD NOT BE DELETED");
    return !stopped;
}

}  // namespace
}  // namespace dod3setup

extern "C" void dod3_console_writetest(void)
{
    using namespace dod3setup;
    const std::string data = dod3_console_data_dir();
    const std::string switch_file = data + "/writetest.txt";
    if (!file_there(switch_file)) return;
    fprintf(stderr, "[writetest] %s is there: the write test (remove the file to stop it)\n", switch_file.c_str());
    const std::string id =
        param_title_id(read_text(fs::u8path(dod3_console_content_dir()) / "sce_sys/param.json"));
    const std::string real = id.empty() ? std::string() : "/data/homebrew/" + id;
    struct stat st;
    const int found = real.empty() ? -1 : stat(real.c_str(), &st);
    const int why = errno;
    const bool reachable = found == 0 && S_ISDIR(st.st_mode);
    if (real.empty())
        fprintf(stderr, "[writetest] no title id in sce_sys/param.json: the title's folder by its own name is not known\n");
    else if (!reachable)
        fprintf(stderr, "[writetest] %s cannot be reached from the title (%s): only the data folder is measured\n",
                real.c_str(), found == 0 ? "not a folder" : strerror(why));
    log_space(data);
    log_space("/data");
    if (reachable) log_space(real);

    std::vector<char> buf(kTestPiece);
    uint64_t x = 0x9E3779B97F4A7C15ull;   /* bytes that are not all alike */
    for (size_t i = 0; i < buf.size(); i += 8) {
        x ^= x << 13, x ^= x >> 7, x ^= x << 17;
        memcpy(&buf[i], &x, 8);
    }
    bool go = true;
    if (reachable) go = write_leg(real, "writetest-1.tmp", switch_file, buf);
    if (go) go = write_leg(data, "writetest-2.tmp", switch_file, buf);
    if (go) {
        const bool removed = unlink(switch_file.c_str()) == 0;
        fprintf(stderr, "[writetest] done%s; the game starts\n",
                removed ? ", writetest.txt removed" : " (writetest.txt could not be removed: it runs again next time)");
    } else {
        fprintf(stderr, "[writetest] stopped; the game starts\n");
    }
}
