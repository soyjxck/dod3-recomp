/* The settings-menu patch, applied to the player's own SQEX03GAME.XXX.
 *
 * tools/menu_patch.py rewrites some script functions of the title's script
 * package (`--show` lists them; src/ui/settings_menu.cpp has what they do:
 * the Graphics and System pages, skip intro, the field of view, the pause
 * screen left clear behind the Graphics page) and records them in
 * src/patches/menu_patch_data.h as edits of the original functions: ranges to
 * copy from each original body and the bytes that are new. At boot this file
 * checks the player's package against the hash the EBOOT itself carries for
 * it, rebuilds the patched package (the new bodies appended, their export
 * table entries pointed at them), and writes it (with its TOC line, on 1.00)
 * to game/patch or game/patch101 -- a tree PS3_VFS_OVERLAY lays over the
 * disc. That is done once; a stamp file names the patch version it was made
 * with and the package it was made from (its size and time), so a package
 * replaced later is seen rather than hidden behind the overlay.
 *
 * A package that is not the one the patch was made from -- a mod's: fan
 * translations replace it along with the cutscene packages, some of them with
 * one made on a package this patch was already in -- gets the functions the
 * mod left as they were, and goes into the overlay like the other; the mod's
 * own changes stay (patch_mod, src/patches/script_package.cpp). If none can go
 * in, it is played as it is. Either way the package's own hash goes into the
 * EBOOT's table, as it would in a modded EBOOT. The game's own package, which
 * is wanted where the mod's has lost a function's original body, is the one
 * the setup keeps while the mod is on (game/modfiles/<mod>/orig). The stamp
 * says what came of it, with the hash, so the package is not read again at
 * every start; it names the packages it was made from and the patch's
 * version, so a change of any of them is seen.
 * The table's other files (the start-up and script packages, the COALESCED
 * files) get their own hash too when a mod has put its own in the update's
 * folder: dod3_table_hash_file, for src/kernel/mods.cpp.
 *
 * On 1.00 two copies of the package go into the overlay: the title reads its
 * packages from the game-data install (/dev_hdd0/game/BLES00000DATA/USRDIR/
 * FIOS-UNREALENGINE3/...), the TOC from the disc. On 1.01 the package is the
 * update's. The engine checks the loaded script package against a SHA-1
 * table in the EBOOT, so the patched one's hash is written into that table
 * (dod3_sha_override in main.cpp).
 *
 * DOD3_MENU_PATCH=0 leaves the menu as the title, or the mod, has it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>
#include "util.h"
#include "install/crypto.h"
#include "patches/script_package.h"
#if defined(__SWITCH__)
#include <malloc.h>   /* mallinfo: the heap in use at each step */
#endif
#if DOD3_EBOOT == 101
/* 1.01: the update's package (its PATCH folder), which its EBOOT's table
 * names; patch files have no TOC line. The overlay is game/patch101, so a
 * 1.00 build and a 1.01 build never see each other's patched package. */
#define MENU_OVERLAY "patch101"
#else
#define MENU_OVERLAY "patch"
#endif

bool dod3_sha_override(const char* name, const uint8_t sha[20]);   /* main.cpp */

namespace fs = std::filesystem;

namespace {

using dod3::utf8;
using dod3script::Bytes;
using dod3script::kPatch;

bool read_file(const fs::path& p, Bytes& out)
{
    FILE* f = dod3::open_file(p, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? (size_t)n : 0);
    const bool ok = n >= 0 && fread(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

bool write_file(const fs::path& p, const void* d, size_t n)
{
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p;
    tmp += ".partial";
    FILE* f = dod3::open_file(tmp, "wb");
    if (!f) return false;
    const bool ok = fwrite(d, 1, n, f) == n;
    if (fclose(f) != 0 || !ok) return false;
    fs::rename(tmp, p, ec);
    if (ec) {   /* the Switch's file systems rename onto no file that is there: the old one goes first */
        fs::remove(p, ec);
        fs::rename(tmp, p, ec);
    }
    return !ec;
}

/* PS3TOC.TXT: "<size> <uncompressed size> <path> 0" a line. */
bool toc_rewrite(const Bytes& in, std::string& out, uint32_t csize, uint32_t usize)
{
    std::string t(in.begin(), in.end());
    int hits = 0;
    size_t p = 0;
    while (p < t.size()) {
        size_t e = t.find('\n', p);
        if (e == std::string::npos) e = t.size();
        std::string line = t.substr(p, e - p);
        const bool cr = !line.empty() && line.back() == '\r';
        if (cr) line.pop_back();
        std::string low = line;
        for (char& c : low) c = (char)tolower((unsigned char)c);
        const char* pkg = "\\sqex03game.xxx 0";
        const char* side = "\\sqex03game.xxx.uncompressed_size 0";
        const size_t sp1 = line.find(' '), sp2 = sp1 == std::string::npos ? sp1 : line.find(' ', sp1 + 1);
        std::string repl;
        if (sp2 != std::string::npos && low.size() > strlen(pkg) &&
            !low.compare(low.size() - strlen(pkg), strlen(pkg), pkg))
            repl = std::to_string(csize) + " " + std::to_string(usize) + line.substr(sp2);
        else if (sp2 != std::string::npos && low.size() > strlen(side) &&
                 !low.compare(low.size() - strlen(side), strlen(side), side))
            repl = std::to_string(std::to_string(usize).size() + 2) + line.substr(sp1);
        if (!repl.empty()) {
            t.replace(p, line.size(), repl);
            e = p + repl.size() + (cr ? 1 : 0);
            hits++;
        }
        p = e + 1;
    }
    out = t;
    return hits == 2;
}

/* ---- the game's own package, with a mod's in its place ----
 * The setup keeps it in the mod's folder, game/modfiles/<mod>/orig (install.h);
 * mods that replaced each other's may have left more than one. */
std::vector<fs::path> kept_packages(const fs::path& root)
{
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(root.parent_path() / "modfiles", ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path p = it->path() / "orig" / "SQEX03GAME" / "COOKEDPS3" / "SQEX03GAME.XXX";
        std::error_code ec2;
        if (fs::is_regular_file(p, ec2)) out.push_back(p);
    }
    std::sort(out.begin(), out.end());
    return out;
}

/* The kept package that is the game's own, inflated into `u`. */
bool read_kept(const fs::path& root, Bytes& u)
{
    for (const fs::path& p : kept_packages(root)) {
        Bytes f;
        uint32_t bs = 0;
        if (read_file(p, f) && dod3script::inflate_full(f, u, bs) && dod3script::sha1_hex(u) == kPatch.orig)
            return true;
    }
    u.clear();
    return false;
}

/* What is made of the player's script package. */
struct Made {
    Bytes z;                /* patched and compressed again; empty: the package is played as it is */
    uint32_t usize = 0;     /* z's size, inflated */
    std::string sha;        /* of the package to be played, inflated; empty: not known */
    bool mod = false;       /* the package is not the one the patch was made from */
    bool pages = true;      /* it has this version's Settings pages */
    std::string notes;      /* of a mod's package, for the log: a line each */
};

/* On a console each step of the patch says it is done (on the Switch with the
 * heap in use): a console that ends the program here leaves no other trace. */
void step(const char* what, size_t bytes)
{
#if defined(__SWITCH__)
    const struct mallinfo mi = mallinfo();
    fprintf(stderr, "[menu]   %s: %zu bytes (heap: %zu of %zu MiB in use)\n", what, bytes, (size_t)mi.uordblks >> 20,
            (size_t)mi.arena >> 20);
#elif defined(PS3RECOMP_HOST_CONSOLE)
    fprintf(stderr, "[menu]   %s: %zu bytes\n", what, bytes);
#else
    (void)what, (void)bytes;
#endif
}

/* The player's script package at `pkg`, patched: the one the patch was made
 * from whole, a mod's as far as it goes. */
Made patched_package(const fs::path& root, const fs::path& pkg)
{
    Made m;
    Bytes f, u;
    uint32_t bs = 0;
    if (!read_file(pkg, f)) {
        fprintf(stderr, "[menu] the script package is missing: %s\n", utf8(pkg).c_str());
        return m;
    }
    step("read", f.size());
    if (!dod3script::inflate_full(f, u, bs)) {
        fprintf(stderr, "[menu] SQEX03GAME.XXX: not a compressed package\n");
        return m;
    }
    step("unpacked", u.size());
    f = Bytes();
    m.sha = dod3script::sha1_hex(u);
    step("hashed", u.size());
    if (m.sha == kPatch.orig) {
        if (!dod3script::patch_original(u)) {
            fprintf(stderr, "[menu] the patch did not apply\n");
            return m;
        }
    } else {
        m.mod = true;
        fprintf(stderr, "[menu] SQEX03GAME.XXX is not the BLUS31197 %s one (a mod's?)\n", kPatch.eboot);
        Bytes own;
        const dod3script::ModPatch r =
            dod3script::patch_mod(u, [&]() -> const Bytes* { return read_kept(root, own) ? &own : nullptr; });
        m.pages = r.pages;
        for (const std::string& n : r.notes) m.notes += n + "\n";
        if (!r.placed) return m;
    }
    step("patched", u.size());
    m.sha = dod3script::sha1_hex(u);
    m.z = dod3script::deflate_full(u, bs);
    m.usize = (uint32_t)u.size();
    step("packed", m.z.size());
    return m;
}

#if DOD3_EBOOT == 101
const fs::path k_cooked101 = fs::path("game") / "BLES00000" / "USRDIR" / "PATCH" / "SQEX03GAME" / "COOKEDPS3";

fs::path source_package(const fs::path& root) { return root / k_cooked101 / "SQEX03GAME.XXX"; }

/* the package written into the overlay, with its size beside it */
bool write_overlay(const fs::path&, const fs::path& ov, const Made& m)
{
    const std::string side = std::to_string(m.usize) + "\r\n";
    return write_file(ov / k_cooked101 / "SQEX03GAME.XXX", m.z.data(), m.z.size()) &&
           write_file(ov / k_cooked101 / "SQEX03GAME.XXX.UNCOMPRESSED_SIZE", side.data(), side.size());
}

bool generated(const fs::path& ov)
{
    std::error_code ec;
    return fs::exists(ov / k_cooked101 / "SQEX03GAME.XXX", ec);
}
#else
fs::path source_package(const fs::path& root)
{
    return root / "PS3_GAME" / "USRDIR" / "SQEX03GAME" / "COOKEDPS3" / "SQEX03GAME.XXX";
}

/* the package written into the overlay, with its size beside it and its line in the file list */
bool write_overlay(const fs::path& root, const fs::path& ov, const Made& m)
{
    const fs::path game = root / "PS3_GAME" / "USRDIR" / "SQEX03GAME";
    Bytes toc;
    if (!read_file(game / "PS3TOC.TXT", toc)) {
        fprintf(stderr, "[menu] PS3TOC.TXT is missing under %s\n", utf8(game).c_str());
        return false;
    }
    std::string toc2;
    if (!toc_rewrite(toc, toc2, (uint32_t)m.z.size(), m.usize)) {
        fprintf(stderr, "[menu] PS3TOC.TXT has no SQEX03GAME.XXX line\n");
        return false;
    }
    const std::string side = std::to_string(m.usize) + "\r\n";
    const fs::path cooked[2] = {
        ov / "PS3_GAME" / "USRDIR" / "SQEX03GAME" / "COOKEDPS3",
        ov / "game" / "BLES00000DATA" / "USRDIR" / "FIOS-UNREALENGINE3" / "SQEX03GAME" / "COOKEDPS3",
    };
    for (const fs::path& c : cooked)
        if (!write_file(c / "SQEX03GAME.XXX", m.z.data(), m.z.size()) ||
            !write_file(c / "SQEX03GAME.XXX.UNCOMPRESSED_SIZE", side.data(), side.size()))
            return false;
    return write_file(ov / "PS3_GAME" / "USRDIR" / "SQEX03GAME" / "PS3TOC.TXT", toc2.data(), toc2.size());
}

bool generated(const fs::path& ov)
{
    std::error_code ec;
    return fs::exists(ov / "PS3_GAME" / "USRDIR" / "SQEX03GAME" / "COOKEDPS3" / "SQEX03GAME.XXX", ec) &&
           fs::exists(ov / "game" / "BLES00000DATA" / "USRDIR" / "FIOS-UNREALENGINE3" / "SQEX03GAME" / "COOKEDPS3" /
                          "SQEX03GAME.XXX",
                      ec);
}
#endif

/* The EBOOT's table entry for the script package (the title checks the
 * package against it), now this hash: 40 hex digits. */
bool override_hash(const std::string& hex)
{
    std::vector<uint8_t> h;
    return dod3setup::from_hex(hex, &h) && h.size() == 20 && dod3_sha_override("sqex03game.xxx", h.data());
}

/* The player's package as the stamp names it: its size and the time it was
 * written. */
std::string source_id(const fs::path& pkg)
{
    std::error_code ec, ec2;
    const uintmax_t n = fs::file_size(pkg, ec);
    const fs::file_time_type t = fs::last_write_time(pkg, ec2);
    if (ec || ec2) return "none";
    return std::to_string(n) + ":" + std::to_string((long long)t.time_since_epoch().count());
}

/* Of a mod's package, as the stamp keeps it (from its first line's end on, a
 * line each, the notes for the log). */
struct ModStamp {
    bool in_overlay = false;   /* patched, in the overlay; else played as it is */
    bool pages = false;        /* Made::pages */
    std::string sha, notes;    /* Made::sha, Made::notes */

    std::string text() const
    {
        return std::string(in_overlay ? "patched " : "as-is ") + sha + (pages ? " pages\n" : " no-pages\n") + notes;
    }
    bool read(const std::string& s)
    {
        const size_t a = s.find(' '), b = a == std::string::npos ? a : s.find(' ', a + 1),
                     e = b == std::string::npos ? b : s.find('\n', b + 1);
        if (e == std::string::npos) return false;
        in_overlay = s.substr(0, a) == "patched";
        sha = s.substr(a + 1, b - a - 1);
        pages = s.substr(b + 1, e - b - 1) == "pages";
        notes = s.substr(e + 1);
        return sha.size() == 40;
    }
};

bool s_pages = true;   /* dod3_menu_pages */

/* The mod's package, as `s` says it is: its hash into the table, the overlay
 * laid over if it is in there. */
bool use_mod(const ModStamp& s, const fs::path& ov)
{
    s_pages = s.pages;
    if (!override_hash(s.sha)) return false;
    fprintf(stderr, "[menu] SQEX03GAME.XXX is a mod's, played %s (%s)\n",
            s.in_overlay ? "with the port's additions put into it" : "as it is", s.sha.c_str());
    for (size_t p = 0, e; p < s.notes.size() && (e = s.notes.find('\n', p)) != std::string::npos; p = e + 1)
        fprintf(stderr, "[menu]   %s\n", s.notes.substr(p, e - p).c_str());
    if (!s.in_overlay) return false;
    const std::string ovs = utf8(ov);
    dod3_setenv("PS3_VFS_OVERLAY", ovs.c_str(), 1);
    return true;
}

}  // namespace

/* Are this version's Settings pages in the script package? Not in a mod's
 * that they could not be put into: it may have an earlier version's. */
bool dod3_menu_pages() { return s_pages; }

/* A mod's file in the update's folder: if the EBOOT's table names it, the
 * table's hash for it becomes this file's, made as the title makes it -- of
 * a compressed package's contents, of any other file as it is -- so the
 * title's check passes on it. The script package aside, which
 * dod3_menu_patch_prepare sees to. False if the table has no such name or the
 * file cannot be read. */
bool dod3_table_hash_file(const fs::path& file)
{
    /* the table's other names (1.01's: mods are for that build) */
    static const char* const kNamed[] = {
        "coalesced_int.bin",
        "coalesced_fra.bin",
        "core.xxx",
        "engine.xxx",
        "gfxui.xxx",
        "ipdrv.xxx",
        "gameframework.xxx",
        "onlinesubsystempc.xxx",
        "cdevsounddriver_loc_int.xxx",
        "cdevsounddriver.xxx",
        "sqexsead.xxx",
        "startup.xxx",
        "cdevsounddriver_loc_fra.xxx",
    };
    std::string name = utf8(file.filename());
    for (char& c : name) c = (char)tolower((unsigned char)c);
    bool named = false;
    for (const char* k : kNamed) named |= name == k;
    if (!named) return false;
    Bytes f, u, h;
    uint32_t bs = 0;
    if (!read_file(file, f)) return false;
    const std::string hex = dod3script::sha1_hex(dod3script::inflate_full(f, u, bs) ? u : f);
    if (!dod3setup::from_hex(hex, &h) || h.size() != 20 || !dod3_sha_override(name.c_str(), h.data())) return false;
    fprintf(stderr, "[mods] %s is a mod's: the EBOOT's hash for it is now this file's (%s)\n", name.c_str(),
            hex.c_str());
    return true;
}

/* At boot, after the EBOOT is in guest memory and before the title runs:
 * make (once) and lay over the patched package. False leaves the title's own,
 * or the mod's. */
bool dod3_menu_patch_prepare()
{
    if (getenv("PS3_VFS_OVERLAY")) return false;   /* someone else's overlay (tools/menu_patch.py tests) */
    const fs::path root = dod3::env_path("PS3_VFS_ROOT");
    if (root.empty()) return false;
    /* beside the game tree; a console, whose game tree may be read-only, names
     * a folder of its data instead (src/os/console/setup_console.cpp) */
    const fs::path named = dod3::env_path("DOD3_MENU_OVERLAY_DIR");
    const fs::path ov = !named.empty()               ? named
                        : root.parent_path().empty() ? fs::path(MENU_OVERLAY)
                                                     : root.parent_path() / MENU_OVERLAY;
    const fs::path stamp = ov / "menu_patch.stamp";
    const fs::path pkg = source_package(root);
    /* the stamp: this patch, made from this package -- or, after it, the
     * packages kept aside, what is known of a mod's, and a ModStamp */
    const std::string want = std::string(kPatch.version) + " " + kPatch.patched + " " + source_id(pkg);
    std::string mod_want = want + " kept";
    for (const fs::path& p : kept_packages(root)) mod_want += " " + source_id(p);
    mod_want += std::string(" mod ") + kPatch.mods + " ";
    Bytes stamped;
    const std::string have = read_file(stamp, stamped) ? std::string(stamped.begin(), stamped.end()) : "";

    const char* off = getenv("DOD3_MENU_PATCH");
    if (off && !strcmp(off, "0")) {
        /* a mod's package still needs its own hash in the table: the title's check would end the game on it */
        Bytes f, u;
        uint32_t bs = 0;
        s_pages = false;
        if (have != want && read_file(pkg, f) && dod3script::inflate_full(f, u, bs)) {
            const std::string sha = dod3script::sha1_hex(u);
            if (sha != kPatch.orig && override_hash(sha))
                fprintf(stderr, "[menu] SQEX03GAME.XXX is a mod's, played as it is (%s)\n", sha.c_str());
        }
        return false;
    }

    ModStamp mod;
    if (have.starts_with(mod_want) && mod.read(have.substr(mod_want.size())) && (!mod.in_overlay || generated(ov)))
        return use_mod(mod, ov);
    if (have != want || !generated(ov)) {
        fprintf(stderr, "[menu] adding Graphics Settings to the title's Settings menu (%s)...\n", utf8(ov).c_str());
        std::error_code ec;
        fs::remove(stamp, ec);
        const Made m = patched_package(root, pkg);
        const bool written = !m.z.empty() && write_overlay(root, ov, m);
        if (m.mod) {
            mod = { written, m.pages, m.sha, m.notes };
            if (!m.z.empty() && !written) {   /* no room for it, say: as it is, and tried again next time */
                fprintf(stderr, "[menu] could not write the patched package under %s\n", utf8(ov).c_str());
                Bytes f, u;
                uint32_t bs = 0;
                if (!read_file(pkg, f) || !dod3script::inflate_full(f, u, bs)) return false;
                mod = { false, false, dod3script::sha1_hex(u), "" };
                return use_mod(mod, ov);
            }
            const std::string text = mod_want + mod.text();
            if (!write_file(stamp, text.data(), text.size())) fs::remove(stamp, ec);
            return use_mod(mod, ov);
        }
        if (!written || !write_file(stamp, want.data(), want.size())) return false;
    }
    if (!override_hash(kPatch.patched)) return false;
    const std::string ovs = utf8(ov);
    dod3_setenv("PS3_VFS_OVERLAY", ovs.c_str(), 1);
    fprintf(stderr, "[menu] Graphics Settings in the Settings menu (overlay %s)\n", ovs.c_str());
    return true;
}
