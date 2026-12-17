/*
 * First-run setup, Linux: the installer (src/ui/wizard.cpp, in an SDL3
 * window from src/ui/ui_linux.cpp) when something the game needs is
 * missing, or when asked for (--setup); once the game is installed, the
 * launcher (src/ui/launcher.cpp) at each start, unless dod3.ini turns it off.
 * The counterpart of os/win32/setup_win.cpp and os/macos/setup_mac.mm.
 *
 * The data folder is the executable's own, as on Windows -- the release is a
 * folder unpacked anywhere, the game installed into it -- unless that folder
 * cannot be written to (an install under /usr or /opt, a read-only image):
 * then $XDG_DATA_HOME/dod3-recomp (~/.local/share/dod3-recomp), the default
 * dod3.ini copied there from beside the executable on the first run.
 * Everything the game writes (saves, the shader cache, dod3.log) goes there.
 *
 * Android (also __linux__): there is no executable's folder of our own
 * (/proc/self/exe is the system's app_process), and the data folder is the
 * app's internal storage, /data/user/0/<the app>/files. Not its folder on the
 * shared storage (/sdcard/Android/data/<the app>): that file system takes no
 * symbolic links, which the installed game data is made of, and the app may
 * not read what `adb push` puts there (the files are the shell's). What ships
 * beside the executable on the desktop -- the default dod3.ini, the
 * controller mappings -- is in the APK's assets and copied there on the first
 * run. dod3.log alone goes to the app's folder on the shared storage
 * (log_dir below). The game's files are installed there by the device setup, which
 * takes the player's files through the system's document picker
 * (src/os/android/device_android.cpp); a debuggable build can also be given
 * an installed game by hand (docs/ANDROID.md, `run-as`). An app is started
 * without an environment, so dod3.env in the data folder (KEY=VALUE lines)
 * gives one: the test switches, PAD_FILE and the rest.
 */
#include "install/install.h"
#include "ui/ui.h"

#include <SDL3/SDL.h>
#include <limits.h>
#ifdef __ANDROID__
#include <android/log.h>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <vector>
#endif
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <string>
#include <system_error>
#include <thread>

#ifdef __ANDROID__
/* src/os/android/device_android.cpp: the launcher and the game, each in a
 * process of its own (the APK's android:process), start each other. */
extern "C" int dod3_android_boot_requested(void);
extern "C" int dod3_android_is_launcher_process(void);
extern "C" int dod3_android_start_game(void);
#endif

namespace {

const char kTitle[] = "Drakengard 3 Recompiled";

#ifdef __ANDROID__
/* An asset of the APK, whole; false if there is none. */
bool read_asset(const char* name, std::string& data)
{
    SDL_IOStream* io = SDL_IOFromFile(name, "rb");
    if (!io) return false;
    const Sint64 n = SDL_GetIOSize(io);
    data.assign(n > 0 ? (size_t)n : 0, '\0');
    size_t got = 0;
    while (got < data.size()) {
        const size_t r = SDL_ReadIO(io, data.data() + got, data.size() - got);
        if (r == 0) break;
        got += r;
    }
    SDL_CloseIO(io);
    return got == data.size();
}

/* The shader cache the APK carries (tools/package_android.sh: assets/cache/spirv, with index.txt = the translator's
 * key, then the files' names), as a Linux release carries it beside the game: the game's shaders already translated
 * to SPIR-V, so the phone does not translate them while the game is played, and pipelines.list, the pipelines the
 * renderer builds while the game boots. Copied into the data folder's cache/spirv, where the renderer keeps its own
 * (main.cpp, PS3RECOMP_SPIRV_CACHE), once for each key: pipelines.list here and now if there is none (a list the
 * game has written is the player's), the translations by a thread of their own, each to a temporary name first
 * and renamed, so that the renderer never reads half a file (it checks a file's key, and translates again when
 * one is not for its translator). A stamp (.shipped) records the key when all are there. */
void ship_spirv_cache(const std::string& dir)
{
    std::string index;
    if (!read_asset("cache/spirv/index.txt", index)) return;
    std::vector<std::string> names;
    std::string key;
    for (size_t p = 0; p < index.size();) {
        size_t e = index.find('\n', p);
        if (e == std::string::npos) e = index.size();
        std::string l = index.substr(p, e - p);
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (key.empty()) key = l;
        else if (!l.empty() && l.find('/') == std::string::npos) names.push_back(l);
        p = e + 1;
    }
    if (key.empty() || names.empty()) return;
    const std::string d = dir + "/cache/spirv", stamp = d + "/.shipped";
    mkdir((dir + "/cache").c_str(), 0755);
    mkdir(d.c_str(), 0755);
    std::string have;
    if (FILE* f = fopen(stamp.c_str(), "rb")) {
        char b[64] = "";
        if (fgets(b, sizeof b, f)) have = b;
        fclose(f);
        while (!have.empty() && (have.back() == '\n' || have.back() == '\r')) have.pop_back();
    }
    if (have == key) return;
    auto put = [](const std::string& asset, const std::string& dst) {
        std::string data;
        if (!read_asset(asset.c_str(), data)) return false;
        const std::string tmp = dst + ".part";
        {
            std::ofstream o(tmp, std::ios::binary);
            o.write(data.data(), (std::streamsize)data.size());
            if (!o) return false;
        }
        return rename(tmp.c_str(), dst.c_str()) == 0;
    };
    if (access((d + "/pipelines.list").c_str(), F_OK) != 0) put("cache/spirv/pipelines.list", d + "/pipelines.list");
    std::thread([names, d, stamp, key, put] {
        unsigned ok = 0, n = 0;
        for (const std::string& nm : names) {
            if (nm == "pipelines.list") continue;
            n++;
            ok += put("cache/spirv/" + nm, d + "/" + nm) ? 1u : 0u;
        }
        if (ok == n)
            if (FILE* f = fopen(stamp.c_str(), "wb")) { fprintf(f, "%s\n", key.c_str()); fclose(f); }
        __android_log_print(ANDROID_LOG_INFO, "dod3", "shader cache: %u of %u translations copied from the APK (translator %s)",
                            ok, n, key.c_str());
    }).detach();
}

/* An asset of the APK (SDL reads a relative path from there) copied to dst,
 * unless dst is there already. */
void copy_asset(const char* name, const std::string& dst)
{
    if (access(dst.c_str(), F_OK) == 0) return;
    SDL_IOStream* io = SDL_IOFromFile(name, "rb");
    if (!io) return;
    const Sint64 n = SDL_GetIOSize(io);
    std::string data(n > 0 ? (size_t)n : 0, '\0');
    /* SDL_ReadIO may hand back less than it was asked for: until it is all here */
    size_t got = 0;
    while (got < data.size()) {
        const size_t r = SDL_ReadIO(io, data.data() + got, data.size() - got);
        if (r == 0) break;
        got += r;
    }
    SDL_CloseIO(io);
    if (got != data.size()) return;
    std::ofstream(dst, std::ios::binary).write(data.data(), (std::streamsize)data.size());
}

/* The app's internal storage (see the top); the APK's defaults copied into it
 * once. "" if Android gives none. */
const std::string& android_data_dir()
{
    static std::string dir;
    if (!dir.empty()) return dir;
    const char* p = SDL_GetAndroidInternalStoragePath();
    if (!p) return dir;
    dir = p;
    copy_asset("dod3.ini", dir + "/dod3.ini");
    copy_asset("gamecontrollerdb.txt", dir + "/gamecontrollerdb.txt");
    copy_asset("photomode_logo.png", dir + "/photomode_logo.png");   /* the photo mode's placeholder, the player's to replace */
    {
        std::error_code ec;
        std::filesystem::create_directories(dir + "/shaders/override", ec);
    }
    copy_asset("shaders/override/a3e8d0b0476b7c09.hlsl", dir + "/shaders/override/a3e8d0b0476b7c09.hlsl");
    ship_spirv_cache(dir);
    __android_log_print(ANDROID_LOG_INFO, "dod3", "data folder: %s", dir.c_str());
    return dir;
}

/* Where dod3.log goes: the app's folder on the shared storage,
 * Android/data/<the app>/files, which a computer reaches over USB, when it can
 * be written to. The internal storage is the app's alone: from a release (not
 * debuggable) a player could not get the log out to send it. */
std::string log_dir()
{
    if (SDL_GetAndroidExternalStorageState() & SDL_ANDROID_EXTERNAL_STORAGE_WRITE)
        if (const char* x = SDL_GetAndroidExternalStoragePath(); x && *x) return x;
    return ".";
}
#else
std::string log_dir() { return "."; }
#endif

std::string exe_dir()
{
#ifdef __ANDROID__
    return android_data_dir();
#endif
    char buf[PATH_MAX];
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n <= 0) return ".";
    buf[n] = 0;
    std::string p(buf);
    const size_t sl = p.find_last_of('/');
    return sl == std::string::npos ? std::string(".") : p.substr(0, sl ? sl : 1);
}

/* No installer window: what to do instead -- the command line installs the
 * same way (main.cpp, --install). Shown as SDL's message box when it can be,
 * always on stderr. */
void no_window(const dod3setup::fs::path& base)
{
    char msg[1024];
    snprintf(msg, sizeof msg,
             "Setup could not open its window.\n\n"
             "The game can be installed from a terminal instead:\n\n"
             "%s/dod3 --install <disc .iso or folder> <update .pkg> [DLC .pkg ...]\n\n"
             "Details are in %s/dod3.log.",
             exe_dir().c_str(), log_dir() == "." ? base.string().c_str() : log_dir().c_str());
    fprintf(stderr, "%s\n", msg);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kTitle, msg, nullptr);
}

}  // namespace

/* The executable's folder (the release's), whatever the current directory. */
extern "C" const char* dod3_linux_exe_dir(void)
{
    static std::string dir;
    if (dir.empty()) dir = exe_dir();
    return dir.c_str();
}

/* The data folder (created): the executable's own if it can be written to,
 * else $XDG_DATA_HOME/dod3-recomp. NULL if neither can be made. */
extern "C" const char* dod3_linux_data_dir(void)
{
#ifdef __ANDROID__
    const std::string& a = android_data_dir();
    return a.empty() ? NULL : a.c_str();
#endif
    static std::string dir;
    if (!dir.empty()) return dir.c_str();
    const std::string beside = exe_dir();
    if (access(beside.c_str(), W_OK) == 0) {
        dir = beside;
        return dir.c_str();
    }
    std::string base;
    if (const char* x = getenv("XDG_DATA_HOME"); x && *x == '/')
        base = x;
    else if (const char* h = getenv("HOME"); h && *h)
        base = std::string(h) + "/.local/share";
    else
        return NULL;
    const dod3setup::fs::path d = dod3setup::fs::path(base) / "dod3-recomp";
    std::error_code ec;
    dod3setup::fs::create_directories(d, ec);
    if (!dod3setup::fs::is_directory(d, ec)) return NULL;
    /* the default settings, once: a release ships them as dod3.default.ini */
    if (!dod3setup::fs::exists(d / "dod3.ini", ec)) {
        const dod3setup::fs::path from = dod3setup::fs::path(beside) / "dod3.default.ini";
        dod3setup::fs::copy_file(dod3setup::fs::exists(from, ec) ? from : dod3setup::fs::path(beside) / "dod3.ini",
                                 d / "dod3.ini", ec);
    }
    dir = d.string();
    return dir.c_str();
}

/* Started from Steam or a desktop entry there is no terminal: the log goes to
 * dod3.log in the data folder (the current directory by now; on Android the
 * app's folder on the shared storage, log_dir), the run before kept as
 * dod3.prev.log, as on Windows and the Mac. */
extern "C" void dod3_linux_log_to_file(void)
{
    if (isatty(STDERR_FILENO)) return;
    if (const char* e = getenv("DOD3_LOG_STDERR"); e && *e == '1') return;   /* Steam's own log, say */
    const std::string dir = log_dir();
    const std::string log = dir + "/dod3.log", prev = dir + "/dod3.prev.log";
    if (dir != ".") {   /* an earlier build's, in the data folder */
        unlink("dod3.log");
        unlink("dod3.prev.log");
    }
    rename(log.c_str(), prev.c_str());
    /* A 1 MB buffer, written out by a thread of its own every 200 ms: a log
     * line is otherwise a write() by whichever thread logs it (see the Mac's). */
    static char buf[1 << 20];
    if (FILE* f = fopen(log.c_str(), "w")) fclose(f);
    if (freopen(log.c_str(), "a", stderr)) setvbuf(stderr, buf, _IOFBF, sizeof buf);
    if (!freopen(log.c_str(), "a", stdout)) return;
    std::thread([] {
        pthread_setname_np(pthread_self(), "log flush");
        for (;;) {
            usleep(200 * 1000);
            fflush(stderr);
            fflush(stdout);
        }
    }).detach();
}

/* 0 to start the game: its files are in place under base (the installer
 * run first if not, or always with force), and the launcher said Play,
 * unless dod3.ini turns it off (on Android, only DOD3_LAUNCHER=0 in the
 * environment does); nonzero if the player quit. There is no key to hold here
 * (no window to read it from yet): --setup opens the installer, and
 * DOD3_LAUNCHER=1 in the environment the launcher. */
extern "C" int dod3_setup_linux(const char* base_dir, int force)
{
    using namespace dod3setup;
    const fs::path base(base_dir);
#ifdef __ANDROID__
    /* The installer is the device setup (src/os/android/device_android.cpp:
     * the system's document picker). An app has no command line: DOD3_SETUP=1
     * in dod3.env stands for --setup. */
    if (const char* e = getenv("DOD3_SETUP"); e && e[0] == '1') force = 1;
    if (const Status st = installed(base); !st.ready() || force) {
        __android_log_print(ANDROID_LOG_INFO, "dod3", "setup: disc %d, update %d, executable %d%s", st.disc ? 1 : 0,
                            st.update ? 1 : 0, st.eboot ? 1 : 0, force ? " (asked for)" : "");
        const int r = run_installer(base);
        if (r >= 0) return r;
        no_window(base);
        return 1;
    }
    /* Started by the launcher's Play: straight to the game, no launcher page
     * (this is Dod3Activity, the app's default process). */
    if (dod3_android_boot_requested()) return 0;
    /* The launcher at each start: an app has no key to hold for it, and it
     * is the player's way to the settings and, through Game Files, back to
     * the setup. Not dod3.ini's DOD3_LAUNCHER, whose row Android's settings
     * leave out (an install brought from a computer may have it at 0);
     * DOD3_LAUNCHER=0 in dod3.env (a test's) goes straight to the game. */
    const char* skip = getenv("DOD3_LAUNCHER");
    const bool play_now = skip && strcmp(skip, "0") == 0;
    for (;;) {
        if (!play_now) {
            const int r = run_launcher_loop(base);
            if (r != 0) return r;
        }
        if (dod3_android_is_launcher_process()) {
            /* Play in the launcher's own process (LauncherActivity, :launcher):
             * the game starts in the app's default process, and this one ends --
             * the guest is never loaded here (see the top). Ending it also keeps
             * the next EXIT TO MENU's launcher process fresh: SDL cannot begin
             * twice in one. */
            if (dod3_android_start_game() == 0) _exit(0);
            if (!play_now) continue;
            return 1;
        }
        return 0;
    }
#endif
    if (!installed(base).ready() || force) {
        const int r = run_installer(base);
        if (r >= 0) return r;
        no_window(base);
        return 1;
    }
    return launcher_wanted(false) ? run_launcher_loop(base) : 0;
}

#ifdef __ANDROID__
/* dod3.env in the data folder: KEY=VALUE lines (# starts a comment) set in
 * the environment before anything reads it -- an app has no other. */
extern "C" void dod3_android_env(void)
{
    const std::string& dir = android_data_dir();
    if (dir.empty()) return;
    std::ifstream in(dir + "/dod3.env");
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos || eq == 0) continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        setenv(key.c_str(), value.c_str(), 1);
        __android_log_print(ANDROID_LOG_INFO, "dod3", "dod3.env: %s=%s", key.c_str(), value.c_str());
    }
    /* the controller mappings: SDL has no base path to find them beside */
    if (!getenv("PAD_MAPPINGS")) setenv("PAD_MAPPINGS", (dir + "/gamecontrollerdb.txt").c_str(), 0);
    /* The game's window over the whole screen, the system's bars hidden.
     * Android's settings leave the window's mode out, and dod3.ini's default
     * (windowed) left the bars over the picture; the environment wins over
     * dod3.ini, and dod3.env (above) over this. */
    setenv("RSX_DISPLAY", "borderless", 0);
    /* Back (the gesture, the button) as a key, AC_BACK, which the pages take
     * as Circle; untrapped, SDL's activity would finish itself on it, in the
     * middle of an install or of a game. */
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
}
#endif
