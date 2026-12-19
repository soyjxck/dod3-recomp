/*
 * First-run setup, macOS: the installer (src/ui/wizard.cpp, in a Metal
 * window from src/ui/ui_mac.mm) when something the game needs is missing,
 * or when asked for (--setup); once the game is installed, the launcher
 * (src/ui/launcher.cpp) at each start, unless dod3.ini turns it off (Option
 * held at launch opens it anyway). The macOS counterpart of
 * os/win32/setup_win.cpp.
 *
 * The data folder is ~/Library/Application Support/Drakengard 3 Recompiled,
 * not the app's own folder: a signed .app must not be written to, and a
 * downloaded app can run from a read-only translocated copy. Everything the
 * game writes (saves, the shader cache, dod3.log) goes there too, and the
 * player's dod3.ini lives there (copied from the app's default on first run).
 *
 * Installed by RecompLauncher (recomplauncher.json beside the app), the data
 * folder is the launcher's folder for the game instead, the one holding the
 * app: the game's files, settings, saves and log are where the launcher
 * looks for them, by the same paths as on Windows and Linux, and its
 * backups, moves and uninstalls take them along. Its setup step runs the app
 * with --prepare (main.cpp).
 */
#include "install/install.h"
#include "ui/ui.h"

#import <AppKit/AppKit.h>
#include <stdio.h>
#include <fstream>
#include <string>
#include <thread>
#include <unordered_set>
#include <unistd.h>

namespace {

NSString* const kTitle = @"Drakengard 3 Recompiled";

/* No installer window: what to do instead -- the command line installs the
 * same way (main.cpp, --install). */
void no_window(const dod3setup::fs::path& base)
{
    NSString* exe = NSBundle.mainBundle.executablePath ?: @"dod3";
    NSAlert* a = [[NSAlert alloc] init];
    a.messageText = kTitle;
    a.informativeText =
        [NSString stringWithFormat:@"Setup could not open its window.\n\n"
                                   @"The game can be installed from Terminal instead:\n\n"
                                   @"\"%@\" --install <disc .iso or folder> <update .pkg> [DLC .pkg ...]\n\n"
                                   @"Details are in %s/dod3.log.",
                                   exe, base.string().c_str()];
    a.alertStyle = NSAlertStyleCritical;
    [a addButtonWithTitle:@"Quit"];
    [NSApp activateIgnoringOtherApps:YES];
    [a runModal];
}

}  // namespace

/* RecompLauncher's folder for the game (see the top), when it installed this
 * app: RECOMPLAUNCHER_DATA, which the launcher sets only for a game installed
 * from a release with recomplauncher.json, is <that folder>/recompdata, and
 * the app is in that folder. "" otherwise -- an app the player added to the
 * launcher by hand keeps its own data folder. */
static std::string recomplauncher_dir()
{
    const char* d = getenv("RECOMPLAUNCHER_DATA");
    if (!d || !*d) return {};
    @autoreleasepool {
        NSString* app = NSBundle.mainBundle.bundlePath;
        if (!app || ![app.pathExtension isEqualToString:@"app"]) return {};
        const dod3setup::fs::path install = dod3setup::fs::path(app.fileSystemRepresentation).parent_path();
        std::error_code ec;
        if (!dod3setup::fs::equivalent(install, dod3setup::fs::path(d).parent_path(), ec)) return {};
        return install.string();
    }
}

/* The data folder (created): ~/Library/Application Support/Drakengard 3
 * Recompiled, or RecompLauncher's folder for the game. NULL if it cannot be
 * made. */
extern "C" const char* dod3_mac_data_dir(void)
{
    static std::string dir;
    if (dir.empty()) dir = recomplauncher_dir();
    if (dir.empty()) {
        @autoreleasepool {
            NSURL* sup = [NSFileManager.defaultManager URLForDirectory:NSApplicationSupportDirectory
                                                              inDomain:NSUserDomainMask
                                                     appropriateForURL:nil
                                                                create:YES
                                                                 error:nil];
            if (!sup) return NULL;
            NSURL* d = [sup URLByAppendingPathComponent:kTitle isDirectory:YES];
            if (![NSFileManager.defaultManager createDirectoryAtURL:d
                                        withIntermediateDirectories:YES
                                                         attributes:nil
                                                              error:nil])
                return NULL;
            dir = d.fileSystemRepresentation;
        }
    }
    return dir.c_str();
}

/* The app's Contents/Resources (what it ships: shaders/override, the
 * shader cache the first run copies); NULL outside a bundle. */
extern "C" const char* dod3_mac_resources_dir(void)
{
    static std::string dir;
    if (dir.empty()) {
        @autoreleasepool {
            NSString* r = NSBundle.mainBundle.resourcePath;
            if (!r) return NULL;
            dir = r.fileSystemRepresentation;
        }
    }
    return dir.c_str();
}

/* Started from Finder there is no terminal: the log goes to dod3.log in the
 * data folder (the current directory by now); the run before is kept as
 * dod3.prev.log, as on Windows. */
extern "C" void dod3_mac_log_to_file(void)
{
    if (isatty(STDERR_FILENO)) return;
    rename("dod3.log", "dod3.prev.log");
    /* A 1 MB buffer, written out by a thread of its own every 200 ms: a log
     * line is otherwise a write() by whichever thread logs it, and the render
     * walker was caught in one for hundreds of milliseconds (a hitch). A crash
     * can lose the last 200 ms of the log; the Windows build does the same. */
    static char buf[1 << 20];
    /* Both streams append: stderr opened "w" wrote at its own offset, over
     * whatever stdout had added (the version line, every printf), and the
     * log ended in pieces of lines. */
    if (FILE* f = fopen("dod3.log", "w")) fclose(f);
    if (freopen("dod3.log", "a", stderr)) setvbuf(stderr, buf, _IOFBF, sizeof buf);
    freopen("dod3.log", "a", stdout);
    std::thread([] {
        pthread_setname_np("log flush");
        for (;;) { usleep(200 * 1000); fflush(stderr); fflush(stdout); }
    }).detach();
}

extern "C" int dod3_mac_option_held(void);

/* dod3.ini in base from the app's default (Contents/Resources), when base has
 * none. 1 when it was made now. */
extern "C" int dod3_mac_seed_settings(const char* base_dir)
{
    const dod3setup::fs::path base(base_dir);
    std::error_code ec;
    if (dod3setup::fs::exists(base / "dod3.ini", ec)) return 0;
    @autoreleasepool {
        NSString* def = [NSBundle.mainBundle pathForResource:@"dod3" ofType:@"ini"];
        if (!def) return 0;
        return dod3setup::fs::copy_file(dod3setup::fs::path(def.fileSystemRepresentation), base / "dod3.ini", ec) ? 1 : 0;
    }
}

/* 0 to start the game: its files are in place under base (the installer
 * run first if not, or always with force), and the launcher
 * (src/ui/launcher.cpp) said Play, unless dod3.ini turns it off (Option held
 * at launch opens it anyway); nonzero if the player quit. The player's
 * dod3.ini is seeded from the app's default (Contents/Resources). */
extern "C" int dod3_setup_mac(const char* base_dir, int force)
{
    using namespace dod3setup;
    const fs::path base(base_dir);
    @autoreleasepool {
        std::error_code ec;
        dod3_mac_seed_settings(base_dir);
        /* The shader cache the package ships (tools/package_mac.sh): the
         * translated shaders and the pipeline list of a playthrough, so the
         * first launch warms up instead of compiling in play. Files the
         * player already has are left alone; the compiled archive is theirs.
         * The list's lines the player's list lacks are added to it: an
         * update's list is in a newer form (0.4.1: two more render-state
         * words), which the warm-up alone reads, so an old list kept as it
         * was would have warmed nothing up. */
        if (NSString* res = NSBundle.mainBundle.resourcePath) {
            const fs::path shipped = fs::path(res.fileSystemRepresentation) / "cache";
            if (fs::is_directory(shipped, ec)) {
                fs::create_directories(base / "cache/msl", ec);
                for (const auto& f : fs::directory_iterator(shipped / "msl", ec))
                    if (!fs::exists(base / "cache/msl" / f.path().filename(), ec))
                        fs::copy_file(f.path(), base / "cache/msl" / f.path().filename(), ec);
                const fs::path list = base / "cache/pipelines.list";
                if (!fs::exists(list, ec))
                    fs::copy_file(shipped / "pipelines.list", list, ec);
                else {
                    std::unordered_set<std::string> have;
                    std::string line;
                    bool ends_line = true;   /* else the first added line would join the last */
                    { std::ifstream in(list); while (std::getline(in, line)) have.insert(line); }
                    { std::ifstream in(list, std::ios::binary);
                      if (in.seekg(-1, std::ios::end)) ends_line = in.get() == '\n'; }
                    std::ifstream in(shipped / "pipelines.list");
                    std::ofstream out(list, std::ios::app);
                    if (!ends_line) out << '\n';
                    while (std::getline(in, line))
                        if (!line.empty() && have.insert(line).second) out << line << '\n';
                }
            }
        }
        const bool option = dod3_mac_option_held() != 0;   /* read first: it is soon let go of */
        if (!installed(base).ready() || force) {
            const int r = run_installer(base);
            if (r >= 0) return r;
            no_window(base);
            return 1;
        }
        return launcher_wanted(option) ? run_launcher_loop(base) : 0;
    }
}

/* Option held at launch: the launcher, even when dod3.ini turns it off. */
extern "C" int dod3_mac_option_held(void) { return ([NSEvent modifierFlags] & NSEventModifierFlagOption) != 0; }

extern "C" void dod3_mac_graphics_error(const char* message)
{
    @autoreleasepool {
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = @"Drakengard 3 Recompiled";
        alert.informativeText = [NSString stringWithUTF8String:message];
        alert.alertStyle = NSAlertStyleCritical;
        [alert runModal];
    }
}
