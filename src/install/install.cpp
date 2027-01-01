/* The installer's core: see install/install.h. */
#include "install/install.h"
#include "install/iso.h"
#include "install/pkg.h"
#include "install/source.h"
#include "install/crypto.h"
#include "install/zip.h"
#include "cpu/eboot.h"
#include "lang.h"
#include "util.h"

#include <zlib.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <bit>
#include <chrono>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <system_error>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winioctl.h>
#endif

namespace dod3setup {

namespace {

/* The 1.01 update package: its content ID, and the SHA-1 its last 32 bytes
 * carry (= the checksum Sony's update server lists for it). */
const char kUpdateId[] = "UP0082-BLUS31197_00-DOD3PATCH0000000";
const char kUpdateSha1[] = "d71bc929d53703bf6899cb18d6041bcc7ecb5419";
const char kDlcPrefix[] = "UP0082-NPUB31251_00-";
const char kUkrDlcPrefix[] = "UP0082-NPUB31251_00-UKRPROTO";
/* The US PSN release (NPUB31251): its game package (1.00) and its own 1.01
 * update, by the SHA-1 their last 32 bytes carry. The game's files are the
 * disc's but for an executable of its own and COALESCED_INT.BIN, both under
 * the buyer's licence; the disc release's update brings both. Its own update
 * is the disc release's 1.01 files with another such executable, so it is
 * not taken. */
const char kPsnGameId[] = "UP0082-NPUB31251_00-DOD3MAINGAME0000";
const char kPsnGameSha1[] = "e93a19fae13a5f5d332a311d91d939fcf4987514";
const char kPsnUpdateSha1[] = "4a0ad3c8fd7abe8937da712aec8e4df519fe6250";
/* The European PSN release (NPEB01407): a build of its own, not supported. */
const char kEuPrefix[] = "EP0082-NPEB01407_00-";
/* SHA-256 of the disc's PS3TOC.TXT, which the PSN package's becomes. */
const char kDiscTocSha256[] = "7b33d9c816018889ebfb4e1caf6aa6daa51ab5d51df05d358d2ca98938e1d6c5";
/* SHA-256 of the update's EBOOT.BIN as an ELF (1.01); the disc's (1.00) is
 * install/iso.h's kEbootElfSha256. */
const char kElf101Sha256[] = "ed89e80f2336a948074c32151d2cadfb6965d174a15d9c067aeeff97c21e7e6c";

/* The DLC packs and mods the setup handles by name. */
const char kVoicePackId[] = "ADDJAPANESEVOICE";
const char kUndubId[] = "UNDUB";
const int kChapters = 6;   /* the DLC chapters: ADDSCENARIO00000 (Zero's) to 00005 (Five's) */

using dod3::utf8;

fs::path update_dir(const fs::path& base) { return base / "game/disc/game/BLES00000"; }
fs::path dlc_dir(const fs::path& base) { return base / "game/disc/game/NPUB31251"; }
fs::path jpv_dir(const fs::path& base) { return dlc_dir(base) / "USRDIR/DLC_JPV"; }   /* the voice pack's own folder */
fs::path mods_dir(const fs::path& base) { return base / "game/mods"; }
/* each mod's file list and the update's files it replaced (install.h) */
fs::path modfiles_dir(const fs::path& base) { return base / "game/modfiles"; }
fs::path staging(const fs::path& base) { return base / "game/setup.partial"; }

/* a DLC chapter's folder name: "ADDSCENARIO0000" and its number */
std::string chapter_dir(int i) { return "ADDSCENARIO0000" + std::to_string(i); }

/* the title ID in a content ID: "UP0082-BLUS31197_00-..." -> "BLUS31197"; "" if it is too short */
std::string cid_title(const std::string& cid) { return cid.size() >= 16 ? cid.substr(7, 9) : ""; }

/* a source file's first four bytes, big-endian; `err` set if it cannot be opened */
uint32_t magic(const fs::path& p, std::string* err)
{
    const std::unique_ptr<SourceReader> f = source_open(p, err);
    uint8_t m[4] = {};
    if (f && !f->read(0, m, 4)) m[0] = 0;
    return dod3_be32(m);
}

/* a source's name without its extension */
std::string source_stem(const fs::path& p)
{
    const std::string n = source_name(p);
    const size_t dot = n.rfind('.');
    return dot == std::string::npos || dot == 0 ? n : n.substr(0, dot);
}

/* A whole file into memory; false if it cannot be read or is over `max` bytes. */
bool read_file(const fs::path& p, uint64_t max, std::vector<uint8_t>* out)
{
    std::error_code ec;
    const uint64_t n = fs::file_size(p, ec);
    if (ec || n > max) return false;
    FILE* f = dod3::open_file(p, "rb");
    if (!f) return false;
    out->resize((size_t)n);
    const bool ok = fread(out->data(), 1, out->size(), f) == out->size();
    fclose(f);
    return ok;
}

/* A whole file written; false if it could not be. */
bool write_file(const fs::path& p, const void* data, size_t n)
{
    FILE* f = dod3::open_file(p, "wb");
    if (!f) return false;
    const bool wrote = fwrite(data, 1, n, f) == n;
    return fclose(f) == 0 && wrote;
}
bool write_file(const fs::path& p, const std::string& s) { return write_file(p, s.data(), s.size()); }

static bool write_index(const fs::path& path, const std::string& text)
{
    fs::path tmp = path;
    tmp += ".tmp";
    std::error_code ec;
    if (!write_file(tmp, text)) return false;
    fs::rename(tmp, path, ec);
    return !ec;
}

/* A text file's lines, without their line ends; empty if it cannot be read. */
std::vector<std::string> read_lines(const fs::path& p)
{
    std::vector<std::string> lines;
    std::vector<uint8_t> d;
    if (!read_file(p, 64u << 20, &d)) return lines;
    std::string l;
    for (uint8_t c : d) {
        if (c == '\n') {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(l);
            l.clear();
        } else
            l += (char)c;
    }
    if (!l.empty()) lines.push_back(l);
    return lines;
}

/* fs::rename, tried again for a few seconds while it is refused: right after
 * thousands of files are written, a scanner (Windows Defender, the search
 * indexer) may still hold one of them open, and the folder cannot move until
 * it lets go ("Access is denied"). */
void move_patiently(const fs::path& from, const fs::path& to, std::error_code& ec)
{
    for (int i = 0;; i++) {
        fs::rename(from, to, ec);
        if (!ec || i == 20) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}

/* Move everything under `from` into `to`, file by file (same volume: each a
 * rename), replacing what is there; then remove `from`. */
bool merge_move(const fs::path& from, const fs::path& to, std::string* err)
{
    std::error_code ec;
    fs::create_directories(to, ec);
    for (fs::directory_iterator it(from, ec), end; it != end && !ec; it.increment(ec)) {
        const fs::path t = to / it->path().filename();
        if (it->is_directory(ec)) {
            if (!merge_move(it->path(), t, err)) return false;
            continue;
        }
        if (fs::is_directory(t, ec)) fs::remove_all(t, ec);
        move_patiently(it->path(), t, ec);
        if (ec) {
            *err = dod3::trf("could not move {1} into place: {2}", utf8(it->path().filename()), dod3::error_text(ec));
            return false;
        }
    }
    if (ec) {
        *err = dod3::trf("could not read {1}: {2}", utf8(from), dod3::error_text(ec));
        return false;
    }
    fs::remove(from, ec);
    return true;
}

/* ---- links onto the disc (the game-data layout) -------------------------- */

/* Is `p` a link (a junction or a symlink), whatever it points at? */
bool is_link(const fs::path& p)
{
#ifdef _WIN32
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    std::error_code ec;
    return fs::is_symlink(fs::symlink_status(p, ec));
#endif
}

/* Remove the link itself, never what it points at. */
bool remove_link(const fs::path& p)
{
#ifdef _WIN32
    return RemoveDirectoryW(p.c_str()) != 0;
#else
    std::error_code ec;
    return fs::remove(p, ec);
#endif
}

/* A directory link at `link` onto `target`. On Windows a junction (unlike a
 * symlink it needs no privilege; it holds an absolute path, so a moved folder
 * is repaired at the next boot), elsewhere a relative symlink. */
bool make_link(const fs::path& target, const fs::path& link)
{
    std::error_code ec;
#ifdef _WIN32
    const std::wstring abs = fs::absolute(target, ec).wstring();
    if (abs.size() < 3 || abs[1] != L':') return false;   /* a junction needs a drive path */
    const std::wstring sub = L"\\??\\" + abs;
    if (!CreateDirectoryW(link.c_str(), nullptr)) return false;
    HANDLE h = CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        RemoveDirectoryW(link.c_str());
        return false;
    }
    /* REPARSE_DATA_BUFFER, mount-point form (ntifs.h): tag, data length,
     * reserved; substitute name offset/length, print name offset/length
     * (bytes); the two names, each NUL-terminated */
    const size_t subb = sub.size() * 2, absb = abs.size() * 2;
    std::vector<uint8_t> buf(16 + subb + 2 + absb + 2);
    auto put16 = [&](size_t o, size_t v) {
        buf[o] = (uint8_t)v;
        buf[o + 1] = (uint8_t)(v >> 8);
    };
    const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
    memcpy(&buf[0], &tag, 4);
    put16(4, buf.size() - 8);
    put16(8, 0);
    put16(10, subb);
    put16(12, subb + 2);
    put16(14, absb);
    memcpy(&buf[16], sub.c_str(), subb);
    memcpy(&buf[16 + subb + 2], abs.c_str(), absb);
    DWORD got = 0;
    const BOOL ok =
        DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, buf.data(), (DWORD)buf.size(), nullptr, 0, &got, nullptr);
    CloseHandle(h);
    if (!ok) RemoveDirectoryW(link.c_str());
    return ok != 0;
#else
    fs::create_directory_symlink(fs::relative(target, link.parent_path(), ec), link, ec);
    return !ec;
#endif
}

size_t count_files(const fs::path& d)
{
    std::error_code ec;
    size_t n = 0;
    for (fs::recursive_directory_iterator it(d, ec), end; it != end && !ec; it.increment(ec))
        if (it->is_regular_file(ec)) n++;
    return n;
}

/* ---- replacing the disc ----------------------------------------------- */

/* What is the disc's in game/disc; everything else there (game/: the update,
 * the DLC, the game data and its links onto the disc; cache/) is kept. */
bool disc_entry(const fs::path& name)
{
    const std::string n = utf8(name);
    return n == "PS3_GAME" || n == "PS3_DISC.SFB" || n == "PS3_UPDATE";
}

/* A disc swap moves the old game/disc to staging/old, the new copy in, then
 * the old copy's own entries back. Finish one that was cut short, or put back
 * what a failed one moved. False if something could not be put back; it then
 * stays in staging/old, and nothing there is deleted. */
bool settle_old(const fs::path& base, std::string* err)
{
    std::error_code ec;
    const fs::path old = staging(base) / "old", final_dir = base / "game/disc";
    if (!fs::exists(old, ec)) return true;
    if (!fs::exists(final_dir, ec)) {
        move_patiently(old, final_dir, ec);
        if (ec) {
            *err = dod3::trf("could not put the previous copy back from {1}: {2}", utf8(old), dod3::error_text(ec));
            return false;
        }
        return true;
    }
    std::vector<fs::path> keep;
    for (fs::directory_iterator it(old, ec), end; it != end && !ec; it.increment(ec))
        if (!disc_entry(it->path().filename())) keep.push_back(it->path().filename());
    for (const fs::path& n : keep) {
        if (fs::exists(final_dir / n, ec)) {
            *err = dod3::trf("{1} is both in the new copy and in {2}", utf8(n), utf8(old));
            return false;
        }
        move_patiently(old / n, final_dir / n, ec);
        if (ec) {
            *err = dod3::trf("could not move {1} back from {2}: {3}", utf8(n), utf8(old), dod3::error_text(ec));
            return false;
        }
    }
    fs::remove_all(old, ec);   /* only the old disc's own files are left */
    return true;
}

/* A DLC package that holds only licence files (.EDAT): NoPayStation's "FIX"
 * packages, which swap the packs' licences for ones a free RAP unlocks. The
 * port reads the DLC without licences, so they are not wanted. */
bool licence_only(const Pkg& pkg)
{
    bool licences = false;
    for (const PkgEntry& e : pkg.entries) {
        if (e.dir || !e.name.starts_with("USRDIR/")) continue;
        if (!e.name.ends_with(".EDAT")) return false;
        licences = true;
    }
    return licences;
}

/* ---- mods -------------------------------------------------------------------
 * The ones known by name: the Spanish translation by Traducciones Vacuno
 * (TraduSquare, v1.1, for BLUS31197 1.01), as its packages and its movie
 * archive, and the DLC chapters' Japanese voices (the DLC Undub by Canzah and
 * Slow). The packages are homebrew ones, most with no checksum in their
 * footer: each is told by its size and QA digest and checked against its
 * SHA-1 as it is installed. Any other package for the game is a mod too
 * (identify_mod_pkg), named by what it calls itself or by its file. */
struct KnownPkg {
    const char* id;
    uint64_t size;
    const char* qa;      /* the header's QA digest */
    const char* sha1;    /* of all but the last 32 bytes, as extract() hashes it */
};
const KnownPkg kKnownPkgs[] = {
    { "ES-GAME", 537394384, "12034f397b199249954df576786cc78f", "99823fc1dcdfb442d16e07f38eeed48966da0910" },
    { "ES-DATA", 1525988592, "0fbad69750dfe5c7c559a30cfbc89a61", "8ed55ecea67c554189294c5f646b95b11ec77df1" },
    { "ES-DLC", 291400080, "e5f6b1e037ae01edf7ce89e307a02b2e", "5561c8e5e8c21ee041e7bbf81eacdf6146a69dcf" },
    { "ES-JPV", 445111920, "d1b828cfd2c518489b631840cdbbe2df", "4e30202af512b485209cc2034ae7c3ff93461e40" },
};
/* MOVIES.zip: its five movies, by name and CRC-32 */
const struct {
    const char* name;
    uint32_t crc;
} kEsMovies[] = {
    { "D3_OPN_TEST.BIK", 0xde105c0au }, { "M1040_E0900.BIK", 0x2f3f7de9u }, { "M2040_E0070.BIK", 0x9d2985a8u },
    { "M5320_E0010.BIK", 0xc6c15805u }, { "STARTLOAD.BIK", 0x5f67cbc8u },
};

std::string upper(std::string s)
{
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}

std::string upper_slash(std::string s)
{
    for (char& c : s) c = c == '\\' ? '/' : (char)toupper((unsigned char)c);
    return s;
}

const KnownPkg* known_pkg(const Pkg& pkg)
{
    for (const KnownPkg& k : kKnownPkgs)
        if (pkg.file_size == k.size && to_hex(pkg.qa, 16) == k.qa) return &k;
    return nullptr;
}

std::string mod_name(const std::string& id)
{
    for (const DlcInfo& m : known_mods())
        if (id == m.id) return m.name;
    return id;
}

/* The file list the title reads its files' sizes from; a mod's own is not
 * installed as a file of the mod (compose_tocs). */
const char kTocName[] = "PS3TOC.TXT";
bool is_toc(const fs::path& rel) { return upper(utf8(rel.filename())) == kTocName; }

/* The script package, where a mod's would go (mod_layout): the port's
 * Settings pages are made to the update's own, and put into a mod's as far
 * as that has the same functions (src/patches/menu_patch.cpp). */
const char kScriptPackage[] = "patch/SQEX03GAME/COOKEDPS3/SQEX03GAME.XXX";
/* A movie archive's movies, in place of the disc's. */
const char kMoviesDir[] = "PS3_GAME/USRDIR/SQEX03GAME/MOVIES";

/* Where a mod package's file goes, by its path in the package and the title
 * it is for: "patch/..." into the update's PATCH folder (as the console has
 * it), "tree/..." into game/mods at the path under game/disc it stands in for
 * (the game-data install's files, the DLC's, the disc's), "" left out without
 * a word (the package's own PARAM.SFO, icons, package.conf); nothing if the
 * port has no use for it -- an EBOOT.BIN (the port is its own executable),
 * system modules, trophies and licences, a folder the title does not read --
 * which the player is told (ModInfo). The path is upper case whatever the
 * package's spelling: the title asks for its files so.
 *
 * NPUB31251 is also the US PSN release, whose own folders (USRDIR/SQEX03GAME,
 * ENGINE, BINARIES) are the disc's PS3_GAME/USRDIR here. Of those the title
 * reads COOKEDPS3 and COOKEDSOUND through its game-data install, so a mod's
 * files for them go there; its plain files, not licensed ones (.EDAT). */
std::optional<std::string> mod_layout(const std::string& title, const std::string& name)
{
    if (name.find('/') == std::string::npos) return "";
    const std::string u = upper(name);
    auto in = [&](const char* folder) { return u.starts_with(folder) && u.size() > strlen(folder); };
    if (!in("USRDIR/") || u == "USRDIR/EBOOT.BIN" || u.ends_with(".SPRX") || u.ends_with(".SELF")) return std::nullopt;
    const std::string rel = u.substr(sizeof "USRDIR/" - 1);
    if (in("USRDIR/PATCH/")) return "patch/" + rel.substr(sizeof "PATCH/" - 1);
    if (title == "BLUS31197") {
        if (in("USRDIR/FIOS-UNREALENGINE3/")) return "tree/game/BLES00000DATA/" + u;
        if (in("USRDIR/SQEX03GAME/COOKEDPS3/") || in("USRDIR/SQEX03GAME/COOKEDSOUND/"))
            return "tree/game/BLES00000DATA/USRDIR/FIOS-UNREALENGINE3/" + rel;
        if (in("USRDIR/SQEX03GAME/") || in("USRDIR/ENGINE/") || in("USRDIR/BINARIES/")) return "tree/PS3_GAME/" + u;
    } else if (title == "NPUB31251") {
        if (in("USRDIR/DLC/") || in("USRDIR/DLC_JPV/")) return "tree/game/NPUB31251/" + u;
        if (u.ends_with(".EDAT")) return std::nullopt;
        if (in("USRDIR/SQEX03GAME/COOKEDPS3/") || in("USRDIR/SQEX03GAME/COOKEDSOUND/"))
            return "tree/game/BLES00000DATA/USRDIR/FIOS-UNREALENGINE3/" + rel;
        if (in("USRDIR/SQEX03GAME/") || in("USRDIR/ENGINE/") || in("USRDIR/BINARIES/")) return "tree/PS3_GAME/" + u;
    }
    return std::nullopt;
}

/* Where a .zip entry goes for a cooked-asset or movie mod archive: "patch/..."
 * or "tree/...", "" quietly skipped (root metadata/readme), std::nullopt
 * unused/unrecognised. */
bool zip_cooked_ext(const std::string& u)
{
    return u.ends_with(".XXX") || u.ends_with(".BIN") || u.ends_with(".TXT") || u.ends_with(".BIK") ||
           u.ends_with(".UNCOMPRESSED_SIZE") || u.ends_with(".PO");
}

std::optional<std::string> zip_layout(const std::string& raw_name, const std::string& strip = "")
{
    std::string u = upper_slash(raw_name);
    while (u.starts_with("./")) u.erase(0, 2);
    if (!strip.empty()) {
        if (!u.starts_with(strip)) return "";
        u.erase(0, strip.size());
    }
    if (u.empty()) return "";
    auto in = [&](const char* folder) { return u.starts_with(folder) && u.size() > strlen(folder); };
    if (u == "EBOOT.BIN" || u == "USRDIR/EBOOT.BIN" || u == "PS3_GAME/USRDIR/EBOOT.BIN" || u.ends_with(".SPRX") ||
        u.ends_with(".SELF") || u.ends_with(".EDAT"))
        return std::nullopt;
    if (in("USRDIR/PATCH/")) {
        return zip_cooked_ext(u) ? std::optional<std::string>("patch/" + u.substr(sizeof "USRDIR/PATCH/" - 1))
                                 : std::nullopt;
    }
    if (in("PS3_GAME/USRDIR/")) {
        const std::string sub = u.substr(sizeof "PS3_GAME/" - 1);   /* "USRDIR/..." */
        if (sub.starts_with("USRDIR/SQEX03GAME/COOKEDPS3/") || sub.starts_with("USRDIR/SQEX03GAME/COOKEDSOUND/")) {
            return zip_cooked_ext(u) ? std::optional<std::string>("tree/game/BLES00000DATA/USRDIR/FIOS-UNREALENGINE3/" +
                                                                  sub.substr(sizeof "USRDIR/" - 1))
                                     : std::nullopt;
        }
        if (sub.starts_with("USRDIR/SQEX03GAME/") || sub.starts_with("USRDIR/ENGINE/") ||
            sub.starts_with("USRDIR/BINARIES/")) {
            return zip_cooked_ext(u) ? std::optional<std::string>("tree/PS3_GAME/" + sub) : std::nullopt;
        }
        return std::nullopt;
    }
    if (in("USRDIR/FIOS-UNREALENGINE3/")) {
        return zip_cooked_ext(u) ? std::optional<std::string>("tree/game/BLES00000DATA/" + u) : std::nullopt;
    }
    if (in("USRDIR/DLC/") || in("USRDIR/DLC_JPV/")) {
        return zip_cooked_ext(u) ? std::optional<std::string>("tree/game/NPUB31251/" + u) : std::nullopt;
    }
    if (in("USRDIR/SQEX03GAME/COOKEDPS3/") || in("USRDIR/SQEX03GAME/COOKEDSOUND/")) {
        return zip_cooked_ext(u) ? std::optional<std::string>("tree/game/BLES00000DATA/USRDIR/FIOS-UNREALENGINE3/" +
                                                              u.substr(sizeof "USRDIR/" - 1))
                                 : std::nullopt;
    }
    if (in("USRDIR/SQEX03GAME/") || in("USRDIR/ENGINE/") || in("USRDIR/BINARIES/")) {
        return zip_cooked_ext(u) ? std::optional<std::string>("tree/PS3_GAME/" + u) : std::nullopt;
    }
    if (in("SQEX03GAME/COOKEDPS3/") || in("SQEX03GAME/COOKEDSOUND/")) {
        return zip_cooked_ext(u) ? std::optional<std::string>("tree/game/BLES00000DATA/USRDIR/FIOS-UNREALENGINE3/" + u)
                                 : std::nullopt;
    }
    if (in("SQEX03GAME/")) {
        return zip_cooked_ext(u) ? std::optional<std::string>("tree/PS3_GAME/USRDIR/" + u) : std::nullopt;
    }
    if (in("COOKEDPS3/") || in("COOKEDSOUND/")) {
        return zip_cooked_ext(u)
                   ? std::optional<std::string>("tree/game/BLES00000DATA/USRDIR/FIOS-UNREALENGINE3/SQEX03GAME/" + u)
                   : std::nullopt;
    }
    if (in("MOVIES/")) {
        return u.ends_with(".BIK") ? std::optional<std::string>("tree/PS3_GAME/USRDIR/SQEX03GAME/" + u) : std::nullopt;
    }
    if (u.find('/') == std::string::npos) {
        if (u.ends_with(".BIK")) return "tree/PS3_GAME/USRDIR/SQEX03GAME/MOVIES/" + u;
        if (u == kTocName) return "tree/PS3_GAME/USRDIR/SQEX03GAME/PS3TOC.TXT";
        if (u == "PARAM.SFO" || u == "ICON0.PNG" || u == "PIC1.PNG" || u.ends_with(".TXT") || u.ends_with(".MD") ||
            u.ends_with(".NFO"))
            return "";
    }
    return std::nullopt;
}

/* If the archive has no mapped entries at root, check whether every non-dir
 * entry sits inside one common top-level wrapper folder. */
std::string zip_strip_prefix(const std::vector<ZipEntry>& es)
{
    for (const ZipEntry& e : es) {
        if (e.dir) continue;
        const std::optional<std::string> to = zip_layout(e.name);
        if (to && !to->empty()) return "";
    }
    std::string common;
    for (const ZipEntry& e : es) {
        if (e.dir) continue;
        std::string u = upper_slash(e.name);
        while (u.starts_with("./")) u.erase(0, 2);
        const size_t sl = u.find('/');
        if (sl == std::string::npos) return "";
        const std::string p = u.substr(0, sl + 1);
        if (common.empty())
            common = p;
        else if (common != p)
            return "";
    }
    if (common.empty()) return "";
    for (const ZipEntry& e : es) {
        if (e.dir) continue;
        const std::optional<std::string> to = zip_layout(e.name, common);
        if (to && !to->empty()) return common;
    }
    return "";
}

bool zip_has_mod_assets(const std::vector<ZipEntry>& es)
{
    const std::string strip = zip_strip_prefix(es);
    for (const ZipEntry& e : es) {
        if (e.dir) continue;
        const std::optional<std::string> to = zip_layout(e.name, strip);
        if (to && !to->empty()) return true;
    }
    return false;
}

/* If `layout` is a tree/ path under SQEX03GAME/, return "SQEX03GAME/...". */
std::string sqex_subpath(const std::string& layout)
{
    static const char kData[] = "tree/game/BLES00000DATA/USRDIR/FIOS-UNREALENGINE3/";
    static const char kDisc[] = "tree/PS3_GAME/USRDIR/";
    if (layout.starts_with(kData)) {
        const std::string sub = layout.substr(sizeof kData - 1);
        if (sub.starts_with("SQEX03GAME/")) return sub;
    } else if (layout.starts_with(kDisc)) {
        const std::string sub = layout.substr(sizeof kDisc - 1);
        if (sub.starts_with("SQEX03GAME/")) return sub;
    }
    return "";
}

/* Route a .zip or non-PATCH .pkg SQEX03GAME/... file to "patch/..." when that
 * exact relative path already exists in game/disc/game/BLES00000/USRDIR/PATCH/. */
std::string route_to_patch(const fs::path& base, const std::string& layout)
{
    if (base.empty() || !layout.starts_with("tree/")) return layout;
    const std::string sqex = sqex_subpath(layout);
    if (sqex.empty()) return layout;
    std::error_code ec;
    if (fs::exists(update_dir(base) / "USRDIR/PATCH" / fs::u8path(sqex), ec)) return "patch/" + sqex;
    return layout;
}

/* ---- UE3 package inspection (1.00 script check, CP1251 detection) ----------- */

const uint32_t kUe3Tag = 0x9E2A83C1u;

bool ue3_chunk_stream(const uint8_t* d, size_t len, size_t off, std::vector<uint8_t>* dst, size_t limit)
{
    if (off > len || len - off < 16 || dod3_be32(d + off) != kUe3Tag) return false;
    const uint32_t bs = dod3_be32(d + off + 4), usz = dod3_be32(d + off + 12);
    if (bs < 0x1000 || bs > 0x1000000u || usz == 0 || usz > (256u << 20)) return false;
    const size_t nb = ((size_t)usz + bs - 1) / bs;
    if (nb > (len - off - 16) / 8) return false;
    size_t p = off + 16 + 8 * nb;
    for (size_t i = 0; i < nb; i++) {
        const uint32_t c = dod3_be32(d + off + 16 + 8 * i), u = dod3_be32(d + off + 20 + 8 * i);
        if (!c || c > len - p || u != std::min<size_t>(bs, usz - i * bs)) return false;
        const size_t at = dst->size();
        if (at >= limit) return true;
        const size_t take = std::min<size_t>(u, limit - at);
        dst->resize(at + take);
        uLongf out = (uLongf)take;
        const int result = uncompress(dst->data() + at, &out, d + p, c);
        /* A header-only probe can stop inside a compressed block. */
        if (out != take || (result != Z_OK && !(take < u && result == Z_BUF_ERROR))) return false;
        p += c;
        if (dst->size() >= limit) return true;
    }
    return true;
}

bool ue3_decompress(const std::vector<uint8_t>& raw, std::vector<uint8_t>* out, size_t max_out)
{
    out->clear();
    if (raw.size() < 16 || dod3_be32(raw.data()) != kUe3Tag) return false;
    const uint32_t w1 = dod3_be32(raw.data() + 4);
    if (w1 >= 0x1000) return ue3_chunk_stream(raw.data(), raw.size(), 0, out, max_out);
    if ((w1 & 0xFFFFu) != 860) return false;
    size_t p = 12;
    if (p + 4 > raw.size()) return false;
    const int32_t fc = (int32_t)dod3_be32(raw.data() + p);
    const uint64_t flen = 4 + (fc >= 0 ? (int64_t)fc : -2LL * fc);
    if (flen > raw.size() - p) return false;
    p += flen + 32 + 32;
    if (p + 4 > raw.size()) return false;
    const uint32_t gen_n = dod3_be32(raw.data() + p);
    p += 4;
    if (gen_n > 64 || 12 * (size_t)gen_n + 16 > raw.size() - p) return false;
    p += 12 * (size_t)gen_n + 12;
    const uint32_t cn = dod3_be32(raw.data() + p);
    p += 4;
    if (cn == 0) {
        const size_t take = std::min(raw.size(), max_out);
        out->assign(raw.begin(), raw.begin() + take);
        return true;
    }
    if (cn > 4096 || 16 * (size_t)cn > raw.size() - p) return false;
    struct Chunk {
        uint32_t uoff, coff;
    };
    std::vector<Chunk> chunks(cn);
    uint32_t first_u = UINT32_MAX;
    for (uint32_t i = 0; i < cn; i++) {
        chunks[i].uoff = dod3_be32(raw.data() + p + 16 * i);
        chunks[i].coff = dod3_be32(raw.data() + p + 16 * i + 8);
        first_u = std::min(first_u, chunks[i].uoff);
    }
    if (first_u > raw.size()) return false;
    std::sort(chunks.begin(), chunks.end(), [](const Chunk& a, const Chunk& b) { return a.uoff < b.uoff; });
    const size_t hdr_take = std::min<size_t>(first_u, max_out);
    out->assign(raw.begin(), raw.begin() + hdr_take);
    for (const Chunk& ch : chunks) {
        if (out->size() >= max_out) break;
        if (!ue3_chunk_stream(raw.data(), raw.size(), ch.coff, out, max_out)) return false;
    }
    return true;
}

/* True if `p` is a 1.00 SQEX03GAME.XXX script package (fewer names/exports
 * than 1.01's 30461 names / 53183 exports). */
bool is_100_script_package(const fs::path& p)
{
    std::vector<uint8_t> raw, u;
    if (!read_file(p, 128u << 20, &raw) || !ue3_decompress(raw, &u, 4096)) return false;
    if (u.size() < 44 || dod3_be32(u.data()) != kUe3Tag) return false;
    const int32_t fc = (int32_t)dod3_be32(u.data() + 12);
    const uint64_t flen = 4 + (fc >= 0 ? (int64_t)fc : -2LL * fc);
    if (flen > u.size()) return false;
    const size_t pos = 12 + (size_t)flen + 4;
    if (pos + 24 > u.size()) return false;
    const uint32_t names = dod3_be32(u.data() + pos), exports = dod3_be32(u.data() + pos + 8);
    return names < 30461 || exports < 53183;
}

bool is_cp1251_msg_file(const std::string& upper_name)
{
    if (!upper_name.ends_with(".XXX")) return false;
    return upper_name.starts_with("ALLMESSAGE_SF") || upper_name.starts_with("MISSIONMESSAGE_SF") ||
           upper_name == "STARTUP.XXX" || upper_name == "TITLE.XXX" || upper_name.starts_with("HUD_") ||
           upper_name.starts_with("RESULT_DLC");
}

/* A byte above 0xBF alone cannot distinguish Cyrillic from accented
 * Latin text. Require several different letters outside the Turkish
 * alphabet in a word, and only count words in terminated UE3 strings. */
bool cp1251_word(const uint8_t* d, size_t count, size_t width)
{
    uint64_t seen = 0;
    size_t run = 0;
    bool word = false;
    for (size_t k = 0; k < count; k++) {
        const uint16_t c = width == 2 ? dod3_be16(d + 2 * k) : d[k];
        if (c >= 0xC0 && c <= 0xFF) {
            /* The six accented Windows-1254 Turkish letters, in both cases. */
            switch (c) {
            case 0xC7: case 0xD0: case 0xDD: case 0xD6: case 0xDE: case 0xDC:
            case 0xE7: case 0xF0: case 0xFD: case 0xF6: case 0xFE: case 0xFC:
            case 0xFF: break;   /* also common as padding */
            default: seen |= uint64_t(1) << (c - 0xC0);
            }
            if (++run >= 4 && std::popcount(seen) >= 3) word = true;
        } else {
            if (!((c >= 0x20 && c < 0x7F) || (c >= 1 && c <= 5) || c == 9 || c == 10 || c == 13 ||
                  c == 0x97 || c == 0xA8 || c == 0xB8 || c == 0xB9 || c == 0x2013 || c == 0x2014 || c == 0x2026))
                return false;
            run = 0;
            seen = 0;
        }
    }
    return word;
}

bool ue3_has_cp1251(const std::vector<uint8_t>& raw)
{
    std::vector<uint8_t> u;
    const auto& buf = ue3_decompress(raw, &u, 64u << 20) ? u : raw;
    size_t hits = 0;
    for (size_t i = 0; i + 4 <= buf.size(); i++) {
        const int32_t len = (int32_t)dod3_be32(buf.data() + i);
        if (len < -2048 || len > 4096 || (len > -5 && len < 5)) continue;
        const size_t width = len < 0 ? 2 : 1;
        const size_t count = (size_t)(len < 0 ? -len : len);
        if (i + 4 + width * count > buf.size()) continue;
        const uint8_t* d = buf.data() + i + 4;
        const uint8_t* end = d + width * (count - 1);
        if (*end || (width == 2 && end[1])) continue;
        if (width == 1 && end[-1] == 0xff && end[-2] == 0xff) continue;
        if (cp1251_word(d, count - 1, width) && ++hits == 3) return true;
    }
    return false;
}

bool has_token(const std::string& u, const char* tok)
{
    const size_t tl = strlen(tok);
    for (size_t p = u.find(tok); p != std::string::npos; p = u.find(tok, p + 1)) {
        const bool left = p == 0 || !isalnum((unsigned char)u[p - 1]);
        const bool right = p + tl == u.size() || !isalnum((unsigned char)u[p + tl]);
        if (left && right) return true;
    }
    return false;
}

bool is_tr_marker(const std::string& raw)
{
    const std::string u = upper(raw);
    return has_token(u, "TR") || has_token(u, "TURKISH") || has_token(u, "TURKCE") || has_token(u, "T\xC3\x9CRK\xC3\x87" "E") ||
           has_token(u, "T\xC3\xBCRK\xC3\xA7" "E");
}

bool is_pt_marker(const std::string& raw)
{
    const std::string u = upper(raw);
    return has_token(u, "PT-BR") || has_token(u, "PT_BR") || has_token(u, "PTBR") ||
           has_token(u, "PORTUGUESE") || has_token(u, "PORTUGUES") || has_token(u, "PORTUGUÊS") ||
           has_token(u, "PORTUGUêS") || has_token(u, "YOKOVERSO");
}

/* Marengen's packages share Cyrillic text with the Russian translations.
 * Prefer their content IDs even when a download has been renamed. */
const char* ukrainian_pkg(const std::string& cid, const std::string& file)
{
    if (cid.starts_with("UP0082-BLUS31197_00-UKRPROTO")) return "UK-GAME";
    if (cid.starts_with(kUkrDlcPrefix)) return "UK-DLC";
    const std::string name = upper(file);
    if (name.starts_with("DRAKENGARD3_UKR_")) {
        if (name.ends_with("_BASE.PKG")) return "UK-GAME";
        if (name.ends_with("_DLC.PKG")) return "UK-DLC";
    }
    return nullptr;
}

bool is_ru_marker(const std::string& raw)
{
    for (size_t i = 0; i + 1 < raw.size(); i++) {
        const unsigned char c0 = (unsigned char)raw[i], c1 = (unsigned char)raw[i + 1];
        if ((c0 == 0xD0 || c0 == 0xD1) && c1 >= 0x80 && c1 <= 0xBF) return true;
    }
    const std::string u = upper(raw);
    return has_token(u, "RU") || has_token(u, "RUS") || has_token(u, "RUSSIAN") || has_token(u, "ALLIANCE") ||
           has_token(u, "MIRACLE");
}

struct TranslationScan {
    bool has_main_msg = false;
    bool has_menu = false;
    bool has_dlc = false;
    bool has_non_dlc = false;
    bool has_text = false;
    bool turkish_catalogue = false;
    bool portuguese_catalogue = false;
};

/* Classify one mapped entry in a mod archive/package for translation mods. */
void translation_scan_entry(TranslationScan* scan, const std::string& raw_path, const std::string& to, bool* is_msg_file,
                            bool* is_dlc_xxx)
{
    std::string u = upper_slash(raw_path);
    while (u.starts_with("./")) u.erase(0, 2);
    const size_t sl = u.rfind('/');
    const std::string leaf = sl == std::string::npos ? u : u.substr(sl + 1);
    const bool is_toc = leaf == kTocName;
    const bool in_dlc = u.find("USRDIR/DLC/") != std::string::npos || u.starts_with("DLC/") ||
                        u.find("/DLC/") != std::string::npos || u.find("ADDSCENARIO") != std::string::npos ||
                        to.starts_with("tree/game/NPUB31251/USRDIR/DLC/");
    const bool is_dlc = in_dlc || leaf.starts_with("RESULT_DLC") ||
                        (leaf.starts_with("HUD_") && leaf.find("DLC") != std::string::npos);
    const bool is_main_msg = !in_dlc && (leaf.starts_with("ALLMESSAGE_SF") || leaf.starts_with("MISSIONMESSAGE_SF"));
    const bool is_fios = u.find("USRDIR/FIOS-UNREALENGINE3/") != std::string::npos ||
                         u.starts_with("FIOS-UNREALENGINE3/") || u.find("/FIOS-UNREALENGINE3/") != std::string::npos;
    const bool is_menu = !is_dlc && (is_fios || leaf == "TITLE.XXX" || leaf == "STARTUP.XXX" || leaf.starts_with("HUD_"));
    const bool is_cooked_text =
        !is_dlc && (leaf == "COALESCED_INT.BIN" || leaf == "SQEX03GAME.XXX" || to.find("/COOKEDPS3/") != std::string::npos);
    if (to == "patch/DOD3RECOMP/TR.PO") scan->turkish_catalogue = true;
    const bool pt_catalogue = to == "patch/DOD3RECOMP/PT-BR.PO" || to == "patch/DOD3RECOMP/PT.PO";
    if (pt_catalogue) scan->portuguese_catalogue = true;
    if (is_main_msg) scan->has_main_msg = true;
    if (is_menu) scan->has_menu = true;
    if (is_dlc) scan->has_dlc = true;
    if (!is_toc && !is_dlc && !pt_catalogue) scan->has_non_dlc = true;
    if (is_main_msg || is_menu || is_dlc || is_cooked_text) scan->has_text = true;
    *is_msg_file = is_cp1251_msg_file(leaf);
    *is_dlc_xxx = !*is_msg_file && in_dlc && leaf.ends_with(".XXX");
}

/* Prefer explicit language metadata to the encoding heuristic. Both scan
 * and Add Files use this path for either archive format. */
template <typename Entry, typename Read>
const char* translation_id(const TranslationScan& scan, std::initializer_list<std::string> names,
                           const std::vector<Entry>& messages, const std::vector<Entry>& dlc, Read read, ModInfo& about)
{
    const bool menu = scan.has_menu && !scan.has_main_msg;
    if (scan.has_text && (scan.turkish_catalogue || std::any_of(names.begin(), names.end(), is_tr_marker)))
        return scan.has_dlc && !scan.has_non_dlc ? "TR-DLC" : "TR-GAME";

    if (scan.has_text && (scan.portuguese_catalogue || std::any_of(names.begin(), names.end(), is_pt_marker)))
        return scan.has_dlc && !scan.has_non_dlc ? "PT-DLC" : "PT-GAME";

    auto russian = [&](const Entry& entry) {
        std::vector<uint8_t> raw;
        std::string why;
        return read(entry, &raw, &why) && ue3_has_cp1251(raw);
    };
    about.cp1251 = (scan.has_text && std::any_of(names.begin(), names.end(), is_ru_marker)) ||
                   std::any_of(messages.begin(), messages.end(), russian) || std::any_of(dlc.begin(), dlc.end(), russian);
    if (!about.cp1251) return nullptr;
    if (scan.has_dlc && !scan.has_non_dlc) return "RU-DLC";
    return menu ? "RU-DATA" : "RU-GAME";
}

/* A movie archive's entries: every file a .BIK, in MOVIES/ or at the top. */
bool movie_entries(const std::vector<ZipEntry>& es)
{
    size_t n = 0;
    for (const ZipEntry& e : es) {
        if (e.dir) continue;
        const std::string u = upper(e.name);
        const size_t sl = u.find('/');
        if (!u.ends_with(".BIK")) return false;
        if (sl != std::string::npos && !u.starts_with("MOVIES/")) return false;
        if (u.find('/', sl == std::string::npos ? 0 : sl + 1) != std::string::npos) return false;
        n++;
    }
    return n > 0;
}

/* The DLC Undub's folder: the one holding GAME (or GAME itself), its
 * GAME/NPUB31251/USRDIR/DLC holding ADDSCENARIO folders. "" if not. */
fs::path undub_dlc_dir(const fs::path& p)
{
    for (const char* g : { "GAME/NPUB31251/USRDIR/DLC", "NPUB31251/USRDIR/DLC" }) {
        SourceEntry d, c;
        if (!source_find(p, g, &d) || !d.dir) continue;
        for (int i = 0; i < kChapters; i++)
            if (source_find(d.id, chapter_dir(i), &c) && c.dir) return d.id;
    }
    return {};
}

/* A text source's lines (read_lines, for a file of a source folder). */
std::vector<std::string> source_lines(const fs::path& id)
{
    std::vector<std::string> lines;
    std::vector<uint8_t> d;
    if (!source_read_all(id, 64u << 20, &d)) return lines;
    std::string l;
    for (uint8_t c : d) {
        if (c == '\n') {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(l);
            l.clear();
        } else
            l += (char)c;
    }
    if (!l.empty()) lines.push_back(l);
    return lines;
}

/* The release the DLC Undub's readme names in its first line ("Drakengard 3
 * DLC Undub Prototype ver.... by ..."), else "". */
std::string undub_release(const fs::path& folder)
{
    SourceEntry readme;
    const std::vector<std::string> lines =
        source_find(folder, "Readme.txt", &readme) ? source_lines(readme.id) : std::vector<std::string>();
    std::string l = lines.empty() ? "" : lines[0];
    while (!l.empty() && l.back() == ' ') l.pop_back();
    return l.find("Undub") != std::string::npos && l.size() < 160 ? l : std::string();
}

/* game/mods/installed.txt: one line a mod, "<id>\t<where>\t<name>"; where is
 * "patch" (the update's folder), "tree" (game/mods), "jpv" (the voice pack's
 * folder), or a comma-separated mix. */
struct ModRow {
    std::string id, where, name;
    bool in_patch() const { return where.find("patch") != std::string::npos; }
};

std::vector<ModRow> mods_read(const fs::path& base)
{
    std::vector<ModRow> rows;
    for (const std::string& l : read_lines(mods_dir(base) / "installed.txt")) {
        const size_t a = l.find('\t'), b = a == std::string::npos ? a : l.find('\t', a + 1);
        if (b != std::string::npos) rows.push_back({ l.substr(0, a), l.substr(a + 1, b - a - 1), l.substr(b + 1) });
    }
    return rows;
}

bool mods_write(const fs::path& base, const std::vector<ModRow>& rows)
{
    std::error_code ec;
    fs::create_directories(mods_dir(base), ec);
    std::string s;
    for (const ModRow& r : rows) s += r.id + "\t" + r.where + "\t" + r.name + "\n";
    return write_index(mods_dir(base) / "installed.txt", s);
}

bool mods_write(const fs::path& base, const std::vector<ModRow>& rows, std::string* err)
{
    if (mods_write(base, rows)) return true;
    *err = dod3::tr("could not write the list of installed mods (game/mods/installed.txt)");
    return false;
}

/* A mod's line taken out of the list. */
bool mods_forget(const fs::path& base, const std::string& id, std::string* err)
{
    auto rows = mods_read(base);
    std::erase_if(rows, [&](const ModRow& r) { return r.id == id; });
    return mods_write(base, rows, err);
}

/* A mod's line written, in place of any it had. */
bool mods_record(const fs::path& base, const ModRow& row, std::string* err)
{
    auto rows = mods_read(base);
    std::erase_if(rows, [&](const ModRow& r) { return r.id == row.id; });
    rows.push_back(row);
    return mods_write(base, rows, err);
}

/* Where the PSN game package's files go: under PS3_GAME, as on the disc. Its
 * EBOOT.BIN and its one .EDAT (COALESCED_INT.BIN, under licence) are left
 * out; the update brings the executable and the plain file. */
std::string psn_layout(const std::string& name)
{
    if (name == "USRDIR/EBOOT.BIN" || name.ends_with(".EDAT")) return "";
    return "PS3_GAME/" + name;
}

/* The PSN package's file list (PS3TOC.TXT) names COALESCED_INT.BIN as its
 * .EDAT, where the disc's names the plain file; with that line as on the
 * disc, the list is the disc's own (checked by its hash). True if it is. */
bool psn_toc_as_disc(std::string* s)
{
    const std::string from = "\\CookedPS3\\COALESCED_INT.BIN.EDAT ", to = "\\CookedPS3\\Coalesced_INT.bin ";
    if (const size_t at = s->find(from); at != std::string::npos) s->replace(at, from.size(), to);
    return sha256_hex(s->data(), s->size()) == kDiscTocSha256;
}

/* The installed PSN package's list made the disc's (psn_toc_as_disc). */
bool psn_fix_toc(const fs::path& disc, std::string* err)
{
    const fs::path toc = disc / "PS3_GAME/USRDIR/SQEX03GAME/PS3TOC.TXT";
    std::vector<uint8_t> d;
    const bool read = read_file(toc, 16u << 20, &d);
    std::string s(d.begin(), d.end());
    if (!read || !psn_toc_as_disc(&s)) {
        *err = dod3::tr("the PSN package's file list (PS3TOC.TXT) is not the one expected");
        return false;
    }
    if (write_file(toc, s)) return true;
    *err = dod3::trf("could not write {1}", utf8(toc));
    return false;
}

/* Is the PSN game package whole, before anything is installed from it: its
 * file list is the one expected (psn_toc_as_disc, on the list in the
 * package), and every file the list names is in the package's table with its
 * size (toc_gaps; the licensed .EDAT aside, which the update replaces). The
 * table and the list are all that is read. DOD3_DISC_CHECK=0 leaves the files
 * out of it, as it does a disc's. */
bool psn_whole(const Pkg& pkg, std::string* err)
{
    std::map<std::string, const PkgEntry*> by_name;   /* upper case */
    for (const PkgEntry& e : pkg.entries)
        if (!e.dir) by_name[upper(e.name)] = &e;
    const auto toc_entry = by_name.find("USRDIR/SQEX03GAME/PS3TOC.TXT");
    std::vector<uint8_t> toc;
    std::string why;
    std::string s;
    if (toc_entry != by_name.end() && pkg_read_file(pkg, toc_entry->second->name, &toc, &why))
        s.assign(toc.begin(), toc.end());
    if (s.empty() || !psn_toc_as_disc(&s)) {
        *err = dod3::tr("the PSN package's file list (PS3TOC.TXT) is not the one expected");
        return false;
    }
    if (const char* e = getenv("DOD3_DISC_CHECK"); e && e[0] == '0' && !e[1]) return true;
    const TocGaps g = toc_gaps(toc, [&](const std::string& key, uint64_t* size) {
        if (key.ends_with(".EDAT")) return 2;
        const auto it = by_name.find("USRDIR/" + key);
        if (it == by_name.end()) return 0;
        *size = it->second->size;
        return 1;
    });
    if (!g.missing && !g.wrong) return true;
    *err = g.missing ? dod3::trnf(g.missing, "the PSN package is incomplete: {1} file is missing ({2})",
                                  "the PSN package is incomplete: {1} files are missing (the first: {2})", g.missing,
                                  "USRDIR/" + g.first_missing)
                     : dod3::trnf(g.wrong, "the PSN package is damaged: {1} file has the wrong size ({2})",
                                  "the PSN package is damaged: {1} files have the wrong size (the first: {2})",
                                  g.wrong, "USRDIR/" + g.first_wrong);
    fprintf(stderr, "[setup] %s: %zu of the %zu files its list names are missing, %zu have the wrong size\n",
            utf8(pkg.path).c_str(), g.missing, g.checked, g.wrong);
    return false;
}

/* The DLC Undub: the six chapters' voice, lip-sync and message packages and
 * their movies with Japanese voices (the readme's GAME/NPUB31251), put
 * beside the voice pack's own in DLC_JPV/UNDUB and added to its file lists
 * (dlc_write_jpv_lists), so the voice option switches them with the rest:
 * Japanese, they are read in place of the chapter's own; English, the
 * chapter's own are. The title finds a voice-pack file by its name alone, so
 * a name the undub has in more than one chapter, or one the main game has
 * too, goes in a folder of its chapter's (UNDUB/ADDSCENARIO0000n) and is
 * served by chapter (src/kernel/mods.cpp); the others in UNDUB/COOKEDPS3, the
 * movies in UNDUB/MOVIES. The readme's GAME/BLUS31197DATA and ISO hold the
 * 1.01 update's ten message packages unchanged (for a PS3 running 1.00):
 * they are not needed. */
bool install_undub(const fs::path& base, const Source& s, const fs::path& stage,
                   const std::function<bool(uint64_t)>& progress, std::string* err)
{
    std::error_code ec;
    const fs::path jpv = jpv_dir(base);
    if (!fs::is_directory(jpv / "SQEX03GAME", ec)) {
        *err = dod3::tr("the DLC chapters' Japanese voices need the Japanese Voice Pack: add its package too");
        return false;
    }
    const fs::path src = undub_dlc_dir(s.path);
    struct Item {
        fs::path from;   /* its source */
        fs::path name;   /* its file name */
        int chapter;
        bool movie;
    };
    std::vector<Item> items;
    std::map<std::string, int> chapters_of;   /* a package name: in how many chapters */
    for (int i = 0; i < kChapters; i++) {
        SourceEntry chapter;
        std::vector<SourceEntry> files;
        std::string why;
        if (!source_find(src, chapter_dir(i), &chapter) || !source_walk(chapter.id, &files, &why)) continue;
        for (const SourceEntry& f : files) {   /* f.name: its path under the chapter's folder */
            const size_t sl = f.name.rfind('/');
            const std::string leaf = sl == std::string::npos ? f.name : f.name.substr(sl + 1);
            const size_t psl = sl == std::string::npos || sl == 0 ? std::string::npos : f.name.rfind('/', sl - 1);
            const std::string parent =
                sl == std::string::npos ? std::string() : f.name.substr(psl == std::string::npos ? 0 : psl + 1,
                                                                         sl - (psl == std::string::npos ? 0 : psl + 1));
            const bool movie = upper(parent) == "MOVIES";
            items.push_back({ f.id, fs::u8path(leaf), i, movie });
            if (!movie) chapters_of[upper(leaf)]++;
        }
    }
    if (items.empty()) {
        *err = dod3::trf("no DLC chapter files in {1}", source_name(s.path));
        return false;
    }
    /* a name in more than one chapter, or one the main game or the voice pack has too */
    const fs::path cooked = base / "game/disc/PS3_GAME/USRDIR/SQEX03GAME/COOKEDPS3";
    auto shared = [&](const fs::path& name) {
        const auto it = chapters_of.find(upper(utf8(name)));
        return (it != chapters_of.end() && it->second > 1) || fs::exists(cooked / name, ec) ||
               fs::exists(jpv / "SQEX03GAME/COOKEDPS3" / name, ec);
    };
    const fs::path part = stage / "UNDUB";
    fs::remove_all(part, ec);
    std::set<std::string> by_chapter;
    uint64_t done = 0;
    for (const Item& it : items) {
        const fs::path n = it.name;
        fs::path to;
        if (it.movie)
            to = part / "MOVIES" / n;
        else if (shared(it.name)) {
            to = part / chapter_dir(it.chapter) / n;
            by_chapter.insert(upper(utf8(n)));
        } else
            to = part / "COOKEDPS3" / n;
        fs::create_directories(to.parent_path(), ec);
        std::string why;
        if (!source_copy(it.from, to, &why)) {
            *err = dod3::trf("could not copy {1}: {2}", utf8(it.name), why);
            return false;
        }
        done += fs::file_size(to, ec);
        if (!progress(done)) {
            *err = dod3::tr("cancelled");
            return false;
        }
    }
    /* UNDUB.TXT: the release, then the names served by chapter */
    const std::string release = undub_release(s.path);
    std::string txt = (release.empty() ? s.name : release) + "\r\n";
    for (const std::string& n : by_chapter) txt += "C " + n + "\r\n";
    if (!write_file(part / "UNDUB.TXT", txt)) {   /* the install is told by it (installed, the voice lists) */
        *err = dod3::trf("could not write {1}", utf8(part / "UNDUB.TXT"));
        return false;
    }
    fs::remove_all(jpv / "UNDUB", ec);   /* a real folder (no links): the undub installed before */
    move_patiently(part, jpv / "UNDUB", ec);
    if (ec) {
        *err = dod3::trf("could not move the DLC chapters' Japanese voices into place: {1}", dod3::error_text(ec));
        return false;
    }
    if (!dlc_write_jpv_lists(base / "game/disc", true)) {
        *err = dod3::tr("the DLC chapters' Japanese voices installed, but the voice pack's file lists could not be "
                        "written");
        return false;
    }
    return mods_record(base, { s.id, "jpv", s.name }, err);
}

/* A mod's list of its files (game/modfiles/<id>.txt): "patch/<path>" in the
 * update's PATCH folder, "tree/<path>" in game/mods, with "\t1" after it when
 * the update's own file there was kept aside (game/modfiles/<id>/orig/<path>)
 * and "\tT" when it is the mod's file list for the title (PS3TOC.TXT), which
 * stays in game/modfiles/<id>/toc/<kind>/<path>: the one in place is made
 * from every mod's (compose_tocs).
 * Switched off (set_mod_enabled), the mod's files are in
 * game/modfiles/<id>/off/<kind>/<path> and <id>.off says so. */
struct ModFile {
    std::string kind;   /* "patch" or "tree" */
    fs::path rel;
    bool kept = false;
    bool toc = false;
    std::string path() const
    {
        const auto g = rel.generic_u8string();
        return kind + "/" + std::string(g.begin(), g.end());
    }
    std::string line() const { return path() + (toc ? "\tT\n" : kept ? "\t1\n" : "\n"); }
    std::string key() const { return upper(path()); }   /* the same for every spelling of the path */
};

fs::path list_file(const fs::path& base, const std::string& id) { return modfiles_dir(base) / fs::u8path(id + ".txt"); }
fs::path off_mark(const fs::path& base, const std::string& id) { return modfiles_dir(base) / fs::u8path(id + ".off"); }
fs::path info_file(const fs::path& base, const std::string& id) { return modfiles_dir(base) / fs::u8path(id + ".info"); }
bool has_list(const fs::path& base, const std::string& id)
{
    std::error_code ec;
    return fs::exists(list_file(base, id), ec);
}

/* a list's lines as files; lines that are none are left out */
std::vector<ModFile> list_parse(const std::vector<std::string>& lines)
{
    std::vector<ModFile> out;
    for (std::string l : lines) {
        ModFile m;
        m.kept = l.ends_with("\t1");
        m.toc = l.ends_with("\tT");
        if (m.kept || m.toc) l.resize(l.size() - 2);
        const size_t sl = l.find('/');
        if (sl == std::string::npos || l.find("..") != std::string::npos) continue;
        m.kind = l.substr(0, sl);
        m.rel = fs::u8path(l.substr(sl + 1));
        if ((m.kind != "patch" && m.kind != "tree") || m.rel.empty() || m.rel.is_absolute()) continue;
        out.push_back(m);
    }
    return out;
}

bool mod_files(const fs::path& base, const std::string& id, std::vector<ModFile>* out)
{
    if (!has_list(base, id)) return false;
    *out = list_parse(read_lines(list_file(base, id)));
    return true;
}

bool list_write(const fs::path& base, const std::string& id, const std::vector<ModFile>& files)
{
    std::error_code ec;
    std::string list;
    for (const ModFile& m : files) list += m.line();
    fs::create_directories(modfiles_dir(base), ec);
    return write_index(list_file(base, id), list);
}

fs::path mod_root(const fs::path& base, const std::string& kind)
{
    return kind == "patch" ? update_dir(base) / "USRDIR/PATCH" : mods_dir(base);
}

/* each folder above a mod's files, for remove_empty_dirs */
void add_dirs(std::set<fs::path>& dirs, const fs::path& root, const fs::path& rel)
{
    for (fs::path d = rel.parent_path(); !d.empty(); d = d.parent_path()) dirs.insert(root / d);
}

/* the folders a mod's files were in, removed where it leaves them empty (the deepest first) */
void remove_empty_dirs(const std::set<fs::path>& dirs)
{
    std::error_code ec;
    for (auto it = dirs.rbegin(); it != dirs.rend(); ++it)
        if (fs::is_directory(*it, ec) && fs::is_empty(*it, ec)) fs::remove(*it, ec);
}

/* one file moved, the folder it goes to made first */
bool move_file(const fs::path& from, const fs::path& to, std::string* err)
{
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    ec.clear();
    move_patiently(from, to, ec);
    if (!ec) return true;
    *err = dod3::trf("could not move {1} to {2}: {3}", utf8(from), utf8(to), dod3::error_text(ec));
    return false;
}

/* ---- what the player is told of a mod package (game/modfiles/<id>.info) ---- */

/* text for one line of a file or a card: no control characters, at most `max` bytes */
std::string one_line(const std::string& s, size_t max)
{
    std::string t;
    for (unsigned char c : s) {
        const bool space = c < 0x20 || c == 0x7F || c == ' ';
        if (space && (t.empty() || t.back() == ' ')) continue;
        t += space ? ' ' : (char)c;
    }
    while (!t.empty() && t.back() == ' ') t.pop_back();
    if (t.size() > max) {
        size_t n = max;
        while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80) n--;   /* not inside a UTF-8 character */
        t.resize(n);
    }
    return t;
}

bool info_write(const fs::path& base, const std::string& id, const ModInfo& m)
{
    std::error_code ec;
    std::string s = "cid=" + one_line(m.content_id, 64) + "\nfile=" + one_line(m.file, 200) + "\n";
    if (m.eboot) s += "eboot=1\n";
    if (m.skipped) s += "skipped=" + std::to_string(m.skipped) + "\n";
    if (m.script) s += "script=1\n";
    if (m.cp1251) s += "cp1251=1\n";
    fs::create_directories(modfiles_dir(base), ec);
    return write_file(info_file(base, id), s);
}

/* ---- two mods with the same file ----------------------------------------------
 * A file in place is one mod's: the update's own beneath it is kept aside by
 * that mod and put back when it goes. Two mods that replace the same file are
 * therefore never on together (mod_conflict); the title's file lists apart,
 * which more than one mod may bring and which are put together instead
 * (below). */

/* Which mod that is on has each file, by ModFile::key; `skip` left out. */
std::map<std::string, std::string> files_on(const fs::path& base, const std::string& skip)
{
    std::map<std::string, std::string> owner;
    for (const ModRow& r : mods_read(base)) {
        std::vector<ModFile> files;
        std::error_code ec;
        if (r.id == skip || fs::exists(off_mark(base, r.id), ec) || !mod_files(base, r.id, &files)) continue;
        for (const ModFile& m : files)
            if (!m.toc && !is_toc(m.rel)) owner.emplace(m.key(), r.id);
    }
    return owner;
}

std::string row_name(const fs::path& base, const std::string& id)
{
    for (const ModRow& r : mods_read(base))
        if (r.id == id) return r.name;
    return id;
}

/* mod_conflict's sentence for the mod `id`, called `name`, with these files. */
std::string conflict(const fs::path& base, const std::string& id, const std::string& name,
                     const std::vector<ModFile>& files)
{
    const std::map<std::string, std::string> owner = files_on(base, id);
    std::string other, example;
    size_t n = 0;
    for (const ModFile& m : files) {
        if (m.toc || is_toc(m.rel)) continue;
        const auto it = owner.find(m.key());
        if (it == owner.end() || (!other.empty() && it->second != other)) continue;
        other = it->second;
        if (!n++) example = utf8(m.rel.filename());
    }
    if (!n) return "";
    const std::string on = row_name(base, other);
    if (n == 1)
        return dod3::trf("{1} and {2} both replace {3}, and two mods that replace the same file cannot be on "
                         "together: switch {2} off first, on the launcher's Mods page",
                         dod3::tr(name.c_str()), dod3::tr(on.c_str()), example);
    return dod3::trnf(n - 1,
                      "{1} and {2} both replace {3} and {4} other file, and two mods that replace the same file "
                      "cannot be on together: switch {2} off first, on the launcher's Mods page",
                      "{1} and {2} both replace {3} and {4} other files, and two mods that replace the same file "
                      "cannot be on together: switch {2} off first, on the launcher's Mods page",
                      dod3::tr(name.c_str()), dod3::tr(on.c_str()), example, n - 1);
}

/* The update's own file `orig`, which the mod being removed kept aside, where
 * the file in place is the mod `to`'s (an install from before two mods with
 * the same file were kept apart): kept for that mod instead, so that
 * removing it puts the update's own back. */
void hand_over(const fs::path& base, const std::string& to, const ModFile& m, const fs::path& orig)
{
    std::error_code ec;
    std::string err;
    const fs::path theirs = modfiles_dir(base) / fs::u8path(to) / "orig" / m.rel;
    fs::remove(theirs, ec);   /* what that mod kept is the removed mod's file, not the update's */
    if (!move_file(orig, theirs, &err)) return;
    std::vector<ModFile> files;
    if (!mod_files(base, to, &files)) return;
    for (ModFile& f : files)
        if (f.key() == m.key()) f.kept = true;
    list_write(base, to, files);
}

/* ---- the title's file lists -----------------------------------------------------
 * PS3TOC.TXT: a line a file, "<size> <uncompressed size> <path> 0", the path
 * from the folder beside the list's ("..\Sqex03Game\CookedPS3\CORE.xxx" in
 * SQEX03GAME/PS3TOC.TXT). A mod may bring one for the folder its files go
 * into (the Spanish translation: the update's, and the game-data install's),
 * the disc's with its own files' lines changed, and on the console the one
 * installed last replaces the others whole. Here each stays
 * with its mod (game/modfiles/<id>/toc/<kind>/<path>, "\tT" in its list)
 * and the one in place is made from them: the list of the first mod that is
 * on and has one, as it is, then every other such mod's files -- each by the
 * line its own list has for it, or failing that with its size. Made again
 * whenever the mods that are on change (compose_tocs). */

fs::path toc_store(const fs::path& base, const std::string& id) { return modfiles_dir(base) / fs::u8path(id) / "toc"; }
/* compose_tocs' own: made.txt, the lists it has put in place (as a mod's
 * list names them), and orig/patch/, the update's own list one replaced */
fs::path toc_shared(const fs::path& base) { return modfiles_dir(base) / "_toc"; }

struct Toc {
    std::vector<std::string> lines;      /* without their line ends */
    std::map<std::string, size_t> at;    /* a file, by key_of -> its line */
    bool crlf = true;

    /* a line's file, the same for every spelling: "SQEX03GAME/COOKEDPS3/CORE.XXX"; "" if it names none */
    static std::string key_of(const std::string& line)
    {
        const size_t a = line.find(' '), b = a == std::string::npos ? a : line.find(' ', a + 1), c = line.rfind(' ');
        if (b == std::string::npos || c <= b) return "";
        std::string p = upper(line.substr(b + 1, c - b - 1));
        for (char& ch : p)
            if (ch == '\\') ch = '/';
        if (p.starts_with("../")) p.erase(0, 3);
        return p;
    }
    bool read(const fs::path& p)
    {
        std::vector<uint8_t> d;
        if (!read_file(p, 64u << 20, &d)) return false;
        crlf = d.empty() || std::find(d.begin(), d.end(), (uint8_t)'\r') != d.end();
        lines = read_lines(p);
        at.clear();
        for (size_t i = 0; i < lines.size(); i++)
            if (const std::string k = key_of(lines[i]); !k.empty()) at[k] = i;
        return true;
    }
    /* a file's line, in place of the one it has or added; false if nothing changed */
    bool set(const std::string& key, const std::string& line)
    {
        const auto it = at.find(key);
        if (it == at.end()) {
            at[key] = lines.size();
            lines.push_back(line);
            return true;
        }
        if (lines[it->second] == line) return false;
        lines[it->second] = line;
        return true;
    }
    /* a file's size in its line, or a line added for it */
    bool set_size(const std::string& key, uint64_t size)
    {
        const auto it = at.find(key);
        if (it != at.end()) {
            const std::string& l = lines[it->second];
            return set(key, std::to_string(size) + l.substr(l.find(' ')));
        }
        std::string path = key;
        for (char& ch : path)
            if (ch == '/') ch = '\\';
        return set(key, std::to_string(size) + " 0 ..\\" + path + " 0");
    }
    std::string text() const
    {
        std::string s;
        for (const std::string& l : lines) s += l + (crlf ? "\r\n" : "\n");
        return s;
    }
};

std::vector<ModFile> made_read(const fs::path& base) { return list_parse(read_lines(toc_shared(base) / "made.txt")); }

bool made_write(const fs::path& base, const std::vector<ModFile>& made)
{
    std::error_code ec;
    const fs::path dir = toc_shared(base);
    if (made.empty()) {
        fs::remove(dir / "made.txt", ec);
        if (fs::is_directory(dir, ec) && fs::is_empty(dir, ec)) fs::remove(dir, ec);
        return true;
    }
    std::string s;
    for (const ModFile& m : made) s += m.line();
    fs::create_directories(dir, ec);
    return write_file(dir / "made.txt", s);
}

/* An install made before the file lists were put together: a mod's
 * PS3TOC.TXT is among its files -- in place, or set aside with the rest of a
 * mod that is off -- and the update's own kept aside by the mod it was first
 * replaced for. Each mod's goes to its own folder, as install_mod now puts
 * it; the one in place stays until compose_tocs makes it again, and is
 * noted as made here so that it is not taken for the update's. */
void migrate_tocs(const fs::path& base)
{
    std::error_code ec;
    std::string err;
    std::vector<ModFile> made = made_read(base);
    bool made_changed = false;
    for (const ModRow& r : mods_read(base)) {
        std::vector<ModFile> files;
        if (!mod_files(base, r.id, &files)) continue;
        const bool on = !fs::exists(off_mark(base, r.id), ec);
        bool changed = false;
        for (ModFile& m : files) {
            if (m.toc || !is_toc(m.rel)) continue;
            const fs::path mine = modfiles_dir(base) / fs::u8path(r.id), keep = toc_store(base, r.id) / m.kind / m.rel;
            const fs::path live = mod_root(base, m.kind) / m.rel, aside = mine / "off" / m.kind / m.rel;
            if (!fs::exists(keep, ec)) {
                fs::create_directories(keep.parent_path(), ec);
                if (on && fs::exists(live, ec)) {
                    fs::copy_file(live, keep, ec);
                    if (ec) continue;   /* left as it was; tried again the next time */
                    if (std::none_of(made.begin(), made.end(), [&](const ModFile& x) { return x.key() == m.key(); })) {
                        made.push_back({ m.kind, m.rel });
                        made_changed = true;
                    }
                } else if (fs::exists(aside, ec) && !move_file(aside, keep, &err)) {
                    continue;
                }
            }
            /* the update's own list, kept aside by this mod: compose_tocs' to put back */
            if (m.kept && fs::exists(mine / "orig" / m.rel, ec)) {
                const fs::path own = toc_shared(base) / "orig" / m.kind / m.rel;
                if (fs::exists(own, ec))
                    fs::remove(mine / "orig" / m.rel, ec);
                else if (!move_file(mine / "orig" / m.rel, own, &err))
                    continue;
            }
            m.toc = true;
            m.kept = false;
            changed = true;
        }
        if (made_changed) made_write(base, made);   /* before the list says the mod's is no longer its file in place */
        made_changed = false;
        if (changed) list_write(base, r.id, files);
    }
}

/* The file lists in place made again from the mods that are on (above); one
 * no mod has a list for any more is taken away, and the update's own, if it
 * had one, put back. */
bool compose_tocs(const fs::path& base, std::string* err)
{
    std::error_code ec;
    struct Place {
        ModFile file;
        std::vector<std::string> ids;   /* the mods with a list for it, in the order installed */
    };
    std::map<std::string, Place> places;
    std::vector<std::pair<std::string, std::vector<ModFile>>> on;
    for (const ModRow& r : mods_read(base)) {
        std::vector<ModFile> files;
        if (fs::exists(off_mark(base, r.id), ec) || !mod_files(base, r.id, &files)) continue;
        for (const ModFile& m : files) {
            if (!m.toc || !fs::exists(toc_store(base, r.id) / m.kind / m.rel, ec)) continue;
            Place& p = places[m.key()];
            if (p.ids.empty()) p.file = { m.kind, m.rel };
            p.ids.push_back(r.id);
        }
        on.push_back({ r.id, std::move(files) });
    }
    const std::vector<ModFile> before = made_read(base);
    if (places.empty() && before.empty()) return true;
    const fs::path shared = toc_shared(base);
    auto was_made = [&](const std::string& key) {
        return std::any_of(before.begin(), before.end(), [&](const ModFile& m) { return m.key() == key; });
    };
    std::set<fs::path> dirs;
    for (const ModFile& m : before) {
        if (places.count(m.key())) continue;
        const fs::path root = mod_root(base, m.kind), live = root / m.rel, own = shared / "orig" / m.kind / m.rel;
        fs::remove(live, ec);
        if (fs::exists(own, ec) && !move_file(own, live, err)) return false;
        add_dirs(dirs, root, m.rel);
    }
    remove_empty_dirs(dirs);
    std::vector<ModFile> made;
    for (const auto& [key, place] : places) {
        const ModFile& at = place.file;
        const fs::path first = toc_store(base, place.ids[0]) / at.kind / at.rel;
        Toc toc;
        if (!toc.read(first)) {
            *err = dod3::trf("could not read {1}", utf8(first));
            return false;
        }
        /* the folder the list's paths start from, the one above the list's own, as the start of a ModFile::key */
        const std::string top = [&] {
            const ModFile above{ at.kind, at.rel.parent_path().parent_path() / "x" };
            const std::string k = above.key();
            return k.substr(0, k.size() - 1);
        }();
        bool changed = false;
        for (const auto& [id, files] : on) {
            if (id == place.ids[0]) continue;
            Toc own;
            const bool has_own = std::find(place.ids.begin(), place.ids.end(), id) != place.ids.end() &&
                                 own.read(toc_store(base, id) / at.kind / at.rel);
            for (const ModFile& f : files) {
                if (f.toc || is_toc(f.rel)) continue;
                const std::string fk = f.key();
                if (!fk.starts_with(top)) continue;
                const std::string k = fk.substr(top.size());
                const auto line = has_own ? own.at.find(k) : own.at.end();
                if (line != own.at.end()) {
                    changed |= toc.set(k, own.lines[line->second]);
                    continue;
                }
                const uint64_t size = fs::file_size(mod_root(base, f.kind) / f.rel, ec);
                if (!ec) changed |= toc.set_size(k, size);
                ec.clear();
            }
        }
        const fs::path live = mod_root(base, at.kind) / at.rel, own = shared / "orig" / at.kind / at.rel;
        /* the update's own list, if it has one: aside, to put back when no mod has one */
        if (at.kind == "patch" && !was_made(key) && fs::exists(live, ec) && !fs::exists(own, ec) &&
            !move_file(live, own, err))
            return false;
        fs::path part = live;
        part += ".partial";
        fs::create_directories(live.parent_path(), ec);
        ec.clear();
        if (changed) {
            if (!write_file(part, toc.text())) ec = std::make_error_code(std::errc::io_error);
        } else {
            fs::copy_file(first, part, fs::copy_options::overwrite_existing, ec);   /* the mod's own, byte for byte */
        }
        if (!ec) move_patiently(part, live, ec);
        if (ec) {
            *err = dod3::trf("could not write {1}", utf8(live));
            return false;
        }
        made.push_back({ at.kind, at.rel });
    }
    if (fs::is_directory(shared / "orig", ec) && !count_files(shared / "orig")) fs::remove_all(shared / "orig", ec);
    if (made_write(base, made)) return true;
    *err = dod3::trf("could not write {1}", utf8(shared / "made.txt"));
    return false;
}

/* One mod removed (Plan::remove_ids): the DLC Undub's folder, the voice
 * pack's lists written again; any other by its list -- its files in
 * game/mods and the update's folder deleted (or, switched off, the ones set
 * aside), the update's own put back, the folders it leaves empty removed. A
 * file in place that is another mod's is left alone. A mod without a list
 * (mod_removable) is left as it is, with an error. The title's file lists
 * are the caller's to make again (compose_tocs). */
bool remove_mod(const fs::path& base, const std::string& id, std::string* err)
{
    std::error_code ec;
    if (id == kUndubId) {
        const fs::path jpv = jpv_dir(base);
        fs::remove_all(jpv / "UNDUB", ec);
        if (ec) {
            *err = dod3::trf("could not remove {1}: {2}", utf8(jpv / "UNDUB"), dod3::error_text(ec));
            return false;
        }
        if (fs::is_directory(jpv / "SQEX03GAME", ec) && !dlc_write_jpv_lists(base / "game/disc", true)) {
            *err = dod3::tr("could not write the voice pack's file lists again");
            return false;
        }
        return mods_forget(base, id, err);
    }
    migrate_tocs(base);
    const fs::path orig = modfiles_dir(base) / fs::u8path(id) / "orig", off = modfiles_dir(base) / fs::u8path(id) / "off";
    std::vector<ModFile> list;
    if (!mod_files(base, id, &list)) {
        *err = dod3::trf("the files of {1} were not listed when it was installed: add the update package and remove "
                         "all the mods",
                         id);
        return false;
    }
    const std::map<std::string, std::string> others = files_on(base, id);
    std::set<fs::path> dirs;
    for (const ModFile& m : list) {
        if (m.toc) continue;   /* in the mod's own folder, which goes below */
        const fs::path root = mod_root(base, m.kind), live = root / m.rel;
        if (const auto theirs = others.find(m.key()); theirs != others.end()) {
            if (m.kept && fs::exists(orig / m.rel, ec)) hand_over(base, theirs->second, m, orig / m.rel);
            continue;
        }
        if (m.kept) {
            /* the update's own back over the mod's -- unless it is back already
             * (switched off, or a removal cut short) */
            if (fs::exists(orig / m.rel, ec)) {
                move_patiently(orig / m.rel, live, ec);
                if (ec) {   /* the list and what it kept aside stay: removing it again finishes */
                    *err = dod3::trf("could not put back {1}: {2}", utf8(live), dod3::error_text(ec));
                    return false;
                }
            }
        } else if (!fs::exists(off / m.kind / m.rel, ec)) {
            fs::remove(live, ec);   /* the mod's own file (switched off, it is in off/) */
        }
        add_dirs(dirs, root, m.rel);
    }
    remove_empty_dirs(dirs);
    fs::remove_all(modfiles_dir(base) / fs::u8path(id), ec);
    fs::remove(list_file(base, id), ec);
    fs::remove(off_mark(base, id), ec);
    fs::remove(info_file(base, id), ec);
    return mods_forget(base, id, err);
}

/* The files a mod to install brings, as its list will name them. */
bool planned_files(const fs::path& base, const Source& s, std::vector<ModFile>* out, std::string* err)
{
    if (s.form == ModForm::Zip) {
        std::vector<ZipEntry> es;
        if (!zip_list(s.path, &es, err)) return false;
        if (movie_entries(es)) {
            for (const ZipEntry& e : es)
                if (!e.dir) out->push_back({ "tree", fs::path(kMoviesDir) / upper(utf8(fs::u8path(e.name).filename())) });
        } else {
            const std::string strip = zip_strip_prefix(es);
            for (const ZipEntry& e : es) {
                if (e.dir) continue;
                const std::string to = route_to_patch(base, zip_layout(e.name, strip).value_or(""));
                const size_t sl = to.find('/');
                if (sl != std::string::npos) out->push_back({ to.substr(0, sl), fs::u8path(to.substr(sl + 1)) });
            }
        }
    } else if (s.form == ModForm::Pkg) {
        Pkg pkg;
        if (!pkg_open(s.path, &pkg, err)) return false;
        const std::string title = cid_title(pkg.content_id);
        for (const PkgEntry& e : pkg.entries) {
            const std::string to = e.dir ? "" : route_to_patch(base, mod_layout(title, e.name).value_or(""));
            const size_t sl = to.find('/');
            if (sl != std::string::npos) out->push_back({ to.substr(0, sl), fs::u8path(to.substr(sl + 1)) });
        }
    }
    return true;
}

/* Named translation parts share a language prefix (UK-GAME, UK-DLC,
 * ES-MOVIES, ...). Unrelated PKG- and ZIP- IDs must stay independent. */
bool translation_off(const fs::path& base, const std::string& id)
{
    const size_t sep = id.find('-');
    const auto& known = known_mods();
    if (sep == std::string::npos ||
        std::none_of(known.begin(), known.end(), [&](const DlcInfo& m) { return id == m.id; }))
        return false;
    const std::string prefix = id.substr(0, sep + 1);
    bool found = false;
    for (const ModRow& r : mods_read(base)) {
        if (!r.id.starts_with(prefix)) continue;
        if (mod_enabled(base, r.id)) return false;
        found = true;
    }
    return found;
}

/* A mod: a package's files where mod_layout puts them, a movie or cooked-asset
 * archive where zip_layout puts them, the DLC Undub (above). */
bool install_mod(const fs::path& base, const Source& s, const fs::path& stage,
                 const std::function<bool(uint64_t)>& progress, std::string* err)
{
    std::error_code ec;
    if (s.form == ModForm::Undub) return install_undub(base, s, stage, progress, err);
    migrate_tocs(base);
    {   /* before anything is unpacked: a mod that is on has one of its files */
        std::vector<ModFile> brings;
        if (!planned_files(base, s, &brings, err)) return false;
        if (const std::string clash = conflict(base, s.id, s.name, brings); !clash.empty()) {
            *err = clash;
            return false;
        }
    }
    const fs::path part = stage / "mod";
    fs::remove_all(part, ec);
    bool routed_script = false;
    if (s.form == ModForm::Zip) {
        std::vector<ZipEntry> es;
        if (!zip_list(s.path, &es, err)) return false;
        const bool movies_only = movie_entries(es);
        const std::string strip = movies_only ? std::string() : zip_strip_prefix(es);
        uint64_t before = 0;
        for (const ZipEntry& e : es) {
            if (e.dir) continue;
            std::string to;
            if (movies_only) {
                to = std::string("tree/") + kMoviesDir + "/" + upper(utf8(fs::u8path(e.name).filename()));
            } else {
                const std::string raw_to = zip_layout(e.name, strip).value_or("");
                to = route_to_patch(base, raw_to);
                if (to == kScriptPackage) routed_script = true;
            }
            if (!to.empty() &&
                !zip_extract(s.path, e, part / fs::u8path(to), [&](uint64_t x) { return progress(before + x); }, err))
                return false;
            before += e.csize;
        }
    } else {
        Pkg pkg;
        if (!pkg_open(s.path, &pkg, err)) return false;
        if (const KnownPkg* k = known_pkg(pkg)) pkg.expect_sha1 = k->sha1;
        const std::string title = cid_title(pkg.content_id);
        if (!pkg_extract(pkg, part, [&](uint64_t x, uint64_t) { return progress(x); }, err,
                         [&](const std::string& n) {
                             const std::string raw_to = mod_layout(title, n).value_or("");
                             const std::string to = route_to_patch(base, raw_to);
                             if (to == kScriptPackage && raw_to != to) routed_script = true;
                             return to;
                         }))
            return false;
    }
    ModInfo about = s.about;
    const fs::path patch = mod_root(base, "patch");
    /* Skip overwriting PATCH/SQEX03GAME.XXX when a routed/zipped 1.00 package
     * arrives on a 1.01 install so menu_patch continues to work cleanly. */
    const fs::path mod_script = part / kScriptPackage;
    if (routed_script && fs::exists(mod_script, ec) &&
        fs::exists(patch / "SQEX03GAME/COOKEDPS3/SQEX03GAME.XXX", ec) && is_100_script_package(mod_script)) {
        fs::remove(mod_script, ec);
        fs::remove(part / (std::string(kScriptPackage) + ".UNCOMPRESSED_SIZE"), ec);
        std::set<fs::path> pdirs;
        add_dirs(pdirs, part, fs::path(kScriptPackage));
        pdirs.insert(part / "patch");
        remove_empty_dirs(pdirs);
        about.script = false;
    }
    /* Identification already checked unknown packages and ZIPs. Keep that
     * decision: a second scan would also reinterpret known translations. */
    /* Reject an empty replacement before removing the installed mod. */
    const bool has_patch = fs::exists(part / "patch", ec), has_tree = fs::exists(part / "tree", ec);
    if (!has_patch && !has_tree) {
        *err = dod3::tr("nothing in it to install");
        return false;
    }
    if (has_patch && !installed(base).update) {
        *err =
            dod3::trf("{1} goes into the 1.01 update's folder: add the update package too", dod3::tr(s.name.c_str()));
        return false;
    }
    /* The same mod installed before: its files go first (the update's own
     * put back), so what it replaces now is the game's. One installed before
     * the lists were kept, with files in the update's folder, is installed
     * over without a list: removing it still takes the update. */
    /* Remember the card's setting before replacing its last installed part. */
    const bool keep_off = translation_off(base, s.id);
    const bool had_list = has_list(base, s.id);
    bool listed = true;   /* this install keeps a list of its files */
    if (!had_list)
        for (const ModRow& r : mods_read(base))
            if (r.id == s.id && r.in_patch()) listed = false;
    if (had_list && !(remove_mod(base, s.id, err) && compose_tocs(base, err))) return false;
    const std::string where = has_patch ? (has_tree ? "patch,tree" : "patch") : "tree";
    const fs::path orig = modfiles_dir(base) / fs::u8path(s.id) / "orig";
    std::vector<ModFile> files;
    auto list_files = [&](const char* kind) {
        const fs::path from = part / kind;
        for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) {
                if (ec) return false;
                continue;
            }
            ModFile m{ kind, it->path().lexically_relative(from) };
            m.toc = is_toc(m.rel);
            if (!m.toc && m.kind == "patch") {
                m.kept = fs::exists(patch / m.rel, ec);
                if (ec) return false;
            }
            files.push_back(m);
        }
        return !ec;
    };
    // Record the complete removal plan before moving any live files.
    if (listed && ((has_patch && !list_files("patch")) || (has_tree && !list_files("tree")) ||
                   !list_write(base, s.id, files))) {
        *err = dod3::trf("could not write {1}", utf8(list_file(base, s.id)));
        return false;
    }
    if (!mods_record(base, { s.id, where, s.name }, err)) {
        if (listed) fs::remove(list_file(base, s.id), ec);
        return false;
    }
    auto rollback = [&]() {
        std::string why;
        if (listed && (!remove_mod(base, s.id, &why) || !compose_tocs(base, &why))) *err += "\n" + why;
        return false;
    };
    for (const ModFile& m : files) {
        if (m.kept && !move_file(patch / m.rel, orig / m.rel, err)) return rollback();
        if (m.toc && !move_file(part / m.kind / m.rel, toc_store(base, s.id) / m.kind / m.rel, err))
            return rollback();
    }
    if (has_patch && !merge_move(part / "patch", patch, err)) return rollback();
    if (has_tree && !merge_move(part / "tree", mods_dir(base), err)) return rollback();
    fs::remove_all(part, ec);
    if ((s.form == ModForm::Pkg || s.form == ModForm::Zip) &&
        (!about.content_id.empty() || !about.file.empty() || about.cp1251 || about.script || about.eboot ||
         about.skipped))
        info_write(base, s.id, about);
    if (keep_off) return set_mod_enabled(base, s.id, false, err) || rollback();
    return compose_tocs(base, err) || rollback();
}

/* The installed mods removed (Plan::remove_mods): each listed one by itself
 * (the update's own files put back), then the rest of game/mods' files (the
 * setup's own, no links there) and the DLC chapters' voices. A mod with files
 * in the update's folder but no list stays listed until the update is
 * installed again, which puts its own files back. */
bool remove_mods(const fs::path& base, std::string* err)
{
    std::error_code ec;
    for (const ModRow& r : mods_read(base))
        if ((r.id == kUndubId || has_list(base, r.id)) && !remove_mod(base, r.id, err)) return false;
    for (fs::directory_iterator it(mods_dir(base), ec), end; !ec && it != end; it.increment(ec))
        if (it->path().filename() != "installed.txt") fs::remove_all(it->path(), ec);
    if (fs::exists(jpv_dir(base) / "UNDUB", ec) && !remove_mod(base, kUndubId, err)) return false;
    auto rows = mods_read(base);
    std::erase_if(rows, [](const ModRow& r) { return !r.in_patch(); });
    for (ModRow& r : rows) r.where = "patch";
    return mods_write(base, rows, err);
}

/* The update installed again (its PATCH folder replaced whole): the mods'
 * files there went with the old folder, and the update's own files they
 * kept aside are the old update's. A mod with files only there is
 * forgotten; one with files in game/mods too is kept, as those. The title's
 * file lists are the caller's to make again (compose_tocs). */
void forget_patch_mods(const fs::path& base)
{
    std::error_code ec;
    migrate_tocs(base);
    /* the lists made for the update's folder went with it, and the update's own kept for them is the old one */
    fs::remove_all(toc_shared(base) / "orig" / "patch", ec);
    std::vector<ModFile> made = made_read(base);
    if (std::erase_if(made, [](const ModFile& m) { return m.kind == "patch"; })) made_write(base, made);
    auto rows = mods_read(base);
    bool changed = false;
    for (auto it = rows.begin(); it != rows.end();) {
        if (!it->in_patch()) {
            ++it;
            continue;
        }
        changed = true;
        const std::string id = it->id;
        fs::remove_all(modfiles_dir(base) / fs::u8path(id) / "orig", ec);
        fs::remove_all(modfiles_dir(base) / fs::u8path(id) / "off" / "patch", ec);
        fs::remove_all(toc_store(base, id) / "patch", ec);
        if (it->where.find("tree") == std::string::npos) {
            fs::remove(list_file(base, id), ec);
            fs::remove(off_mark(base, id), ec);
            fs::remove(info_file(base, id), ec);
            fs::remove_all(modfiles_dir(base) / fs::u8path(id), ec);
            it = rows.erase(it);
            continue;
        }
        std::vector<ModFile> files;
        if (mod_files(base, id, &files)) {
            std::erase_if(files, [](const ModFile& m) { return m.kind != "tree"; });
            list_write(base, id, files);
        }
        it->where = "tree";
        ++it;
    }
    if (changed) mods_write(base, rows);
}

}  // namespace

bool mods_need_update(const fs::path& base)
{
    for (const ModRow& r : mods_read(base))
        if (r.in_patch() && !has_list(base, r.id)) return true;
    return false;
}

bool mod_removable(const fs::path& base, const std::string& id) { return id == kUndubId || has_list(base, id); }

bool mod_switchable(const fs::path& base, const std::string& id) { return id != kUndubId && has_list(base, id); }

bool mod_enabled(const fs::path& base, const std::string& id)
{
    std::error_code ec;
    return !fs::exists(off_mark(base, id), ec);
}

std::string mod_conflict(const fs::path& base, const Source& mod)
{
    std::vector<ModFile> files;
    std::string err;
    if (mod.kind != SourceKind::Mod || !planned_files(base, mod, &files, &err)) return "";
    return conflict(base, mod.id, mod.name, files);
}

std::string mod_conflict(const fs::path& base, const std::string& id)
{
    std::vector<ModFile> files;
    if (!mod_files(base, id, &files)) return "";
    return conflict(base, id, row_name(base, id), files);
}

ModInfo mod_info(const fs::path& base, const std::string& id)
{
    ModInfo m;
    for (const std::string& l : read_lines(info_file(base, id))) {
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = l.substr(0, eq), v = l.substr(eq + 1);
        if (k == "cid") m.content_id = v;
        if (k == "file") m.file = v;
        if (k == "eboot") m.eboot = v == "1";
        if (k == "skipped") m.skipped = (unsigned)strtoul(v.c_str(), nullptr, 10);
        if (k == "script") m.script = v == "1";
        if (k == "cp1251") m.cp1251 = v == "1";
    }
    return m;
}

std::vector<std::string> mod_notes(const ModInfo& m)
{
    std::vector<std::string> notes;
    if (m.eboot)
        notes.push_back(dod3::tr("Its EBOOT.BIN is not used: the port is its own executable, so a mod that needs a "
                                 "changed one may not work as its author meant."));
    if (m.skipped)
        notes.push_back(dod3::trnf(m.skipped,
                                   "{1} file in it has no use here and is left out (system files, or a folder the "
                                   "game does not read).",
                                   "{1} files in it have no use here and are left out (system files, or a folder "
                                   "the game does not read).",
                                   m.skipped));
    if (m.script)
        notes.push_back(dod3::tr("It has a script package of its own (SQEX03GAME.XXX). The port adds its menu pages "
                                 "and entries to it (the Settings pages, Quit Game) and what works "
                                 "through them, but leaves out any that need a part the mod has changed itself; "
                                 "dod3.log says which."));
    return notes;
}

/* File by file, each step done only if it is still to do, so a switch cut
 * short is finished by doing it again. */
bool set_mod_enabled(const fs::path& base, const std::string& id, bool on, std::string* err)
{
    std::error_code ec;
    std::vector<ModFile> list;
    migrate_tocs(base);
    if (!mod_switchable(base, id) || !mod_files(base, id, &list)) {
        *err = dod3::tr("this mod was installed without a list of its files; install it again to switch it on and "
                        "off");
        return false;
    }
    const fs::path orig = modfiles_dir(base) / fs::u8path(id) / "orig", off = modfiles_dir(base) / fs::u8path(id) / "off",
                   mark = off_mark(base, id);
    if (on && fs::exists(mark, ec)) {
        if (const std::string clash = conflict(base, id, row_name(base, id), list); !clash.empty()) {
            *err = clash;
            return false;
        }
    }
    /* a file in place that is another mod's (an install from before two mods
     * with the same file were kept apart) stays where it is */
    const std::map<std::string, std::string> others = files_on(base, id);
    std::set<fs::path> dirs;
    /* The card can undo completed parts by their markers. Until this
     * part's marker changes, undo only moves made by this attempt, in
     * reverse order so a restored update file goes back first. */
    std::vector<std::pair<fs::path, fs::path>> moved;
    auto transfer = [&](const fs::path& from, const fs::path& to) {
        if (!move_file(from, to, err)) return false;
        moved.emplace_back(from, to);
        return true;
    };
    auto rollback = [&]() {
        for (auto it = moved.rbegin(); it != moved.rend(); ++it) {
            std::string why;
            if (!move_file(it->second, it->first, &why)) {
                *err += "\n" + why;
                break;  /* a subsequent rename could overwrite the file we couldn't move */
            }
        }
        return false;
    };
    for (const ModFile& m : list) {
        if (m.toc || others.count(m.key())) continue;
        const fs::path root = mod_root(base, m.kind), live = root / m.rel, aside = off / m.kind / m.rel,
                       own = orig / m.rel;
        if (!on) {
            if (fs::exists(live, ec) && !fs::exists(aside, ec) && !transfer(live, aside)) return rollback();
            if (m.kept && !fs::exists(live, ec) && fs::exists(own, ec) && !transfer(own, live)) return rollback();
            add_dirs(dirs, root, m.rel);
        } else if (fs::exists(aside, ec)) {
            if (m.kept && fs::exists(live, ec) && !fs::exists(own, ec) && !transfer(live, own)) return rollback();
            if (!fs::exists(live, ec) && !transfer(aside, live)) return rollback();
        }
    }
    if (!on) {
        if (!fs::exists(mark, ec) && !write_index(mark, "switched off: the files are in off/\n")) {
            *err = dod3::trf("could not write {1}", utf8(mark));
            return rollback();
        }
        remove_empty_dirs(dirs);
    } else {
        fs::remove(mark, ec);
        if (ec) {
            *err = dod3::trf("could not remove {1}: {2}", utf8(mark), dod3::error_text(ec));
            return rollback();
        }
        fs::remove_all(off, ec);
        fs::remove(modfiles_dir(base) / fs::u8path(id), ec);   /* when nothing was kept aside, the folder is empty */
    }
    return compose_tocs(base, err);
}

bool set_mods_enabled(const fs::path& base, const std::vector<std::string>& ids, bool on, std::string* err)
{
    if (ids.size() == 1) return set_mod_enabled(base, ids.front(), on, err);
    /* A conflict in the last part must be reported before moving the first. */
    if (on) {
        for (const std::string& id : ids) {
            if (mod_enabled(base, id)) continue;
            *err = mod_conflict(base, id);
            if (!err->empty()) return false;
        }
    }
    /* Replay every part. An interrupted switch can leave some files on
     * the wrong side even when the marker already matches the request.
     * Only undo changes of state, never a repair to the original state. */
    std::vector<std::string> changed;
    for (const std::string& id : ids) {
        const bool was_on = mod_enabled(base, id);
        const bool ok = set_mod_enabled(base, id, on, err);
        /* File list composition can fail after the marker changes. */
        if (was_on != on && (ok || mod_enabled(base, id) == on)) changed.push_back(id);
        if (ok) continue;
        for (auto it = changed.rbegin(); it != changed.rend(); ++it) {
            std::string why;
            if (!set_mod_enabled(base, *it, !on, &why)) *err += "\n" + why;
        }
        return false;
    }
    return true;
}

const std::vector<DlcInfo>& known_mods()
{
    /* kept in installed.txt as they are here; shown through tr() */
    static const std::vector<DlcInfo> k = {
        { "UNDUB", TR_NOOP("Japanese voices for the DLC chapters (DLC Undub)") },
        { "ES-GAME", TR_NOOP("Spanish translation: the game") },
        { "ES-DATA", TR_NOOP("Spanish translation: title screen and menus") },
        { "ES-MOVIES", TR_NOOP("Spanish translation: movies") },
        { "ES-DLC", TR_NOOP("Spanish translation: the DLC") },
        { "ES-JPV", TR_NOOP("Spanish translation: the Japanese voices' movies") },
        { "PT-GAME", TR_NOOP("Brazilian Portuguese translation: the game") },
        { "PT-DLC", TR_NOOP("Brazilian Portuguese translation: the DLC") },
        { "TR-GAME", TR_NOOP("Turkish translation: the game") },
        { "TR-DLC", TR_NOOP("Turkish translation: the DLC") },
        { "UK-GAME", TR_NOOP("Ukrainian translation (game)") },
        { "UK-DLC", TR_NOOP("Ukrainian translation (DLC)") },
        { "RU-GAME", TR_NOOP("Russian translation: the game") },
        { "RU-DATA", TR_NOOP("Russian translation: title screen and menus") },
        { "RU-DLC", TR_NOOP("Russian translation: the DLC") },
    };
    return k;
}

const std::vector<DlcInfo>& known_dlc()
{
    static const std::vector<DlcInfo> k = {
        { "ADDJAPANESEVOICE", TR_NOOP("Japanese Voice Pack") },
        { "ADDSCENARIO00000", TR_NOOP("Zero's Prologue") },
        { "ADDSCENARIO00001", TR_NOOP("One's Prologue") },
        { "ADDSCENARIO00002", TR_NOOP("Two's Prologue") },
        { "ADDSCENARIO00003", TR_NOOP("Three's Prologue") },
        { "ADDSCENARIO00004", TR_NOOP("Four's Prologue") },
        { "ADDSCENARIO00005", TR_NOOP("Five's Prologue") },
        { "ADDSONG000000001", TR_NOOP("Drakengard BGM Remix Pack") },
        { "ADDSONG000000002", TR_NOOP("NieR BGM Remix Pack") },
        { "ADDSONG000000003", TR_NOOP("BGM Remix Pack") },
        { "ADDWEAPONCLOTHE0", TR_NOOP("Zero's Garb (Variety Pack)") },
        { "ADDWEAPONCLOTHE1", TR_NOOP("Caim's Garb") },
        { "ADDWEAPONCLOTHE2", TR_NOOP("Furiae's Garb") },
        { "ADDWEAPONCLOTHE3", TR_NOOP("Manah's Garb") },
        { "ADDWEAPONCLOTHE4", TR_NOOP("Eris's Garb") },
        { "ADDWEAPONCLOTHE5", TR_NOOP("Nier's Garb") },
        { "ADDWEAPONCLOTHE6", TR_NOOP("Kain\xC3\xA9's Garb") },
        { "ADDWEAPONCLOTHE7", TR_NOOP("Beautiful Child") },
        { "ADDWEAPONCLOTHE8", TR_NOOP("Tokyo Tower") },
        { "ADDWEAPONCLOTHE9", TR_NOOP("Experimental Weapon 7") },
    };
    return k;
}

bool update_required() { return DOD3_EBOOT == 101; }
const char* eboot_path() { return DOD3_EBOOT == 101 ? "elf/EBOOT_101.ELF" : "elf/EBOOT.ELF"; }

uint64_t Plan::bytes() const
{
    uint64_t n = disc.bytes + update.bytes + eboot.bytes;
    for (const Source& d : dlc) n += d.bytes;
    for (const Source& m : mods) n += m.bytes;
    return n;
}

uint64_t free_bytes(const fs::path& base)
{
#if defined(__PROSPERO__)
    /* Not known on a PlayStation 5: a title may not ask the kernel's statfs
     * (only libkernel_sys exports it), and the statvfs that fs::space asks is
     * the platform layer's stand-in (ps5platform/libc.h), which says 16 GiB
     * free on every disk: an install of 27 GiB was refused on a console with
     * 200 GB free. 0 = not known, which no caller refuses an install for. */
    (void)base;
    return 0;
#else
    std::error_code ec;
    fs::path p = fs::absolute(base, ec);
    while (!p.empty() && !fs::exists(p, ec) && p != p.parent_path()) p = p.parent_path();
    const fs::space_info s = fs::space(p, ec);
    return ec ? 0 : s.available;
#endif
}

Status installed(const fs::path& base)
{
    std::error_code ec;
    Status s;
    s.disc = disc_installed(base);
    s.update = !fs::exists(update_dir(base) / ".installing", ec) && !ec &&
               fs::exists(update_dir(base) / "USRDIR/PATCH/SQEX03GAME/COOKEDPS3/COALESCED_INT.BIN", ec);
    s.eboot = fs::file_size(base / eboot_path(), ec) > 0 && !ec;
    s.eboot_bin = fs::exists(
        update_required() ? update_dir(base) / "USRDIR/EBOOT.BIN" : base / "game/disc/PS3_GAME/USRDIR/EBOOT.BIN", ec);
    for (const DlcInfo& d : known_dlc())
        if (!fs::exists(dlc_dir(base) / fs::u8path(std::string(".installing-") + d.id), ec) && !ec &&
            fs::is_directory(dlc_dir(base) / "USRDIR/DLC" / d.id, ec)) s.dlc.insert(d.id);
    for (const ModRow& r : mods_read(base)) {
        if (r.where == "jpv" && !fs::exists(jpv_dir(base) / "UNDUB/UNDUB.TXT", ec)) continue;
        s.mods.push_back({ r.id, r.name });
    }
    return s;
}

bool gamedata_layout(const fs::path& root)
{
    std::error_code ec;
    const fs::path disc_game = root / "PS3_GAME/USRDIR/SQEX03GAME";
    if (!fs::is_directory(disc_game, ec)) return false;
    const fs::path data = root / "game/BLES00000DATA";
    const fs::path target = data / "USRDIR/FIOS-UNREALENGINE3/SQEX03GAME";
    static const char* const kFolders[] = { "COOKEDSOUND", "COOKEDPS3" };
    bool ok = true;
    fs::create_directories(target, ec);
    if (!fs::exists(data / "ICON0.PNG", ec)) fs::copy_file(root / "PS3_GAME/ICON0.PNG", data / "ICON0.PNG", ec);
    for (const char* f : kFolders) {
        const fs::path link = target / f, src = disc_game / f;
        if (is_link(link)) {   /* before is_directory: that follows the link */
            if (fs::is_directory(link, ec)) continue;
            fprintf(stderr, "[gamedata] %s points nowhere (was the folder moved?): linking it again\n", f);
            remove_link(link);
        } else if (fs::is_directory(link, ec)) {
            /* the title's own copy: whole, or cut short (the title would then
             * skip its install and miss the files) */
            if (count_files(link) >= count_files(src)) continue;
            fprintf(stderr, "[gamedata] %s is a copy that was cut short: replacing it with a link\n", f);
            const fs::path cut = target / (std::string(f) + ".partial");
            fs::rename(link, cut, ec);
            if (ec) {
                ok = false;
                break;
            }
            fs::remove_all(cut, ec);   /* a real folder, no links in it */
        }
        if (!make_link(src, link)) {
            ok = false;
            break;
        }
        fprintf(stderr, "[gamedata] %s: linked to the disc's (no copy needed)\n", f);
    }
    if (!ok) {
        /* no links here (exFAT, a network drive): leave no tree, so the title
         * installs the game data itself (about 8 minutes, once) */
        fprintf(stderr,
                "[gamedata] could not link the game data to the disc; the game will copy it on its first start\n");
        for (const char* f : kFolders)
            if (is_link(target / f)) remove_link(target / f);
        bool links = false;
        for (const char* f : kFolders) links |= is_link(target / f);
        if (!links) fs::remove_all(data, ec);
    }
    return ok;
}

bool key_art(const Source& game, std::vector<uint8_t>* png)
{
    std::string err;
    if (game.psn) {
        Pkg pkg;
        return pkg_open(game.path, &pkg, &err) && pkg_read_file(pkg, "PIC1.PNG", png, &err);
    }
    if (source_is_dir(game.path)) {   /* a folder: the file itself (open_disc would list the disc) */
        SourceEntry pic;
        return source_find(game.path, "PS3_GAME/PIC1.PNG", &pic) && source_read_all(pic.id, 64u << 20, png) &&
               !png->empty();
    }
    Disc disc;
    return open_disc(game.path, &disc, &err) && read_disc_file(disc, "PS3_GAME/PIC1.PNG", png);
}

namespace {

/* What a mod package calls itself (its PARAM.SFO's TITLE), if that says more
 * than the game's name; else "". */
std::string pkg_title(const Pkg& pkg)
{
    bool has = false;
    for (const PkgEntry& e : pkg.entries) has |= !e.dir && e.name == "PARAM.SFO" && e.size <= (1u << 20);
    std::vector<uint8_t> sfo;
    std::string err, title;
    if (!has || !pkg_read_file(pkg, "PARAM.SFO", &sfo, &err) || !param_sfo_text(sfo, "TITLE", &title)) return "";
    title = one_line(title, 80);
    /* its letters and digits, the (R) and (TM) signs aside: "Drakengard(R) 3" is the game's own name */
    std::string plain;
    for (size_t i = 0; i < title.size(); i++) {
        const unsigned char c = (unsigned char)title[i];
        if (!title.compare(i, 2, "\xC2\xAE"))
            i += 1;
        else if (!title.compare(i, 3, "\xE2\x84\xA2"))
            i += 2;
        else if (c >= 0x80 || isalnum(c))
            plain += (char)toupper(c);
    }
    return plain.empty() || plain == "DRAKENGARD3" ? std::string() : title;
}

/* A package for this game that is none of Sony's: a mod, its files where
 * mod_layout puts them. Homebrew tools make debug packages, and some make
 * retail ones; NoPayStation's licence "FIX" packages are debug packages too. */
bool identify_mod_pkg(const fs::path& p, const std::string& cid, Source* s, std::string* err)
{
    Pkg pkg;
    if (!pkg_open(p, &pkg, err)) return false;
    if (licence_only(pkg)) {
        *err = dod3::tr("this is a licence fix package, not the DLC itself. It is not needed: add the DLC packages");
        return false;
    }
    const std::string title = cid_title(cid);
    if (title != "BLUS31197" && title != "NPUB31251") {
        *err = pkg.debug ? dod3::trf("a homebrew package for another game ({1})", cid)
                         : dod3::trf("a package for another game ({1})", cid);
        return false;
    }
    ModInfo about;
    std::string unused;   /* the first file the port has no use for */
    TranslationScan translation;
    std::vector<std::string> msg_entries, dlc_xxx_entries;
    for (const PkgEntry& e : pkg.entries) {
        if (e.dir) continue;
        const std::optional<std::string> to = mod_layout(title, e.name);
        if (!to) {
            if (upper(e.name) == "USRDIR/EBOOT.BIN")
                about.eboot = true;
            else if (!about.skipped++)
                unused = e.name;
            continue;
        }
        if (to->empty()) continue;
        s->bytes += e.size;
        about.script |= *to == kScriptPackage || sqex_subpath(*to) == "SQEX03GAME/COOKEDPS3/SQEX03GAME.XXX";
        bool is_msg = false, is_dlc_xxx = false;
        translation_scan_entry(&translation, e.name, *to, &is_msg, &is_dlc_xxx);
        if (is_msg && e.size <= (64u << 20))
            msg_entries.push_back(e.name);
        else if (is_dlc_xxx && e.size <= (32u << 20) && dlc_xxx_entries.size() < 16)
            dlc_xxx_entries.push_back(e.name);
    }
    if (!s->bytes) {
        if (about.skipped)
            *err = dod3::trf("a package with no file the game reads here ({1})", one_line(unused, 120));
        else if (about.eboot)
            *err = dod3::tr("a package that holds only an executable (EBOOT.BIN), which the port, being its own, "
                            "cannot use");
        else
            *err = dod3::tr("a package with nothing in it to install");
        return false;
    }
    if (!update_required()) {
        *err = dod3::tr("mods are for the 1.01 build");
        return false;
    }
    s->kind = SourceKind::Mod;
    s->form = ModForm::Pkg;
    about.content_id = cid;
    about.file = source_name(p);
    if (const KnownPkg* k = known_pkg(pkg)) {
        s->about = about;
        s->id = k->id;
        s->name = mod_name(k->id);
    } else if (const char* uk = ukrainian_pkg(cid, about.file)) {
        s->about = about;
        s->id = uk;
        s->name = mod_name(uk);
    } else {
        const std::string named = pkg_title(pkg);
        const char* id = translation_id(translation, { cid, named, about.file }, msg_entries, dlc_xxx_entries,
                                        [&](const std::string& name, auto* raw, auto* why) {
                                            return pkg_read_file(pkg, name, raw, why);
                                        }, about);
        s->about = about;
        if (id) {
            s->id = id;
            s->name = mod_name(s->id);
        } else {
            s->id = "PKG-" + to_hex(pkg.qa, 4);
            s->name = !named.empty() ? named : one_line(source_stem(p), 80);
        }
    }
    return true;
}

/* A PS3 package: the US PSN game, the update, a DLC pack, or a mod. */
bool identify_pkg(const fs::path& p, Source* s, std::string* err)
{
    const std::string cid = pkg_content_id(p);
    if (pkg_is_debug(p)) return identify_mod_pkg(p, cid, s, err);
    if (cid == kPsnGameId) {
        const std::string sha = pkg_footer_sha1(p);
        if (sha == kPsnUpdateSha1) {
            *err = dod3::tr("this is the PSN release's own update, which is not needed: both releases take the disc "
                            "release's 1.01 update, UP0082-BLUS31197_00-DOD3PATCH0000000-A0101-V0101-PE.pkg");
            return false;
        }
        if (sha != kPsnGameSha1) {
            *err = dod3::tr("this is not the US PSN release's game package (version 1.00), or it is damaged");
            return false;
        }
        if (!update_required()) {
            *err = dod3::tr("this build plays version 1.00, made from the disc's executable; the PSN package is for "
                            "the 1.01 build");
            return false;
        }
        Pkg pkg;
        if (!pkg_open(p, &pkg, err) || !psn_whole(pkg, err)) return false;
        s->kind = SourceKind::Disc;
        s->psn = true;
        s->id = cid;
        s->name = dod3::tr("Drakengard 3 PSN package (NPUB31251)");
        for (const PkgEntry& e : pkg.entries)
            if (!e.dir && !psn_layout(e.name).empty()) s->bytes += e.size;
        return true;
    }
    if (cid.starts_with(kEuPrefix)) {
        *err = dod3::tr("this package is from the European PSN release (NPEB01407), a build of its own; only the US "
                        "release is supported, as the disc (BLUS31197) or the PSN package (NPUB31251)");
        return false;
    }
    if (cid == kUpdateId) {
        if (pkg_footer_sha1(p) != kUpdateSha1) {
            *err = dod3::tr("this update package is not version 1.01, or it is damaged");
            return false;
        }
        if (!update_required()) {
            *err = dod3::tr("this build plays version 1.00, which takes no update");
            return false;
        }
        Pkg pkg;
        if (!pkg_open(p, &pkg, err)) return false;
        s->kind = SourceKind::Update;
        s->id = cid;
        s->name = dod3::tr("Update 1.01");
        s->bytes = pkg.payload();
        return true;
    }
    if (cid.starts_with(kDlcPrefix)) {
        const std::string id = cid.substr(sizeof kDlcPrefix - 1);
        for (const DlcInfo& d : known_dlc()) {
            if (id != d.id) continue;
            Pkg pkg;
            if (!pkg_open(p, &pkg, err)) return false;
            if (licence_only(pkg)) {
                *err = dod3::trf("this is a licence fix package, not the DLC itself. It is not needed: add the {1} "
                                 "package",
                                 dod3::tr(d.name));
                return false;
            }
            s->kind = SourceKind::Dlc;
            s->id = id;
            s->name = dod3::tr(d.name);
            s->bytes = pkg.payload();
            return true;
        }
    }
    if (cid.empty()) {
        *err = dod3::tr("an unreadable PS3 package");
        return false;
    }
    /* none of Sony's for this game: a mod, if it is for this game at all */
    return identify_mod_pkg(p, cid, s, err);
}

/* A .zip: a mod's movies (the Spanish translation's MOVIES.zip, or others)
 * or a cooked-asset mod archive. */
bool identify_zip(const fs::path& p, Source* s, std::string* err)
{
    std::vector<ZipEntry> es;
    if (!zip_list(p, &es, err)) return false;
    if (movie_entries(es)) {
        if (!update_required()) {
            *err = dod3::tr("mods are for the 1.01 build");
            return false;
        }
        bool es_movies = true;
        size_t n = 0;
        for (const ZipEntry& e : es) {
            if (e.dir) continue;
            const std::string name = upper(utf8(fs::u8path(e.name).filename()));
            es_movies &= std::any_of(std::begin(kEsMovies), std::end(kEsMovies),
                                     [&](const auto& k) { return name == k.name && e.crc == k.crc; });
            n++;
            s->bytes += e.usize;
        }
        s->kind = SourceKind::Mod;
        s->form = ModForm::Zip;
        if (es_movies && n == std::size(kEsMovies)) {
            s->id = "ES-MOVIES";
            s->name = mod_name("ES-MOVIES");
        } else {
            s->id = "ZIP-" + upper(source_stem(p));
            s->name = "Movies " + source_name(p);
        }
        return true;
    }
    const std::string strip = zip_strip_prefix(es);
    ModInfo about;
    about.file = source_name(p);
    TranslationScan translation;
    std::vector<const ZipEntry*> msg_entries, dlc_xxx_entries;
    for (const ZipEntry& e : es) {
        if (e.dir) continue;
        const std::optional<std::string> to = zip_layout(e.name, strip);
        if (!to) {
            const std::string u = upper_slash(e.name);
            if (u.ends_with("/EBOOT.BIN") || u == "EBOOT.BIN")
                about.eboot = true;
            else
                about.skipped++;
            continue;
        }
        if (to->empty()) continue;
        const std::string leaf = upper(utf8(fs::u8path(e.name).filename()));
        if (leaf.ends_with(".XXX")) {
            std::vector<uint8_t> head;
            if (!zip_read_prefix(p, e, 4, &head, err)) return false;
            if (head.size() < 4 || dod3_be32(head.data()) != kUe3Tag) {
                *err = dod3::trf("{1} is not a valid Unreal package", e.name);
                return false;
            }
        }
        s->bytes += e.usize;
        about.script |= *to == kScriptPackage || sqex_subpath(*to) == "SQEX03GAME/COOKEDPS3/SQEX03GAME.XXX";
        bool is_msg = false, is_dlc_xxx = false;
        translation_scan_entry(&translation, e.name, *to, &is_msg, &is_dlc_xxx);
        if (is_msg && e.usize <= (64u << 20))
            msg_entries.push_back(&e);
        else if (is_dlc_xxx && e.usize <= (32u << 20) && dlc_xxx_entries.size() < 16)
            dlc_xxx_entries.push_back(&e);
    }
    if (!s->bytes) {
        *err = dod3::tr("a .zip that is not a mod: unpack it and add what is inside");
        return false;
    }
    if (!update_required()) {
        *err = dod3::tr("mods are for the 1.01 build");
        return false;
    }
    const char* id = translation_id(translation, { about.file, strip }, msg_entries, dlc_xxx_entries,
                                    [&](const ZipEntry* e, auto* raw, auto* why) {
                                        return zip_read_prefix(p, *e, (size_t)e->usize, raw, why);
                                    }, about);
    s->kind = SourceKind::Mod;
    s->form = ModForm::Zip;
    s->about = about;
    if (id) {
        s->id = id;
        s->name = mod_name(s->id);
    } else {
        s->id = "ZIP-" + upper(source_stem(p));
        s->name = one_line(source_stem(p), 80);
    }
    return true;
}

/* An ELF: the game's executable, made already (this build's version). */
bool identify_elf(const fs::path& p, Source* s, std::string* err)
{
    const std::string sha = sha256_file(p);
    const bool v101 = sha == kElf101Sha256, v100 = sha == kEbootElfSha256;
    if (update_required() ? v101 : v100) {
        s->kind = SourceKind::Eboot;
        s->name = std::string("EBOOT.ELF (") + DOD3_EBOOT_NAME + ")";
        s->bytes = source_size(p);
        return true;
    }
    if (v100)
        *err = dod3::tr("this is the disc's executable (1.00); this build plays 1.01, and makes its executable from "
                        "the update");
    else if (v101)
        *err = dod3::tr("this is the update's executable (1.01); this build plays 1.00");
    else
        *err = dod3::trf("this EBOOT.ELF is not Drakengard 3's (BLUS31197) {1}", DOD3_EBOOT_NAME);
    return false;
}

}  // namespace

bool identify(const fs::path& p, Source* s, std::string* err)
{
    *s = Source();
    SourceEntry what;
    if (!source_stat(p, &what)) {
        *err = dod3::tr("not a file or a folder");
        return false;
    }
    if (what.dir) {
        /* a disc first: an installed copy of the game has the DLC's folders too, where the Undub has its own */
        SourceEntry sfo;
        const fs::path dlc = source_find(p, "PS3_GAME/PARAM.SFO", &sfo) ? fs::path() : undub_dlc_dir(p);
        if (!dlc.empty()) {
            if (!update_required()) {
                *err = dod3::tr("the DLC chapters' Japanese voices are for the 1.01 build");
                return false;
            }
            s->kind = SourceKind::Mod;
            s->form = ModForm::Undub;
            s->path = p;
            s->id = kUndubId;
            s->name = mod_name(kUndubId);
            std::vector<SourceEntry> files;
            std::string why;
            source_walk(dlc, &files, &why);
            for (const SourceEntry& f : files) s->bytes += f.size;
            return true;
        }
        Disc disc;
        if (!open_disc(p, &disc, err)) return false;
        s->kind = SourceKind::Disc;
        s->path = disc.source;
        s->name = dod3::tr("Drakengard 3 disc (BLUS31197)");
        s->bytes = disc.total;
        return true;
    }
    s->path = p;
    std::string cannot;   /* why it cannot be opened: a provider's source that is not read at any offset */
    const uint32_t first = magic(p, &cannot);
    if (!cannot.empty()) {
        *err = cannot;
        return false;
    }
    switch (first) {
    case kPkgMagic: return identify_pkg(p, s, err);
    case 0x504B0304u: return identify_zip(p, s, err);   /* "PK\3\4" */
    case 0x7F454C46u: return identify_elf(p, s, err);   /* "\x7F" "ELF" */
    case 0x53434500u:                                    /* "SCE\0": a SELF */
        *err = update_required() ? dod3::tr("EBOOT.BIN is not needed: the setup takes the game's executable from "
                                            "the update package")
                                 : dod3::tr("EBOOT.BIN is not needed: the setup takes the game's executable from "
                                            "the disc");
        return false;
    default: break;
    }
    Disc disc;   /* a disc image */
    if (!open_disc(p, &disc, err)) {
        if (source_ext(p) != ".ISO")   /* not meant as one: say what is taken */
            *err = dod3::tr("not a file the setup takes: it takes the disc (a decrypted .iso, or the folder holding "
                            "PS3_GAME), packages (.pkg), a mod's movies (.zip) and a mod's folder");
        return false;
    }
    s->kind = SourceKind::Disc;
    s->name = dod3::tr("Drakengard 3 disc image (BLUS31197)");
    s->bytes = disc.total;
    return true;
}

SourceKind meant_as(const fs::path& p)
{
    SourceEntry what;
    if (!source_stat(p, &what)) return SourceKind::Unknown;
    if (what.dir) {
        SourceEntry sfo;
        if (source_find(p, "PS3_GAME/PARAM.SFO", &sfo))
            return disc_title_id(p) == kTitleId ? SourceKind::Disc : SourceKind::Unknown;
        return undub_dlc_dir(p).empty() ? SourceKind::Unknown : SourceKind::Mod;
    }
    std::string err;
    switch (magic(p, &err)) {
    case kPkgMagic: {
        const std::string cid = pkg_content_id(p);
        if (cid == kUpdateId) return SourceKind::Update;
        if (cid == kPsnGameId) return pkg_footer_sha1(p) == kPsnUpdateSha1 ? SourceKind::Update : SourceKind::Disc;
        if (cid.starts_with(kEuPrefix)) {   /* the European release: its game or update, or one of its DLC packs */
            if (cid.find("MAINGAME") == std::string::npos) return SourceKind::Dlc;
            Pkg pkg;   /* the update is the game again, in its patch folder */
            if (!pkg_open(p, &pkg, &err)) return SourceKind::Disc;
            for (const PkgEntry& e : pkg.entries)
                if (e.name.starts_with("USRDIR/PATCH/")) return SourceKind::Update;
            return SourceKind::Disc;
        }
        if (cid.starts_with(kUkrDlcPrefix)) return SourceKind::Mod;
        if (cid.starts_with(kDlcPrefix)) return SourceKind::Dlc;
        const std::string title = cid_title(cid);
        return title == "BLUS31197" || title == "NPUB31251" ? SourceKind::Mod : SourceKind::Unknown;
    }
    case 0x504B0304u: {
        std::vector<ZipEntry> es;
        return zip_list(p, &es, &err) && (movie_entries(es) || zip_has_mod_assets(es)) ? SourceKind::Mod
                                                                                        : SourceKind::Unknown;
    }
    case 0x7F454C46u:
    case 0x53434500u: return SourceKind::Unknown;
    default: break;
    }
    return is_iso9660(p) && disc_title_id(p) == kTitleId ? SourceKind::Disc : SourceKind::Unknown;
}

bool read_eboot_bin(const fs::path& base, const Plan& plan, std::vector<uint8_t>* self, std::string* err)
{
    std::error_code ec;
    fs::path file;
    if (update_required()) {
        if (plan.update.set()) {
            Pkg pkg;
            return pkg_open(plan.update.path, &pkg, err) && pkg_read_file(pkg, "USRDIR/EBOOT.BIN", self, err);
        }
        file = update_dir(base) / "USRDIR/EBOOT.BIN";
    } else {
        if (plan.disc.set()) {
            Disc disc;
            if (!open_disc(plan.disc.path, &disc, err)) return false;
            if (read_disc_file(disc, "PS3_GAME/USRDIR/EBOOT.BIN", self)) return true;
            *err = dod3::tr("cannot read the disc's EBOOT.BIN");
            return false;
        }
        file = base / "game/disc/PS3_GAME/USRDIR/EBOOT.BIN";
    }
    if (!fs::exists(file, ec)) {
        *err = update_required() ? dod3::tr("the update is not installed") : dod3::tr("the disc is not installed");
        return false;
    }
    if (read_file(file, 256u << 20, self)) return true;
    *err = dod3::trf("cannot read {1}", utf8(file));
    return false;
}

bool make_elf(const std::vector<uint8_t>& self, const Keys& keys, std::vector<uint8_t>* elf, bool* wrong_keys,
              std::string* err)
{
    *wrong_keys = false;
    if (!keys.complete()) {
        *err = dod3::tr("the keys for the game's executable are missing");
        return false;
    }
    if (!self_decrypt(self, keys.self_keys(), elf, wrong_keys, err)) return false;
    const std::string sha = sha256_hex(elf->data(), elf->size());
    if (sha != (update_required() ? kElf101Sha256 : kEbootElfSha256)) {
        *err = dod3::trf("the executable made from EBOOT.BIN is not the expected one (SHA-256 {1})", sha);
        return false;
    }
    return true;
}

bool install(const fs::path& base, const Plan& plan,
             const std::function<bool(uint64_t, uint64_t, const std::string&)>& progress, std::string* err)
{
    std::error_code ec;
    /* the progress counts the bytes read: a package's whole file, a disc's or a folder's files */
    auto disc_read = [&] { return plan.disc.psn ? source_size(plan.disc.path) : plan.disc.bytes; };
    auto mod_read = [&](const Source& m) { return m.form == ModForm::Undub ? m.bytes : source_size(m.path); };
    uint64_t total = 0, done = 0;
    if (plan.disc.set()) total += disc_read();
    if (plan.eboot.set()) total += plan.eboot.bytes;
    if (plan.update.set()) total += source_size(plan.update.path);
    for (const Source& d : plan.dlc) total += source_size(d.path);
    for (const Source& m : plan.mods) total += mod_read(m);
    const fs::path stage = staging(base);
    /* staging is deleted only once nothing of the previous copy is in it */
    auto clean = [&](std::string* why) {
        if (!settle_old(base, why)) return false;
        fs::remove_all(stage, ec);
        return true;
    };
    auto fail = [&](const std::string& e) {
        *err = e;
        std::string why;
        if (!clean(&why)) *err = dod3::trf("{1}. Also, {2}", e, why);
        return false;
    };

    fs::create_directories(base / "game", ec);
    if (!clean(err)) return false;   /* a run that was cut short */
    if (plan.remove_mods) {
        if (!progress(0, total, dod3::tr("Removing the mods"))) return fail(dod3::tr("cancelled"));
        if (!remove_mods(base, err)) return fail(*err);
    }
    for (const std::string& id : plan.remove_ids) {
        if (!progress(0, total, dod3::tr("Removing a mod"))) return fail(dod3::tr("cancelled"));
        if (!remove_mod(base, id, err)) return fail(*err);
    }
    if ((plan.remove_mods || !plan.remove_ids.empty()) && !compose_tocs(base, err)) return fail(*err);

    /* The executable, made first (in memory) so wrong keys stop the install
     * before anything is copied; written once the update is in place. */
    std::vector<uint8_t> elf;
    const bool make = !plan.eboot.set() && !installed(base).eboot;
    if (make) {
        if (!progress(0, total, dod3::tr("Making the game's executable"))) return fail(dod3::tr("cancelled"));
        std::vector<uint8_t> self;
        bool wrong = false;
        if (!read_eboot_bin(base, plan, &self, err) || !make_elf(self, plan.keys, &elf, &wrong, err)) return fail(*err);
    }

    const fs::path final_dir = base / "game/disc";
    /* the install's own game/disc chosen as the disc: nothing to copy */
    const bool in_place = plan.disc.set() && !plan.disc.psn && source_is_path(plan.disc.path) &&
                          fs::exists(final_dir, ec) && fs::equivalent(plan.disc.path, final_dir, ec);
    if (plan.disc.set() && !in_place) {
        const fs::path part = stage / "disc", old = stage / "old";
        auto step = [&](uint64_t d, uint64_t) { return progress(done + d, total, dod3::tr("Copying the game")); };
        if (plan.disc.psn) {
            /* the PSN package, laid out as the disc */
            Pkg pkg;
            if (!pkg_open(plan.disc.path, &pkg, err) || !pkg_extract(pkg, part, step, err, psn_layout) ||
                !psn_fix_toc(part, err))
                return fail(*err);
        } else {
            Disc disc;
            if (!open_disc(plan.disc.path, &disc, err) || !copy_disc(disc, part, step, err)) return fail(*err);
        }
        /* The swap: the old copy aside, the new one in, then what the old one
         * held besides the disc back (settle_old). Nothing that may hold the
         * game data's links onto the disc is deleted on the way. */
        if (fs::exists(final_dir, ec)) {
            move_patiently(final_dir, old, ec);
            if (ec) return fail(dod3::trf("could not replace the game's files: {1}", dod3::error_text(ec)));
        }
        move_patiently(part, final_dir, ec);
        if (ec)   /* settle_old puts the old copy back */
            return fail(dod3::trf("could not move the game into place: {1}", dod3::error_text(ec)));
        if (!settle_old(base, err)) return false;
    }
    if (plan.disc.set()) {
        done += disc_read();
#ifndef PS3RECOMP_HOST_CONSOLE
        /* (a console has no links: its file layer answers for the game data's
         * two folders with the disc's, src/kernel/mods.cpp) */
        gamedata_layout(final_dir);
#endif
    }

    if (plan.eboot.set()) {
        if (!progress(done, total, dod3::tr("Copying EBOOT.ELF"))) return fail(dod3::tr("cancelled"));
        const fs::path part = stage / "EBOOT.ELF", to = base / eboot_path();
        fs::create_directories(stage, ec);
        fs::create_directories(to.parent_path(), ec);
        std::string why;
        if (!source_copy(plan.eboot.path, part, &why)) return fail(dod3::trf("could not copy EBOOT.ELF: {1}", why));
        move_patiently(part, to, ec);
        if (ec) return fail(dod3::trf("could not copy EBOOT.ELF: {1}", dod3::error_text(ec)));
        done += plan.eboot.bytes;
    }

    if (plan.update.set()) {
        Pkg pkg;
        if (!pkg_open(plan.update.path, &pkg, err)) return fail(*err);
        const fs::path part = stage / "update";
        const uint64_t start = done;
        if (!pkg_extract(
                pkg, part,
                [&](uint64_t d, uint64_t) { return progress(start + d, total, dod3::tr("Installing update 1.01")); },
                err))
            return fail(*err);
        /* the whole package, as the console installs it (EBOOT.BIN too, so
         * the executable can be made again); the old PATCH folder goes whole,
         * so a file 1.01 dropped does not linger */
        fs::create_directories(update_dir(base), ec);
        const auto marker = update_dir(base) / ".installing";
        if (ec || !write_file(marker, "1")) return fail(dod3::trf("could not write {1}", utf8(marker)));
        fs::remove_all(update_dir(base) / "USRDIR/PATCH", ec);
        if (ec) return fail(dod3::error_text(ec));
        forget_patch_mods(base);
        if (!merge_move(part, update_dir(base), err) || !compose_tocs(base, err)) return fail(*err);
        if (!fs::remove(marker, ec)) return fail(dod3::error_text(ec));
        done = start + pkg.file_size;
    }

    if (make) {
        if (!progress(done, total, dod3::tr("Writing the game's executable"))) return fail(dod3::tr("cancelled"));
        const fs::path part = stage / "EBOOT.ELF", to = base / eboot_path();
        fs::create_directories(stage, ec);
        fs::create_directories(to.parent_path(), ec);
        const bool wrote = write_file(part, elf.data(), elf.size());
        if (wrote) move_patiently(part, to, ec);
        if (!wrote || ec) return fail(dod3::trf("could not write {1}", utf8(to)));
        if (!builtin_keys().complete()) keys_save(keys_file(base), plan.keys); /* the player's, for the next time */
    }

    for (const Source& d : plan.dlc) {
        Pkg pkg;
        if (!pkg_open(d.path, &pkg, err)) return fail(*err);
        const fs::path part = stage / "dlc";
        const uint64_t start = done;
        const std::string what = dod3::trf("Installing {1}", d.name);
        if (!pkg_extract(pkg, part, [&](uint64_t x, uint64_t) { return progress(start + x, total, what); }, err))
            return fail(*err);
        /* each pack is its own folder under USRDIR/DLC; the voice pack also
         * fills USRDIR/DLC_JPV. The shared PARAM.SFO and icons are the same
         * in every pack. */
        fs::create_directories(dlc_dir(base), ec);
        const auto marker = dlc_dir(base) / fs::u8path(std::string(".installing-") + d.id);
        if (ec || !write_file(marker, "1")) return fail(dod3::trf("could not write {1}", utf8(marker)));
        if (!merge_move(part, dlc_dir(base), err)) return fail(*err);
        if (d.id == kVoicePackId && !dlc_write_jpv_lists(base / "game/disc", true))
            return fail(dod3::tr("the Japanese Voice Pack installed, but its file lists could not be written"));
        if (!fs::remove(marker, ec)) return fail(dod3::error_text(ec));
        done = start + pkg.file_size;
    }

    for (const Source& md : plan.mods) {
        const uint64_t start = done;
        const std::string what = dod3::trf("Installing {1}", dod3::tr(md.name.c_str()));
        if (!install_mod(base, md, stage, [&](uint64_t x) { return progress(start + x, total, what); }, err))
            return fail(*err);
        done = start + mod_read(md);
    }
    fs::remove_all(stage, ec);
    progress(total, total, dod3::tr("Done"));
    return true;
}

bool needs_voice_pack(const Plan& plan, const Status& have)
{
    bool undub = false, pack = have.dlc.count(kVoicePackId) != 0;
    for (const Source& m : plan.mods) undub |= m.form == ModForm::Undub;
    for (const Source& d : plan.dlc) pack |= d.id == kVoicePackId;
    return undub && !pack;
}

void plan_add(Plan& plan, const Source& s)
{
    auto replace = [&](std::vector<Source>& v) {
        std::erase_if(v, [&](const Source& o) { return o.id == s.id; });
        v.push_back(s);
    };
    switch (s.kind) {
    case SourceKind::Disc: plan.disc = s; break;
    case SourceKind::Update: plan.update = s; break;
    case SourceKind::Eboot: plan.eboot = s; break;
    case SourceKind::Dlc: replace(plan.dlc); break;
    case SourceKind::Mod: replace(plan.mods); break;
    case SourceKind::Unknown: break;
    }
}

uint64_t made_eboot_bytes() { return update_required() ? 26872424u : 26872552u; }

int install_files_cli(const fs::path& base, const std::vector<fs::path>& files, const fs::path& keys_path)
{
    Plan plan;
    {
        std::error_code ec;
        const fs::path kp = keys_path.empty() ? keys_file(base) : keys_path;
        std::string err;
        if (keys_path.empty() && builtin_keys().complete()) {
            plan.keys = builtin_keys();
        } else if ((!keys_path.empty() || fs::exists(kp, ec)) && !keys_load(kp, &plan.keys, &err)) {
            printf("%s: %s\n", utf8(kp).c_str(), err.c_str());
            return 1;
        }
    }
    for (const fs::path& f : files) {
        if (f == "--remove-mods") {
            plan.remove_mods = true;
            printf("--remove-mods: the installed mods are removed\n");
            continue;
        }
        Source s;
        std::string err;
        if (!identify(f, &s, &err)) {
            printf("%s: %s\n", utf8(f).c_str(), err.c_str());
            return 1;
        }
        printf("%s: %s\n", utf8(f).c_str(), s.name.c_str());
        if (s.kind == SourceKind::Mod)
            for (const std::string& n : mod_notes(s.about)) printf("    %s\n", n.c_str());
        plan_add(plan, s);
    }
    const Status have = installed(base);
    std::string missing;
    if (!plan.disc.set() && !have.disc)
        missing += update_required() ? " the game (the disc as an .iso or its folder, or the US PSN package),"
                                     : " the game disc (an .iso or its folder),";
    if (update_required() && !plan.update.set() && !have.update) missing += " the 1.01 update package,";
    if (plan.remove_mods && !plan.update.set() && mods_need_update(base))
        missing += " the 1.01 update package (it puts back the files a mod replaced in its folder),";
    if (needs_voice_pack(plan, have))
        missing += " the Japanese Voice Pack's package (the DLC chapters' Japanese voices go with it),";
    if (!plan.eboot.set() && !have.eboot && !plan.keys.complete()) {
        missing += " the keys for the game's executable (--keys <file> with";
        for (const KeyField& k : needed_keys()) missing += std::string(" ") + k.id;
        missing += "),";
    }
    if (!missing.empty()) {
        missing.pop_back();
        printf("still needed:%s\n", missing.c_str());
        return 1;
    }
    const uint64_t need = plan.bytes(), space = free_bytes(base);
    printf("installing %.2f GB into %s (%.1f GB free)\n", need / 1073741824.0, utf8(base).c_str(),
           space / 1073741824.0);
    if (space && need > space) {
        printf("not enough space\n");
        return 1;
    }
    int last = -1;
    std::string step, err;
    const bool ok = install(
        base, plan,
        [&](uint64_t d, uint64_t t, const std::string& what) {
            const int pct = t ? (int)(d * 100 / t) : 100;
            if (pct != last || what != step) {
                if (what != step && !step.empty()) printf("\n");
                last = pct;
                step = what;
                printf("\r%-40s %3d%%", what.c_str(), pct);
                fflush(stdout);
            }
            return true;
        },
        &err);
    printf("\n");
    if (!ok) {
        printf("install failed: %s\n", err.c_str());
        return 1;
    }
    printf("installed\n");
    return 0;
}

int prepare_cli(const fs::path& base, const std::vector<fs::path>& args)
{
    /* every line at once: a launcher reads them through a pipe */
    auto line = [](const std::string& s) {
        printf("%s\n", s.c_str());
        fflush(stdout);
    };
    auto progress_line = [&](double f, const std::string& what) {
        char num[16];
        snprintf(num, sizeof num, "%.3f", f < 0 ? 0.0 : f > 1 ? 1.0 : f);
        line(std::string("progress ") + num + " " + what);
    };
    auto failed = [&](const std::string& why) {
        line(why);
        return 1;
    };
    progress_line(0, dod3::tr("Checking your files"));

    /* the files, by the name of the argument each came in: game, update, dlc1, ... */
    struct Given {
        std::string id;
        fs::path path;
        SourceKind want;
    };
    std::vector<Given> given;
    for (const fs::path& a : args) {
        const std::string s = utf8(a);
        const size_t eq = s.find('=');
        const std::string name = s.compare(0, 2, "--") == 0 && eq != std::string::npos ? s.substr(2, eq - 2) : "";
        const std::string value = eq != std::string::npos ? s.substr(eq + 1) : "";
        SourceKind want = SourceKind::Unknown;
        if (name == "game")
            want = SourceKind::Disc;
        else if (name == "update")
            want = SourceKind::Update;
        else if (name.size() > 3 && name.compare(0, 3, "dlc") == 0 &&
                 std::all_of(name.begin() + 3, name.end(), [](char c) { return isdigit((unsigned char)c); }))
            want = SourceKind::Dlc;
        if (want == SourceKind::Unknown || value.empty()) {
            fprintf(stderr, "--prepare: %s is not an argument it takes; left out\n", s.c_str());
            continue;
        }
        given.push_back({ name, fs::u8path(value), want });
    }

    Plan plan;
    if (builtin_keys().complete()) {
        plan.keys = builtin_keys();
    } else {
        std::error_code ec;
        std::string err;
        const fs::path kp = keys_file(base);
        if (fs::exists(kp, ec) && !keys_load(kp, &plan.keys, &err)) return failed(utf8(kp) + ": " + err);
    }
    const Status have = installed(base);
    for (const Given& g : given) {
        Source s;
        std::string err;
        if (!identify(g.path, &s, &err)) {
            line("wrong-input " + g.id + " " + one_line(err, 300));
            return failed(source_name(g.path) + ": " + err);
        }
        if (s.kind != g.want) {
            const std::string why =
                g.want == SourceKind::Disc
                    ? dod3::trf("this is {1}, not the game: choose the disc (a decrypted .iso, or the folder holding "
                                "PS3_GAME) or the US PSN game package",
                                s.name)
                : g.want == SourceKind::Update ? dod3::trf("this is {1}, not the update: choose "
                                                           "UP0082-BLUS31197_00-DOD3PATCH0000000-A0101-V0101-PE.pkg",
                                                           s.name)
                                               : dod3::trf("this is {1}, not a DLC package", s.name);
            line("wrong-input " + g.id + " " + why);
            return failed(source_name(g.path) + ": " + why);
        }
        /* what is installed already stays as it is */
        const bool done = s.kind == SourceKind::Disc     ? have.disc
                          : s.kind == SourceKind::Update ? have.update && have.eboot
                                                         : have.dlc.count(s.id) != 0;
        if (done) {
            fprintf(stderr, "--prepare: %s: %s is installed already\n", utf8(g.path).c_str(), s.name.c_str());
            continue;
        }
        plan_add(plan, s);
    }
    if (!plan.disc.set() && !have.disc)
        return failed(update_required()
                          ? dod3::tr("The game is not installed yet: choose the disc (a decrypted .iso, or the "
                                     "folder holding PS3_GAME) or the US PSN game package.")
                          : dod3::tr("The game is not installed yet: choose the disc (a decrypted .iso, or the "
                                     "folder holding PS3_GAME)."));
    if (update_required() && !plan.update.set() && !have.update)
        return failed(dod3::tr("The 1.01 update is not installed yet: choose "
                               "UP0082-BLUS31197_00-DOD3PATCH0000000-A0101-V0101-PE.pkg."));
    if (!plan.eboot.set() && !have.eboot && !plan.keys.complete())
        return failed(dod3::tr("the keys for the game's executable are missing"));
    const bool nothing = !plan.disc.set() && !plan.update.set() && plan.dlc.empty();
    if (nothing && have.ready()) {
        progress_line(1, dod3::tr("Already installed"));
        return 0;
    }

    const uint64_t need = plan.bytes(), space = free_bytes(base);
    if (space && need > space)
        return failed(dod3::trf("Not enough free space: the install needs {1} GB and the drive has {2} GB.",
                                (need >> 30) + 1, space >> 30));
    /* a line each time the step changes or it gets 0.5% further */
    double shown = -1;
    std::string step, err;
    const bool ok = install(
        base, plan,
        [&](uint64_t d, uint64_t t, const std::string& what) {
            const double f = t ? (double)d / (double)t : 1.0;
            if (what != step || f - shown >= 0.005) {
                step = what;
                shown = f;
                progress_line(f, what);
            }
            return true;
        },
        &err);
    if (!ok) return failed(dod3::trf("The install failed: {1}", err));
    if (!installed(base).ready()) return failed(dod3::tr("The install finished, but the game is not ready to play."));
    progress_line(1, dod3::tr("Installed"));
    return 0;
}

}  // namespace dod3setup
