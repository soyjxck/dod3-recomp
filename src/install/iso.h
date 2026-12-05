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
 * release, fails here). On failure `err` says what to do. */
bool open_disc(const fs::path& source, Disc* disc, std::string* err);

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
