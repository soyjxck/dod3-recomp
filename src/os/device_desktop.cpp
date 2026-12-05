/*
 * The device setup's platform side (install/device.h) on a desktop system:
 * Windows, Linux -- the Steam Deck in its game mode above all, where the
 * system's file dialog does not read the pad -- and macOS. The device pages
 * (src/ui/device_setup.cpp) run in the desktop's own window; this says where
 * they look.
 *
 *   the install folder   `install` in the folder the game is installed to
 *                        (beside the program; on Linux the data folder when
 *                        the program's own cannot be written to)
 *   also looked in       the downloads folder and the desktop (one level),
 *                        and removable storage two levels deep: on Windows
 *                        every removable drive, on Linux what is mounted
 *                        under /run/media/<user>, /run/media and /media (an
 *                        SD card, a USB drive), on macOS /Volumes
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
#include "ui/ui.h"
#include "util.h"

#include <cstdlib>
#include <cstring>
#include <set>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#elif defined(__linux__)
#include <SDL2/SDL.h>   /* the screen saver, held off while an install runs */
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
    const wchar_t* h = _wgetenv(L"USERPROFILE");
    return h ? fs::path(h) : fs::path();
#else
    const char* h = getenv("HOME");
    return h && *h ? fs::path(h) : fs::path();
#endif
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
    const fs::path h = home_dir();
    return h.empty() ? fs::path() : h / "Downloads";
}

/* Removable storage that is in now: each a folder and what the player knows it as. */
std::vector<Place> removable()
{
    std::vector<Place> v;
    std::error_code ec;
#ifdef _WIN32
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (!(drives & (1u << i))) continue;
        const wchar_t root[4] = { (wchar_t)(L'A' + i), L':', L'\\', 0 };
        if (GetDriveTypeW(root) != DRIVE_REMOVABLE) continue;
        const std::string letter = std::string(1, (char)('A' + i)) + ":";
        v.push_back({ fs::path(root), trf("USB drive ({1})", letter) });
    }
#else
    /* what the desktop mounts for the user, and what is mounted by hand */
    std::vector<fs::path> parents;
#ifdef __APPLE__
    parents.push_back("/Volumes");
#else
    if (const char* u = getenv("USER"); u && *u) {
        parents.push_back(fs::path("/run/media") / u);
        parents.push_back(fs::path("/media") / u);
    }
    parents.push_back("/run/media");
    parents.push_back("/media");
#endif
    std::set<std::string> seen;
    for (const fs::path& parent : parents) {
        for (fs::directory_iterator it(parent, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code ec2;
            if (!it->is_directory(ec2)) continue;   /* (a link to a folder is one) */
            const fs::path real = fs::weakly_canonical(it->path(), ec2);
            if (ec2 || real == "/" || !seen.insert(utf8(real)).second) continue;
            /* a user's folder under /run/media or /media is a parent, not a drive */
            bool is_parent = false;
            for (const fs::path& other : parents) is_parent |= other == it->path();
            if (is_parent) continue;
            v.push_back({ it->path(), trf("Storage ({1})", utf8(it->path().filename())) });
        }
    }
#endif
    return v;
}

fs::path own_folder(const fs::path& base) { return base / "install"; }

/* a pick through the system's dialog: it blocks, so it is over by the first poll */
bool g_picked = false;
std::vector<fs::path> g_pick;

}  // namespace

bool device_mode()
{
#ifdef __ANDROID__
    return true;   /* (until Android has a file of its own: install/device.h) */
#else
    return env_on("DOD3_DEVICE_UI");
#endif
}

std::vector<ScanRoot> device_roots(const fs::path& base)
{
    std::error_code ec;
    fs::create_directories(own_folder(base), ec);
    std::vector<ScanRoot> roots = { { own_folder(base), tr("Install folder"), true, 2 } };
    const fs::path dl = downloads_dir();
    if (!dl.empty() && fs::is_directory(dl, ec)) roots.push_back({ dl, tr("Downloads"), false, 1 });
    for (const Place& p : removable()) roots.push_back({ p.id, p.label, false, 2 });
    const fs::path home = home_dir();
    if (!home.empty() && fs::is_directory(home / "Desktop", ec)) roots.push_back({ home / "Desktop", tr("Desktop"), false, 1 });
    return roots;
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
    const fs::path dl = downloads_dir(), home = home_dir();
    if (!dl.empty() && fs::is_directory(dl, ec)) v.push_back({ dl, tr("Downloads") });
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

bool device_may_delete(const fs::path&, bool own) { return own; }

std::string device_done_note() { return std::string(); }

void device_keep_awake(bool on)
{
#ifdef _WIN32
    /* the screen and the system stay up for as long as this thread asks; the request ends with `false` */
    SetThreadExecutionState(on ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
#elif defined(__linux__)
    if (on)
        SDL_DisableScreenSaver();
    else
        SDL_EnableScreenSaver();
#else
    (void)on;
#endif
}

float device_density() { return 0; }

}  // namespace dod3setup
