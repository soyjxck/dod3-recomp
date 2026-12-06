/* Finding the player's files in a few folders: see install/scan.h. */
#include "install/scan.h"
#include "install/device.h"   /* device_selftest */
#include "install/iso.h"
#include "install/pkg.h"
#include "install/source.h"
#include "util.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <system_error>

namespace dod3setup {

namespace {

using dod3::utf8;

const uint64_t kSmallest = 64u << 10;      /* no package or archive the installer takes is smaller */
const uint64_t kSmallestImage = 64u << 20; /* a game's disc image: not looked for in smaller files */
const size_t kMostStrangers = 24;         /* files of the own folder that are nothing the setup takes: no more are told */

struct Walk {
    const std::vector<ScanRoot>& roots;
    const std::vector<fs::path>& skip;
    ScanProgress* progress;
    ScanResult out;
    std::set<std::string> seen;   /* what was looked at already, through another root */
    size_t strangers = 0;
    std::chrono::steady_clock::time_point until;   /* when the root being looked through runs out of time */
    bool capped = false, cut = false;

    /* stop: the whole scan was cancelled, or this root has had its time */
    bool cancelled()
    {
        if (progress && progress->cancel.load()) return true;
        if (capped && !cut && std::chrono::steady_clock::now() > until) cut = true;
        return cut;
    }
    void count()
    {
        out.looked++;
        if (progress) progress->looked = out.looked;
    }

    /* one spelling of a source, to know it again */
    static std::string key(const fs::path& id) { return source_key(id); }

    bool skipped(const fs::path& dir) const
    {
        if (!source_is_path(dir)) return false;
        std::error_code ec;
        for (const fs::path& s : skip)
            if (fs::equivalent(dir, s, ec)) return true;
        return false;
    }

    /* a folder nobody keeps a game's files in: hidden ones (a drive's
     * .Trash-1000 among them), Windows' own, a file system's lost+found, and
     * a Steam library, which is thousands of other games' files */
    static bool dull(const std::string& name)
    {
        std::string low = name;
        for (char& c : low) c = (char)tolower((unsigned char)c);
        return name.empty() || name[0] == '.' || name[0] == '$' || name == "System Volume Information" ||
               name == "lost+found" || low == "steamapps";
    }

    void take(const SourceEntry& e, int root, bool always)
    {
        if (!seen.insert(key(e.id)).second) return;
        Found f = scan_one(e.id, roots[(size_t)root].label, roots[(size_t)root].own);
        f.root = root;
        if (f.src.set())
            out.found.push_back(std::move(f));
        else if (always || f.own || f.meant != SourceKind::Unknown)
            out.refused.push_back(std::move(f));
    }

    /* Is the file one of the kinds the installer reads at all: a package, a
     * .zip, an ISO 9660 image. */
    static bool candidate(const SourceEntry& e)
    {
        if (e.size < kSmallest) return false;
        std::string err;
        const std::unique_ptr<SourceReader> f = source_open(e.id, &err);
        uint8_t m[4];
        if (!f || !f->read(0, m, 4)) return false;
        const uint32_t magic = dod3_be32(m);
        if (magic == kPkgMagic || magic == 0x504B0304u) return true;
        return e.size >= kSmallestImage && is_iso9660(e.id);
    }

    /* false if the folder could not be listed at all */
    bool folder(const SourceEntry& dir, int root, int depth)
    {
        if (cancelled() || skipped(dir.id)) return true;
        count();
        std::vector<SourceEntry> kids;
        std::string err;
        if (!source_list(dir.id, &kids, &err)) return false;
        /* the folder itself: a disc (it holds PS3_GAME/PARAM.SFO), or the DLC
         * Undub (GAME/NPUB31251, or NPUB31251). Told from the names just
         * listed, so a folder that is neither costs nothing more. */
        bool disc = false, undub = false;
        for (const SourceEntry& k : kids) {
            if (!k.dir) continue;
            std::string u = k.name;
            for (char& c : u) c = (char)toupper((unsigned char)c);
            disc |= u == "PS3_GAME";
            undub |= u == "GAME" || u == "NPUB31251";
        }
        SourceEntry sfo;
        if (disc && source_find(dir.id, "PS3_GAME/PARAM.SFO", &sfo)) {
            take(dir, root, false);
            /* What is under a disc is the disc's, but a file beside its
             * folders is the player's: the update's package put in with the
             * disc's PS3_GAME, into the one folder Android's picker was
             * pointed at, say. */
            for (const SourceEntry& k : kids) {
                if (cancelled()) return true;
                if (k.dir) continue;
                count();
                if (candidate(k)) take(k, root, false);
            }
            return true;
        }
        if (!disc && undub && meant_as(dir.id) == SourceKind::Mod) {
            take(dir, root, false);
            return true;   /* what is under it is the Undub's */
        }
        const ScanRoot& r = roots[(size_t)root];
        for (const SourceEntry& k : kids) {
            if (cancelled()) return true;
            if (k.dir) {
                if (depth < r.depth && !dull(k.name)) folder(k, root, depth + 1);
                continue;
            }
            count();
            if (candidate(k))
                take(k, root, false);
            else if (r.own && k.size >= (1u << 20) && strangers < kMostStrangers) {
                /* in the port's own folder, a large file that is none of them: the player meant something by it */
                strangers++;
                take(k, root, true);
            }
        }
        return true;
    }
};

const char* kind_word(SourceKind k)
{
    switch (k) {
    case SourceKind::Disc: return "game";
    case SourceKind::Update: return "update";
    case SourceKind::Eboot: return "executable";
    case SourceKind::Dlc: return "dlc";
    case SourceKind::Mod: return "mod";
    case SourceKind::Unknown: break;
    }
    return "other";
}

}  // namespace

Found scan_one(const fs::path& id, const std::string& where, bool own)
{
    Found f;
    f.id = id;
    f.where = where;
    f.own = own;
    SourceEntry e;
    if (source_stat(id, &e)) {
        f.name = e.name;
        f.size = e.size;
    } else {
        f.name = source_name(id);
    }
    if (identify(id, &f.src, &f.err)) {
        if (e.dir) f.size = f.src.bytes;
    } else {
        f.src = Source();
        f.meant = meant_as(id);
    }
    return f;
}

ScanResult scan(const std::vector<ScanRoot>& roots, const std::vector<fs::path>& skip, ScanProgress* progress)
{
    Walk w{ roots, skip, progress, {}, {}, 0, {}, false, false };
    for (size_t i = 0; i < roots.size(); i++) {
        if (progress && progress->cancel.load()) break;
        SourceEntry e;
        if (!source_stat(roots[i].id, &e) || !e.dir) {
            w.out.unreadable.push_back((int)i);
            continue;
        }
        if (!w.seen.insert("root:" + Walk::key(e.id)).second) continue;   /* the same folder given twice */
        w.capped = roots[i].cap_ms > 0;
        w.cut = false;
        w.until = std::chrono::steady_clock::now() + std::chrono::milliseconds(roots[i].cap_ms);
        if (!w.folder(e, (int)i, 0)) w.out.unreadable.push_back((int)i);   /* there, but not to be opened */
        if (w.cut) w.out.cut_short.push_back((int)i);
    }
    return w.out;
}

namespace {

/* The scan's own checks of itself, on a made-up drive in the temporary
 * folder: files that are told by their first bytes alone, and the folders
 * that are not looked into. */
int scan_selftest()
{
    int bad = 0;
    auto check = [&](bool ok, const char* what) {
        printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
        bad += !ok;
    };
    std::error_code ec;
    const fs::path top = fs::temp_directory_path(ec) / ("dod3-scantest-" + std::to_string((unsigned long long)dod3_now_us()));
    /* a file that starts as a PS3 package does and is nothing more: the scan
     * hands it to the installer, which refuses it; in the port's own folder a
     * refused file is told about, so each one the scan looked at shows */
    auto fake_pkg = [&](const fs::path& rel) {
        fs::create_directories((top / rel).parent_path(), ec);
        if (FILE* f = dod3::open_file(top / rel, "wb")) {
            std::vector<uint8_t> d(128u << 10, 0);
            d[0] = 0x7F, d[1] = 'P', d[2] = 'K', d[3] = 'G';
            fwrite(d.data(), 1, d.size(), f);
            fclose(f);
        }
    };
    fake_pkg("here.pkg");
    fake_pkg("PS3/one down.pkg");
    fake_pkg("PS3/DLC/two down.pkg");
    fake_pkg("PS3/DLC/more/three down.pkg");
    fake_pkg("lost+found/a.pkg");
    fake_pkg(".Trash-1000/files/b.pkg");
    fake_pkg("steamapps/common/Some Game/c.pkg");
    fake_pkg("SteamApps/d.pkg");
    fake_pkg("$RECYCLE.BIN/e.pkg");
    fake_pkg("disc/beside.pkg");               /* a disc's folder (PARAM.SFO below), a package put in beside it */
    fake_pkg("disc/PS3_GAME/USRDIR/under.pkg");
    if (FILE* f = dod3::open_file(top / "disc/PS3_GAME/PARAM.SFO", "wb")) fclose(f);
    fs::create_directories(top / "empty", ec);
    const std::vector<ScanRoot> roots = { { top, "test", true, 2, 0 }, { top / "not there", "gone", false, 2, 0 } };
    const ScanResult r = scan(roots, {}, nullptr);
    std::set<std::string> names;
    for (const Found& f : r.refused) names.insert(f.name);
    check(r.found.empty(), "nothing the installer takes in a made-up tree");
    check(names.count("here.pkg") && names.count("one down.pkg") && names.count("two down.pkg"),
          "a package is told by its first bytes, down to the depth asked for");
    check(!names.count("three down.pkg"), "not below that depth");
    check(!names.count("a.pkg") && !names.count("b.pkg"), "lost+found and a drive's trash are not looked into");
    check(!names.count("c.pkg") && !names.count("d.pkg"), "a Steam library is not looked into, however it is spelt");
    check(!names.count("e.pkg"), "Windows' recycle bin is not looked into");
    check(names.count("beside.pkg") && !names.count("under.pkg"),
          "beside a disc's folders a package is looked at, under them nothing is");
    check(r.unreadable.size() == 1 && r.unreadable[0] == 1, "a root that is not there is said to be so");
    check(r.cut_short.empty(), "no root cut short without a time limit");
    /* a time limit of nothing at all: the root is cut short at its first look */
    std::vector<ScanRoot> capped = { { top, "test", true, 2, 1 } };
    ScanResult c;
    fs::create_directories(top / "pad", ec);
    for (int tries = 0; tries < 50 && c.cut_short.empty(); tries++) {   /* (1 ms may be enough for a tree this small) */
        fake_pkg("PS3/pad " + std::to_string(tries) + ".pkg");
        /* (and for a few dozen packages too, where the temporary folder is
         * in memory: a hundred more files to list each time) */
        for (int j = 0; j < 100; j++)
            if (FILE* f = dod3::open_file(top / "pad" / (std::to_string(tries) + "_" + std::to_string(j) + ".bin"), "wb"))
                fclose(f);
        c = scan(capped, {}, nullptr);
    }
    check(c.cut_short.size() == 1 && c.cut_short[0] == 0, "a root whose time runs out is cut short and said to be");
    fs::remove_all(top, ec);
    return bad;
}

}  // namespace

int scan_cli(const std::vector<fs::path>& folders)
{
    if (!folders.empty() && folders[0] == "--selftest") {
        const int bad = scan_selftest() + toc_selftest() + device_selftest();
        printf("%s\n", bad ? "selftest FAILED" : "selftest passed");
        return bad ? 1 : 0;
    }
    std::vector<ScanRoot> roots;
    int cap_ms = 0;
    for (const fs::path& f : folders) {
        const std::string a = utf8(f);
        if (a.compare(0, 9, "--cap-ms=") == 0)
            cap_ms = atoi(a.c_str() + 9);
        else
            roots.push_back({ f, a, roots.empty(), 3, 0 });
    }
    for (ScanRoot& r : roots) r.cap_ms = cap_ms;
    const auto t0 = std::chrono::steady_clock::now();
    const ScanResult r = scan(roots, {}, nullptr);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    for (int i : r.unreadable) printf("unreadable %s\n", utf8(roots[(size_t)i].id).c_str());
    for (int i : r.cut_short) printf("cut short %s (after %d ms)\n", utf8(roots[(size_t)i].id).c_str(), cap_ms);
    bool game = false, update = false;
    for (const Found& f : r.found) {
        game |= f.src.kind == SourceKind::Disc;
        update |= f.src.kind == SourceKind::Update;
        printf("found %s%s \"%s\" id=%s installs=%.2f GB file=%s%s\n", kind_word(f.src.kind),
               f.src.psn ? " (PSN package)" : "", f.src.name.c_str(), f.src.id.c_str(),
               (double)f.src.bytes / 1073741824.0, utf8(f.id).c_str(), f.own ? " [own folder]" : "");
    }
    for (const Found& f : r.refused)
        printf("refused %s file=%s%s: %s\n", kind_word(f.meant), utf8(f.id).c_str(), f.own ? " [own folder]" : "",
               f.err.c_str());
    printf("looked at %llu files and folders in %.0f ms: %zu found, %zu refused\n", (unsigned long long)r.looked, ms,
           r.found.size(), r.refused.size());
    return game && (update || !update_required()) ? 0 : 1;
}

}  // namespace dod3setup
