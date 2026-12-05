/*
 * The device setup's platform side: what the pages of src/ui/device_setup.cpp
 * need from the machine they run on, and nothing else. One implementation is
 * linked into a build:
 *
 *   src/os/device_desktop.cpp          Windows, Linux (the Steam Deck too) and
 *                                      macOS: the device pages in the desktop's
 *                                      own window, for a handheld and for tests
 *   src/os/console/setup_console.cpp   a games console (PS3RECOMP_HOST_CONSOLE)
 *   Android                            its own file, in place of the desktop's
 *                                      (`#ifdef __ANDROID__` in CMakeLists.txt's
 *                                      list): to be written; the notes below are
 *                                      for whoever writes it
 *
 * THE FLOW. The player copies their files into one folder, the *install
 * folder* beside the game; the setup looks through it (install/scan.h), shows
 * a checklist -- the game, update 1.01, the DLC and mods found -- and
 * installs what is ticked into `base` with the same engine as every other
 * setup (install/install.h). Nothing is typed and no file dialog is needed.
 * That folder is the only place looked in by itself, on every platform: not
 * a downloads folder, not removable storage. "Look in another folder" is
 * the player's own way out: it adds a folder to look in, through the
 * platform's own picker when it has one, else through a folder list the
 * pages draw themselves from device_places().
 *
 * WHAT A PLATFORM IMPLEMENTS (every function below; all are called on the
 * UI's thread unless said otherwise):
 *
 *   device_mode             are the device pages this build's setup
 *   device_roots            the install folder (and nothing found by guessing)
 *   device_install_folder   the one folder the player is told to copy to,
 *                           if there is one they can reach
 *   device_free_bytes       free space where the game is installed TO
 *   device_can_pick /       the platform's own folder and file pickers, if
 *   device_pick_start /     any. A pick is asynchronous: start it, and the
 *   device_pick_poll        pages ask every frame whether it has ended
 *   device_pick_hint        a sentence about a picker, if the player needs one
 *   device_places           where the pages' own folder list starts
 *   device_may_delete       may a source be deleted once it is installed
 *   device_note             one more line for the Installing or the Done
 *                           page, if any
 *   device_keep_awake       keep the screen on while an install runs
 *   device_density          the screen's pixels per design unit, if known
 *   device_selftest         its own checks of itself, if it has any
 *
 * SOURCES THAT ARE NOT PATHS. Everything a scan or a pick yields is an id in
 * an fs::path (install/source.h). Where the platform's picker gives no path
 * (Android: content:// URIs), register a SourceProvider before the first
 * frame and hand out ids of its own: fs::u8path(the URI). The provider gives
 * each a display name, a size, a reader that reads at any offset (wrap
 * whatever seekable stream the platform gives: a file descriptor, an
 * SDL_IOStream, read and seek callbacks under a lock) and a folder's
 * children. A stream that cannot seek is refused in open() with a sentence
 * for the player; the pages show it in the file's row.
 *
 * ANDROID, as far as it is known here. The game is installed into the app's
 * internal storage (it needs symbolic links); device_install_folder is the
 * app's folder on the shared storage (SDL_AndroidGetExternalStoragePath() +
 * "/install"), which a computer and the Files app can write to (or, if
 * nothing else can write there, an empty `shown`, and the pickers lead);
 * device_free_bytes is the internal storage's (the sources are often on the
 * same partition, so the whole install must fit beside them: the Done page's
 * offer to delete them matters there); device_can_pick(kPickFiles) with the
 * system's document picker, device_can_pick(kPickFolder) only if a folder
 * picker exists; device_may_delete for what lies in the install folder, and
 * for a picked document only if the provider's erase() can really delete it;
 * device_done_note: uninstalling the app deletes the game.
 *
 * TESTS, on any desktop build: DOD3_DEVICE_UI=1 makes the setup the device
 * pages (docs/DEBUGGING.md has the other switches).
 */
#pragma once
#include "install/scan.h"

#include <cstdint>
#include <string>
#include <vector>

namespace dod3setup {

/* Are the device pages this build's setup: always on a console and on a
 * phone; on a desktop when DOD3_DEVICE_UI=1 (the desktop's setup also opens
 * them from its first page, whatever this says). */
bool device_mode();

/* The folders a scan looks in by itself: the port's own install folder (own
 * = true, created here if it can be), with the label the player sees beside
 * a file found there and the depth to look to. That is all: the rule on
 * every platform is that files are looked for in the install folder alone,
 * so the player always knows where to put them and nothing is found by
 * surprise. (A list, because a platform may add folders the player picked
 * with its own picker in an earlier run, which are the player's choice;
 * give those a time limit if they may be slow.) */
std::vector<ScanRoot> device_roots(const fs::path& base);

/* The install folder as the player is told of it: where to copy files to.
 * `shown` is how the player finds it from outside the port (a console: the
 * path an FTP program shows; a phone: the path the Files app shows); the id
 * is device_roots()'s first. An empty `shown` says there is no folder to
 * point the player to (nothing else can write into the app's): the rows
 * then say to put the file on the device and point at it with Look in
 * Another Folder or Pick Files, and name no path. device_roots() may still
 * return the folder, and the scan looks in it. */
struct InstallFolder {
    fs::path id;
    std::string shown;
};
InstallFolder device_install_folder(const fs::path& base);

/* Free bytes on the file system the game is installed to (`base`); 0 if it
 * cannot be told (the pages then do not refuse an install for space). */
uint64_t device_free_bytes(const fs::path& base);

/* The platform's own pickers. kPickFolder: one folder, which becomes a root
 * to look in. kPickFiles: one or more files, each taken or refused by itself.
 * A platform may have either, both or neither; without kPickFolder the pages
 * draw their own folder list (device_places), and without kPickFiles there
 * is no "Pick files" button. */
enum class DevicePick { Folder, Files };
bool device_can_pick(DevicePick what);
/* Open the picker and return at once. False if it could not be opened. */
bool device_pick_start(DevicePick what);
/* Called every frame while a pick is open (the result may have arrived on
 * another thread: the platform locks). Busy while it is open; Done with the
 * ids picked (one folder, or the files); Cancelled if the player closed it. */
enum class PickState { Busy, Done, Cancelled };
PickState device_pick_poll(std::vector<fs::path>* ids);
/* A sentence the player needs to use that picker, in their language
 * already, shown in the rows that ask for a file; "" for none. (A phone:
 * which folders its picker cannot choose.) */
std::string device_pick_hint(DevicePick what);

/* Where the pages' own folder list starts: the drives, the home folder, the
 * mount points of removable storage. Each is a folder (a source) and what
 * the player sees it as. */
struct Place {
    fs::path id;
    std::string label;
};
std::vector<Place> device_places(const fs::path& base);

/* May this source be deleted once it is installed, if the player asks: by
 * default only what lies in the port's own install folder (`own`, the scan's
 * word for it). Never a file on removable storage or in a folder the player
 * pointed at, unless the platform has reason to offer it (a phone whose
 * picked copy sits on the same storage as the install). The pages delete
 * through source_erase(). */
bool device_may_delete(const fs::path& id, bool own);

/* One more line for a page, in the player's language already; "" for none.
 * (A phone, while installing: keep the app open until it is done. On Done:
 * uninstalling the app deletes the installed game.) */
enum class DevicePage { Installing, Done };
std::string device_note(DevicePage page);

/* Keep the screen on (true) while an install runs, and let it sleep again
 * (false). The install itself runs on a thread of its own, never in a frame. */
void device_keep_awake(bool on);

/* How many pixels one design unit must at least be for a finger: the
 * screen's density in pixels per dp (1 at 160 dpi) where the platform knows
 * it, else 0. The pages scale by the larger of this and the window's height
 * over 720, so a row is at least 48 dp tall on a small dense screen and the
 * pages make do with fewer design units. */
float device_density();

/* The platform's own checks of itself, for `dod3 --scan --selftest`: how
 * many failed, each printed as a line. A platform with none returns 0. */
int device_selftest();

}  // namespace dod3setup
