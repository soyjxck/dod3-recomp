/*
 * A games console: the title's folder, and the game in it.
 *
 * The counterpart of os/win32/setup_win.cpp, os/macos/setup_mac.mm and
 * os/linux/setup_linux.cpp where there is no window to set anything up in
 * (PS3RECOMP_HOST_CONSOLE: ps3recomp's runtime/platform/host_console.h). A
 * console gives a title one folder (the PlayStation 5: /app0/, which is
 * /data/homebrew/<title id>/ from outside) and no current folder to fall
 * back on, so everything here is a whole path under it:
 *
 *   dod3.ini                        the settings (see below)
 *   dod3.log                        the log, where the console keeps one
 *   game/disc/                      the installed game, as the setup lays it
 *   elf/EBOOT_101.ELF               out on a computer (src/install/install.h),
 *                                   copied over: nothing is installed here
 *   gamedata/                       what the game writes: its saves
 *                                   (dev_hdd0/home/00000001/savedata), the
 *                                   trophies, its sound decoder's stand-in
 *   cache/spirv/                    the game's shaders, translated once
 *   shaders/override/               the port's own post-processing shader
 *
 * The settings. There is no launcher to write dod3.ini, so:
 *   - the title's folder comes with one (src/os/console/dod3.ini, which
 *     tools/package_ps5.sh puts beside the executable), every line a setting
 *     that means something on a console;
 *   - the game's own Settings menu (Graphics, System, Advanced Graphics and
 *     Picture Settings: src/ui/settings_menu.cpp) writes the file, and makes
 *     it when it is missing;
 *   - it is a text file: fetched, edited and sent back over the same
 *     connection the game was copied with.
 * Without the file the game runs on its defaults.
 *
 * With the game missing the title says what it looked for (in the log: no
 * frame has been shown yet) and ends.
 */
#include "install/install.h"
#include "util.h"

#include "host_console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <system_error>

#ifndef PS3RECOMP_HOST_CONSOLE
#error "src/os/console is for a console build (the runtime's PS3RECOMP_CONSOLE)"
#endif

namespace {

std::string s_dir;   /* the title's folder, without the slash at its end */

std::string under(const char* rel) { return s_dir + "/" + rel; }

}  // namespace

/* The title's folder, without the slash at its end. */
extern "C" const char* dod3_console_data_dir(void)
{
    if (s_dir.empty()) {
        s_dir = ps3_console_data_dir();
        while (s_dir.size() > 1 && s_dir.back() == '/') s_dir.pop_back();
    }
    return s_dir.c_str();
}

/* 0 to start the game: it is in the title's folder, and the runtime has been
 * told where everything is (a variable already set is left: a test's).
 * Nonzero when the game is not there, the reason logged. */
extern "C" int dod3_console_setup(void)
{
    using namespace dod3setup;
    std::error_code ec;
    const fs::path base = fs::u8path(dod3_console_data_dir());
    fprintf(stderr, "[setup] the title's folder: %s\n", s_dir.c_str());

    const Status have = installed(base);
    if (!have.ready()) {
        fprintf(stderr,
                "[setup] the game is not in the title's folder. It is installed on a computer (the Windows, macOS\n"
                "[setup] or Linux release's setup) and its files copied here; nothing is installed on the console:\n"
                "[setup]   %s   %s\n"
                "[setup]   %s   %s\n"
                "[setup]   %s   %s\n",
                under("game/disc/PS3_GAME").c_str(), have.disc ? "found" : "MISSING (the disc's files)",
                under("game/disc/game/BLES00000").c_str(),
                have.update || !update_required() ? "found" : "MISSING (the 1.01 update)",
                under(eboot_path()).c_str(), have.eboot ? "found" : "MISSING (the game's executable)");
        return 1;
    }

    dod3_setenv("PS3_VFS_ROOT", under("game/disc").c_str(), 0);
    /* the saves (<this>/dev_hdd0/home/00000001/savedata) and the trophies */
    dod3_setenv("PS3_GAMEDATA_ROOT", under("gamedata").c_str(), 0);
    fs::create_directories(base / "gamedata", ec);
    fs::create_directories(base / "cache", ec);
    return 0;
}
