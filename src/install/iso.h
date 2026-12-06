/*
 * The installer's disc reader: a decrypted ISO 9660 image or a folder holding
 * PS3_GAME, checked to be Drakengard 3 (BLUS31197, version 01.00) by its
 * PARAM.SFO and the hash of its EBOOT.BIN, then read and copied to game/disc/.
 * The whole install is src/install/install.h.
 */
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <filesystem>

namespace dod3setup {

namespace fs = std::filesystem;

/* SHA-256 of the build's inputs, as lowercase hex. */
extern const char* const kEbootElfSha256;      /* the disc's EBOOT.BIN decrypted (1.00) */
extern const char* const kEbootBinSha256;      /* the disc's PS3_GAME/USRDIR/EBOOT.BIN */
extern const char* const kTitleId;             /* BLUS31197 */
extern const char* const kAppVer;              /* 01.00 */

std::string sha256_file(const fs::path& p);    /* "" if unreadable */

/* PARAM.SFO's TITLE_ID and APP_VER; false if it is not an SFO. */
bool param_sfo(const std::vector<uint8_t>& sfo, std::string* title_id, std::string* app_ver);

/* One of PARAM.SFO's values by its key ("TITLE"), as text up to its first
 * NUL; false if it is not an SFO or has no such key. */
bool param_sfo_text(const std::vector<uint8_t>& sfo, const char* key, std::string* value);

/* Is the game installed under `base` (game/disc): the disc, or the PSN
 * package laid out as it? */
bool disc_installed(const fs::path& base);

/* A disc to install from: an ISO 9660 image or a folder holding PS3_GAME. */
struct DiscFile {
    std::string path;
    uint64_t offset = 0, size = 0;
    fs::path id;   /* a folder's file: its source (install/source.h) */
};   /* path uses '/', offset is the image byte offset */
struct Disc {
    bool is_iso = false;
    fs::path source;
    std::vector<DiscFile> files;
    uint64_t total = 0;
};

/* List the disc and check it is the right one: PARAM.SFO's title and version,
 * and EBOOT.BIN's hash (a disc image still under disc encryption, or another
 * release, fails here); then that it is whole: an image as long as its files
 * reach, and every file the title's file list names there, with its size
 * (toc_gaps). Sizes only, nothing of the files is read; DOD3_DISC_CHECK=0
 * leaves that part out. On failure `err` says what to do. */
bool open_disc(const fs::path& source, Disc* disc, std::string* err);

/* The title's file list, PS3TOC.TXT in the game's folder (the disc's
 * PS3_GAME/USRDIR/SQEX03GAME), against what a source holds. The list is a
 * line a file, "<size> <uncompressed size> <path> 0", the path from the
 * folder above the list's ("..\Sqex03Game\CookedPS3\CORE.xxx"), and the
 * title takes each file's size from it: a file it names that is not there is
 * a read error when the title gets to it (a movie, on a disc copied without
 * its MOVIES folder). Only the game's own lines (..\Sqex03Game\...) are
 * checked: those for ..\Engine and ..\Binaries name the build's tools and
 * developer executables, which no released disc has, and the list's own
 * line gives its size from before it was finished.
 *
 * `have(key, &size)`: does the source hold the file `key` -- its path under
 * USRDIR, upper case, '/' between names ("SQEX03GAME/COOKEDPS3/CORE.XXX") --
 * 0 no, 1 yes (its size in `size`), 2 it is not to be checked. */
struct TocGaps {
    size_t checked = 0;                      /* lines checked */
    size_t missing = 0, wrong = 0;           /* files not there; there with another size */
    std::string first_missing, first_wrong;  /* the first of each, in the list's order, as a key */
};
TocGaps toc_gaps(const std::vector<uint8_t>& toc, const std::function<int(const std::string&, uint64_t*)>& have);

/* The list's checks of themselves, on made-up lists (dod3 --selftest); the
 * number that failed. */
int toc_selftest();

/* Is the file an ISO 9660 image at all: its volume descriptor's signature,
 * nothing more (cheap; the scan's first look at a file). */
bool is_iso9660(const fs::path& p);

/* A disc image's or a disc folder's title ID, from its PARAM.SFO alone
 * (nothing is hashed); "" if it is not a PS3 game disc. */
std::string disc_title_id(const fs::path& source);

/* Read one file of the disc whole (PARAM.SFO and the like). */
bool read_disc_file(const Disc& disc, const std::string& path, std::vector<uint8_t>* out);

/* Copy the disc's files into `dest` (created). progress(done, total) returns
 * false to cancel. */
bool copy_disc(const Disc& disc, const fs::path& dest, const std::function<bool(uint64_t, uint64_t)>& progress,
               std::string* err);

}  // namespace dod3setup
