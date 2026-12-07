/*
 * The device setup's platform side (install/device.h) on a desktop system:
 * Windows, Linux -- the Steam Deck in its game mode above all, where the
 * system's file dialog does not read the pad -- and macOS. The device pages
 * (src/ui/device_setup.cpp) run in the desktop's own window; this says where
 * they look.
 *
 *   the install folder   `install` in the folder the game is installed to
 *                        (beside the program; on Linux the data folder when
 *                        the program's own cannot be written to). It is the
 *                        only place looked in by itself, here as on every
 *                        platform
 *   the folder list      starts from removable storage (on Windows every
 *                        removable drive; on Linux what is mounted under
 *                        /run/media/<user>, /media/<user>, /run/media and
 *                        /media, an SD card or a USB drive named by what its
 *                        device is; on macOS /Volumes), the downloads folder
 *                        and the desktop (on Linux where
 *                        ~/.config/user-dirs.dirs says they are), the home
 *                        folder, the install folder and the drives. Not
 *                        another user's folder among the mounts, and nothing
 *                        that cannot be opened
 *   pickers              none: the pages' own folder list, which a pad and a
 *                        finger can use. DOD3_DEVICE_PICK=1 lets the system's
 *                        dialogs (ui/ui.h) stand in for a platform's pickers,
 *                        to try that path of the pages
 *   deleting             only what lies in the install folder
 *
 * The game is always installed to `base`, never to where a file was found:
 * an SD card may be exFAT, which takes no links.
 *
 * macOS has the plain parts only (no screen kept awake, no removable-drive
 * names): its setup is the desktop's own, and this is here so that the
 * device pages build and can be tried there.
 */
#include "install/device.h"
#include "install/source.h"
#include "lang.h"
#include "os/linux_places.h"
#include "ui/ui.h"
#include "util.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#elif defined(__linux__)
#include <SDL3/SDL.h>   /* the screen saver, held off while an install runs */
#include <pwd.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <unistd.h>
#endif

#ifdef PS3RECOMP_HOST_CONSOLE
#error "a console's device setup is src/os/console/setup_console.cpp"
#endif

namespace dod3setup {

namespace {

using dod3::tr;
using dod3::trf;
using dod3::utf8;

bool env_on(const char* name)
{
    const char* e = getenv(name);
    return e && e[0] == '1';
}

fs::path home_dir()
{
#ifdef _WIN32
    return dod3::env_path("USERPROFILE");   /* (_wgetenv's copy is the ANSI code page's) */
#else
    const char* h = getenv("HOME");
    return h && *h ? fs::path(h) : fs::path();
#endif
}

#ifdef __linux__   /* (what reads a text file here is Linux's) */
/* a small text file whole; "" if it cannot be read */
std::string read_text(const fs::path& p)
{
    std::string s;
    if (FILE* f = dod3::open_file(p, "rb")) {
        char buf[4096];
        for (size_t n; s.size() < (1u << 20) && (n = fread(buf, 1, sizeof buf, f)) > 0;) s.append(buf, n);
        fclose(f);
    }
    return s;
}
#endif

/* One of the user's own folders: where the desktop says it is
 * (~/.config/user-dirs.dirs: `key` is XDG_DOWNLOAD_DIR or XDG_DESKTOP_DIR),
 * else by its English name in the home folder. */
fs::path user_dir(const char* key, const char* english)
{
    const fs::path h = home_dir();
    if (h.empty()) return {};
#ifdef __linux__
    const char* cfg = getenv("XDG_CONFIG_HOME");
    const fs::path file = (cfg && *cfg == '/' ? fs::path(cfg) : h / ".config") / "user-dirs.dirs";
    const std::string named = places::xdg_user_dir(read_text(file), key, utf8(h));
    if (!named.empty()) return fs::path(named);
#else
    (void)key;
#endif
    return h / english;
}

fs::path downloads_dir()
{
#ifdef _WIN32
    PWSTR w = nullptr;
    fs::path p;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &w)) && w) p = w;
    if (w) CoTaskMemFree(w);
    if (!p.empty()) return p;
#endif
    return user_dir("XDG_DOWNLOAD_DIR", "Downloads");
}

fs::path desktop_dir() { return user_dir("XDG_DESKTOP_DIR", "Desktop"); }

/* What is mounted under a few folders, each once: the folders in `parents`
 * that are folders themselves (a link to one is one). Left out: a parent
 * itself met under another (/run/media/<user> under /run/media), the same
 * place met twice (SteamOS links /run/media/<name> to the user's own), under
 * a parent all users share (`shared`) a folder named as a user is (another
 * user's mounts: `is_user`), and what cannot be opened (`can_open`). */
struct Parent {
    fs::path path;
    bool shared;
};
std::vector<fs::path> mounted_under(const std::vector<Parent>& parents, const std::function<bool(const std::string&)>& is_user,
                                    const std::function<bool(const fs::path&)>& can_open)
{
    std::vector<fs::path> out;
    std::set<std::string> seen;
    for (const Parent& parent : parents) {
        std::error_code ec;
        for (fs::directory_iterator it(parent.path, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code ec2;
            if (!it->is_directory(ec2) || ec2) continue;
            const fs::path real = fs::weakly_canonical(it->path(), ec2);
            if (ec2 || real == real.root_path()) continue;
            bool is_parent = false;
            for (const Parent& other : parents) is_parent |= other.path == it->path();
            if (is_parent) continue;
            if (parent.shared && is_user(utf8(it->path().filename()))) continue;
            if (!can_open(it->path())) continue;
            if (!seen.insert(utf8(real)).second) continue;
            out.push_back(it->path());
        }
    }
    return out;
}

/* can the folder be listed (not another user's, not a mount gone stale) */
bool can_list(const fs::path& dir)
{
#if defined(__linux__) || defined(__APPLE__)
    if (access(dir.c_str(), R_OK | X_OK) != 0) return false;
#endif
    std::error_code ec;
    fs::directory_iterator it(dir, ec);
    return !ec;
}

#ifdef __linux__
/* What the player knows a mounted folder as: by the kind of its device (an
 * SD card, a USB drive) and its name. */
std::string storage_label(const fs::path& mount)
{
    std::error_code ec;
    const std::string name = utf8(mount.filename());
    const fs::path real = fs::weakly_canonical(mount, ec);
    const std::string device = places::mount_device(read_text("/proc/self/mounts"), utf8(ec ? mount : real));
    std::string sys;
    if (!device.empty()) {
        const fs::path link = fs::path("/sys/class/block") / fs::path(device).filename();
        const fs::path target = fs::weakly_canonical(link, ec);
        if (!ec) sys = utf8(target);
    }
    switch (places::storage_kind(device, sys)) {
    case places::Storage::SdCard: return trf("SD card ({1})", name);
    case places::Storage::Usb: return trf("USB drive ({1})", name);
    case places::Storage::Other: break;
    }
    return trf("Storage ({1})", name);
}
#endif

/* Removable storage that is in now: each a folder and what the player knows it as. */
std::vector<Place> removable()
{
    std::vector<Place> v;
#ifdef _WIN32
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (!(drives & (1u << i))) continue;
        const wchar_t root[4] = { (wchar_t)(L'A' + i), L':', L'\\', 0 };
        if (GetDriveTypeW(root) != DRIVE_REMOVABLE) continue;
        const std::string letter = std::string(1, (char)('A' + i)) + ":";
        v.push_back({ fs::path(root), trf("USB drive ({1})", letter) });
    }
#elif defined(__APPLE__)
    for (const fs::path& m : mounted_under({ { "/Volumes", false } }, [](const std::string&) { return false; }, can_list))
        v.push_back({ m, trf("Storage ({1})", utf8(m.filename())) });
#else
    /* what the desktop mounts for the user, then what is mounted by hand;
     * under the folders every user shares, a folder named as a user is that
     * user's own mounts (the Steam Deck has /run/media/deck and
     * /run/media/root), not a drive */
    std::vector<Parent> parents;
    if (const char* u = getenv("USER"); u && *u) {
        parents.push_back({ fs::path("/run/media") / u, false });
        parents.push_back({ fs::path("/media") / u, false });
    }
    parents.push_back({ "/run/media", true });
    parents.push_back({ "/media", true });
#ifdef __linux__
    const auto is_user = [](const std::string& name) { return getpwnam(name.c_str()) != nullptr; };
    for (const fs::path& m : mounted_under(parents, is_user, can_list)) v.push_back({ m, storage_label(m) });
#else
    for (const fs::path& m : mounted_under(parents, [](const std::string&) { return false; }, can_list))
        v.push_back({ m, trf("Storage ({1})", utf8(m.filename())) });
#endif
#endif
    return v;
}

fs::path own_folder(const fs::path& base) { return base / "install"; }

/* a pick through the system's dialog: it blocks, so it is over by the first poll */
bool g_picked = false;
std::vector<fs::path> g_pick;

}  // namespace

bool device_mode() { return env_on("DOD3_DEVICE_UI"); }

std::vector<ScanRoot> device_roots(const fs::path& base)
{
    std::error_code ec;
    fs::create_directories(own_folder(base), ec);
    /* the install folder and nothing else: what is looked for by itself is
     * looked for there alone, on every platform */
    return { { own_folder(base), tr("Install folder"), true, 2, 0 } };
}

InstallFolder device_install_folder(const fs::path& base)
{
    std::error_code ec;
    const fs::path own = own_folder(base);
    fs::path abs = fs::absolute(own, ec);
    if (ec) abs = own;
    return { own, utf8(abs.make_preferred()) };
}

uint64_t device_free_bytes(const fs::path& base) { return free_bytes(base); }

bool device_can_pick(DevicePick) { return env_on("DOD3_DEVICE_PICK"); }

bool device_pick_start(DevicePick what)
{
    g_pick.clear();
    if (what == DevicePick::Folder) {
        const fs::path p = ui_pick_folder(tr("The folder your Drakengard 3 files are in"));
        if (!p.empty()) g_pick.push_back(p);
    } else {
        g_pick = ui_pick_files(tr("Add Drakengard 3 files"), { { tr("Drakengard 3 files (.iso, .pkg, .zip)"),
                                                                 "*.iso;*.pkg;*.zip" },
                                                               { tr("All files"), "*.*" } });
    }
    g_picked = true;
    return true;
}

PickState device_pick_poll(std::vector<fs::path>* ids)
{
    if (!g_picked) return PickState::Cancelled;
    g_picked = false;
    *ids = g_pick;
    return g_pick.empty() ? PickState::Cancelled : PickState::Done;
}

std::vector<Place> device_places(const fs::path& base)
{
    std::error_code ec;
    std::vector<Place> v;
    for (const Place& p : removable()) v.push_back(p);
    const fs::path dl = downloads_dir(), desk = desktop_dir(), home = home_dir();
    if (!dl.empty() && fs::is_directory(dl, ec)) v.push_back({ dl, tr("Downloads") });
    if (!desk.empty() && fs::is_directory(desk, ec)) v.push_back({ desk, tr("Desktop") });
    if (!home.empty() && fs::is_directory(home, ec)) v.push_back({ home, tr("Home") });
    v.push_back({ own_folder(base), tr("Install folder") });
#ifdef _WIN32
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (!(drives & (1u << i))) continue;
        const wchar_t root[4] = { (wchar_t)(L'A' + i), L':', L'\\', 0 };
        const UINT type = GetDriveTypeW(root);
        if (type != DRIVE_FIXED && type != DRIVE_REMOTE) continue;   /* (removable ones are listed first) */
        v.push_back({ fs::path(root), trf("Drive {1}", std::string(1, (char)('A' + i)) + ":") });
    }
#else
    v.push_back({ fs::path("/"), tr("This device") });
#endif
    return v;
}

/* (DOD3_DEVICE_DELETE_ANY=1, a test's: any source, as a phone's picked documents) */
bool device_may_delete(const fs::path&, bool own)
{
    static const bool any = [] {
        const char* e = getenv("DOD3_DEVICE_DELETE_ANY");
        return e && e[0] == '1';
    }();
    return own || any;
}

std::string device_pick_hint(DevicePick) { return std::string(); }

std::string device_note(DevicePage) { return std::string(); }

void device_keep_awake(bool on)
{
#ifdef _WIN32
    /* the screen and the system stay up for as long as this thread asks; the request ends with `false` */
    SetThreadExecutionState(on ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
#elif defined(__linux__)
    if (on)
        (void)SDL_DisableScreenSaver();
    else
        (void)SDL_EnableScreenSaver();
#else
    (void)on;
#endif
}

float device_density() { return 0; }

/* dod3 --scan --selftest: the Linux side's text work and its choice of what
 * counts as a drive, on any system (a made-up /run/media in the temporary
 * folder; the links SteamOS makes there only where the system lets a program
 * make links). */
int device_selftest()
{
    int bad = 0;
    auto check = [&](bool ok, const char* what) {
        printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
        bad += !ok;
    };
    using namespace places;
    const std::string dirs = "# This file is written by xdg-user-dirs-update\n"
                             "XDG_DESKTOP_DIR=\"$HOME/Escritorio\"\n"
                             "XDG_DOWNLOAD_DIR=\"$HOME/Descargas\"\n"
                             "XDG_MUSIC_DIR=\"/mnt/big disk/Music/\"\n"
                             "XDG_TEMPLATES_DIR=\"$HOME/\"\n"
                             "XDG_PICTURES_DIR=\"Pictures\"\n";
    check(xdg_user_dir(dirs, "XDG_DOWNLOAD_DIR", "/home/deck") == "/home/deck/Descargas", "user-dirs.dirs: the downloads folder under $HOME");
    check(xdg_user_dir(dirs, "XDG_DESKTOP_DIR", "/home/deck") == "/home/deck/Escritorio", "user-dirs.dirs: the desktop folder");
    check(xdg_user_dir(dirs, "XDG_MUSIC_DIR", "/home/deck") == "/mnt/big disk/Music", "user-dirs.dirs: a whole path, the slash at its end dropped");
    check(xdg_user_dir(dirs, "XDG_TEMPLATES_DIR", "/home/deck").empty(), "user-dirs.dirs: a folder set to the home folder is none");
    check(xdg_user_dir(dirs, "XDG_PICTURES_DIR", "/home/deck").empty(), "user-dirs.dirs: not a whole path is none");
    check(xdg_user_dir(dirs, "XDG_VIDEOS_DIR", "/home/deck").empty(), "user-dirs.dirs: a folder the file does not name");
    check(xdg_user_dir("", "XDG_DOWNLOAD_DIR", "/home/deck").empty(), "user-dirs.dirs: no file");

    const std::string mounts = "/dev/nvme0n1p8 /home ext4 rw,relatime 0 0\n"
                               "/dev/mmcblk0p1 /run/media/deck/Storage ext4 rw,nosuid 0 0\n"
                               "/dev/sda1 /run/media/deck/USB\\040STICK exfat rw 0 0\n"
                               "//nas/share /media/nas cifs rw 0 0\n";
    check(mount_device(mounts, "/run/media/deck/Storage") == "/dev/mmcblk0p1", "mounts: the SD card's device");
    check(mount_device(mounts, "/run/media/deck/USB STICK") == "/dev/sda1", "mounts: a mount point with a space in it");
    check(mount_device(mounts, "/run/media/deck").empty(), "mounts: nothing mounted exactly there");
    check(storage_kind("/dev/mmcblk0p1", "/sys/devices/platform/mmc_host/mmc0/mmc0:aaaa/block/mmcblk0/mmcblk0p1") == Storage::SdCard,
          "kind: an SD card");
    check(storage_kind("/dev/sda1", "/sys/devices/pci0000:00/0000:00:14.0/usb2/2-1/2-1:1.0/host0/target0:0:0/0:0:0:0/block/sda/sda1") ==
              Storage::Usb,
          "kind: a disk on a USB bus");
    check(storage_kind("/dev/sda1", "/sys/devices/pci0000:00/0000:00:17.0/ata1/host0/target0:0:0/0:0:0:0/block/sda/sda1") == Storage::Other,
          "kind: a disk on no USB bus");
    check(storage_kind("//nas/share", "") == Storage::Other, "kind: a network share");

    /* a made-up /run/media: the user's own folder with an SD card and a USB
     * stick in it, another user's folder, a folder nobody may open, a drive
     * mounted by hand, a file */
    std::error_code ec;
    const fs::path top = fs::temp_directory_path(ec) / ("dod3-selftest-" + std::to_string((unsigned long long)dod3_now_us()));
    const fs::path media = top / "run" / "media";
    for (const char* d : { "deck/Storage", "deck/USB STICK", "root/secret", "locked", "byhand" }) fs::create_directories(media / d, ec);
    if (FILE* f = dod3::open_file(media / "a file", "wb")) fclose(f);
    bool linked = false;
    fs::create_directory_symlink(media / "deck" / "Storage", media / "Storage", ec);   /* as SteamOS has it */
    linked = !ec;
    const auto is_user = [](const std::string& n) { return n == "deck" || n == "root"; };
    const auto can_open = [](const fs::path& p) { return p.filename() != "locked"; };
    const std::vector<fs::path> got =
        mounted_under({ { media / "deck", false }, { top / "media" / "deck", false }, { media, true }, { top / "media", true } }, is_user,
                      can_open);
    std::set<std::string> names;
    for (const fs::path& g : got) {
        const auto rel = fs::relative(g, media, ec).generic_u8string();
        names.insert(std::string(rel.begin(), rel.end()));
    }
    check(names.count("deck/Storage") && names.count("deck/USB STICK"), "drives: what is mounted in the user's own folder");
    check(names.count("byhand") == 1, "drives: one mounted by hand under the shared folder");
    check(!names.count("deck") && !names.count("root"), "drives: users' own folders under the shared folder are not drives");
    check(!names.count("locked"), "drives: a folder that cannot be opened is left out");
    check(!names.count("a file"), "drives: a file is not one");
    if (linked)
        check(!names.count("Storage") && got.size() == 3, "drives: a link to a drive already listed is not listed again");
    else
        printf("skip  drives: the link to a drive already listed (this system let no link be made)\n");
    check(linked || got.size() == 3, "drives: three in all");
    fs::remove_all(top, ec);
    return bad;
}

}  // namespace dod3setup
