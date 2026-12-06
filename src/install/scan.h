/*
 * Finding the player's files without asking for each: the setup of a device
 * that has no file picker to speak of (a games console, a handheld, a phone:
 * src/ui/device_setup.cpp) is given a few folders to look in -- its own
 * install folder, removable storage, a folder the player pointed at -- and
 * this says what in them the installer takes.
 *
 * A file is told by what it is, never by its name: its first bytes say
 * whether it is a PS3 package, a .zip or an ISO 9660 image, a folder is a
 * disc when it holds PS3_GAME/PARAM.SFO, and each of those is then handed to
 * identify() (install/install.h), which reads headers only: a package's
 * header, table and footer, an image's directory, PARAM.SFO and EBOOT.BIN (26
 * MB, hashed), and the game's file list (PS3TOC.TXT, under 1 MB), which every
 * file it names is checked against by its size. Nothing else of a 15 GB file
 * is read. What identify() takes is
 * `found`; what it refuses is `refused` with its sentence and the heading it
 * belongs under (meant_as), when it has to do with this game or lies in the
 * port's own install folder -- a package for another game in a downloads
 * folder is nobody's mistake and is left out. Folders nobody keeps a game's
 * files in are not looked into: hidden ones, a drive's trash and lost+found,
 * a Steam library (steamapps: an SD card is often one, with thousands of
 * files).
 *
 * No UI and no platform in here (but for --selftest, which also runs the
 * platform's checks of itself); it reads through install/source.h, so a
 * root may be a folder of the platform's own kind. `dod3 --scan <folder>...`
 * prints what a scan finds (scan_cli).
 */
#pragma once
#include "install/install.h"

#include <atomic>
#include <string>
#include <vector>

namespace dod3setup {

/* A folder to look in. */
struct ScanRoot {
    fs::path id;         /* the folder (a source) */
    std::string label;   /* for the player, where a file was found: "Install folder", "USB drive (E:)" */
    bool own = false;    /* the port's own install folder: what was installed from it may be deleted after */
    int depth = 2;       /* how many levels of folders below it are looked into; 0: its own files only */
    int cap_ms = 0;      /* how long looking through it may take; 0: as long as it takes. A network mount or
                          * a card full of small files is cut short there, with what was found till then */
};

/* A file or a folder the installer takes, or one it refuses. */
struct Found {
    Source src;          /* set() when it is taken */
    std::string err;     /* when it is refused: why (identify's sentence) */
    SourceKind meant = SourceKind::Unknown;   /* refused: the heading it belongs under, if any */
    fs::path id;
    std::string name;    /* the file's or the folder's own */
    uint64_t size = 0;   /* a file's size; a folder's: what installs from it */
    int root = -1;       /* which of the roots; -1: added by itself (scan_one) */
    std::string where;   /* that root's label */
    bool own = false;    /* in the port's own install folder */
};

/* A running scan, seen from another thread. */
struct ScanProgress {
    std::atomic<bool> cancel{ false };
    std::atomic<uint64_t> looked{ 0 };   /* files and folders looked at so far */
};

struct ScanResult {
    std::vector<Found> found;      /* in the order of the roots */
    std::vector<Found> refused;
    uint64_t looked = 0;
    std::vector<int> unreadable;   /* the roots that are not there or cannot be read */
    std::vector<int> cut_short;    /* the roots whose time ran out (ScanRoot::cap_ms) before their end */
};

/* Look through the roots. `skip`: folders not looked into (the install itself:
 * its game/disc would pass for a disc). Stops early, with what it has, once
 * progress->cancel is set. */
ScanResult scan(const std::vector<ScanRoot>& roots, const std::vector<fs::path>& skip, ScanProgress* progress);

/* One file or folder the player pointed at, taken or refused as the scan
 * would; refused, it is always told about (`where` and `own` are the
 * caller's). */
Found scan_one(const fs::path& id, const std::string& where, bool own);

/* dod3 --scan [--cap-ms=<n>] <folder>...: each folder as a root (the first as
 * the port's own), three levels deep, for n milliseconds each at most; a line
 * per file found or refused. 0 when the game and, if this build needs it, the
 * update were found.
 * dod3 --scan --selftest: the scan's, the disc check's (toc_selftest,
 * install/iso.h) and the platform's own checks of themselves
 * (device_selftest, install/device.h) on a made-up tree in the temporary
 * folder and made-up file lists; 0 when they all pass. */
int scan_cli(const std::vector<fs::path>& folders);

}  // namespace dod3setup
