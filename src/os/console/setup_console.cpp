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
#include "install/device.h"    /* the device setup's platform side, at the end of this file */
#include "install/install.h"
#include "lang.h"
#include "ui/ui.h"             /* the launcher, the device setup */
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
    const fs::path content = fs::u8path(dod3_console_content_dir());
    ps3_console_pad pad;
    const bool r1 = ps3_console_pad_read(0, &pad) && (pad.buttons & PS3_CONSOLE_PAD_R1);
    /* the install folder is there from the first start on, whichever page
     * opens: the player's files go into it from outside the title */
    std::error_code ec;
    fs::create_directories(content / "install", ec);
    if (!installed(content).ready()) {
        fprintf(stderr, "[setup] the game is not installed yet: the device setup\n");
        const int r = run_device_setup(content);
        fprintf(stderr, "[setup] the device setup: %s\n", r == 0 ? "Play" : r < 0 ? "no picture" : "Quit");
        return r == 0 ? 0 : 1;
    }
    if (!launcher_wanted(r1)) return 0;
    fprintf(stderr, "[setup] the launcher\n");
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
    check(device_free_bytes(base) > 0, "free space where the game is installed to");
    fs::remove_all(top, ec);
    return bad;
}

}  // namespace dod3setup
