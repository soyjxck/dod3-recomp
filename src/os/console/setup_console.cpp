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
 * code below is the same for both.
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
#include "install/install.h"
#include "ui/ui.h"             /* the launcher */
#include "util.h"

#include "host_console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <system_error>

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

/* The launcher (src/ui/launcher.cpp on the console's display: ui_console.cpp),
 * before the game: at every start unless dod3.ini says DOD3_LAUNCHER = 0,
 * and then too when R1 is held as the title starts, or when there is no game
 * to start yet (its Setup page says what to install). 0 to start the game,
 * nonzero to end the title. Its Vulkan objects are all gone again when it
 * returns, before the game's renderer makes its own. */
extern "C" int dod3_console_launcher(void)
{
    using namespace dod3setup;
    const fs::path content = fs::u8path(dod3_console_content_dir());
    ps3_console_pad pad;
    const bool r1 = ps3_console_pad_read(0, &pad) && (pad.buttons & PS3_CONSOLE_PAD_R1);
    const bool ready = installed(content).ready();
    if (ready && !launcher_wanted(r1)) return 0;
    fprintf(stderr, "[setup] the launcher%s\n", ready ? "" : " (the game is not installed yet)");
    const int r = run_launcher_loop(content);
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

    const Status have = installed(content);
    if (!have.ready()) {
        fprintf(stderr,
                "[setup] the game is not in the title's content. It is installed on a computer (the Windows, macOS\n"
                "[setup] or Linux release's setup) and its files copied or packed in; nothing is installed on the\n"
                "[setup] console:\n"
                "[setup]   %s   %s\n"
                "[setup]   %s   %s\n"
                "[setup]   %s   %s\n",
                in_content("game/disc/PS3_GAME").c_str(), have.disc ? "found" : "MISSING (the disc's files)",
                in_content("game/disc/game/BLES00000").c_str(),
                have.update || !update_required() ? "found" : "MISSING (the 1.01 update)",
                in_content(eboot_path()).c_str(), have.eboot ? "found" : "MISSING (the game's executable)");
        return 1;
    }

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
        fs::copy_file(content / "game/disc/PS3_GAME/ICON0.PNG", gamedata_install / "ICON0.PNG", ec);

    /* the game is read from the content... */
    dod3_setenv("PS3_VFS_ROOT", in_content("game/disc").c_str(), 0);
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
    /* (Mesa lets that cache grow to 1 GB; a console's data folder may have a
     * fixed size, tools/package_ps5.sh: half of that) */
    dod3_setenv("MESA_SHADER_CACHE_MAX_SIZE", "512M", 0);
    return 0;
}
