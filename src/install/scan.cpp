/* Finding the player's files in a few folders: see install/scan.h. */
#include "install/scan.h"
#include "install/iso.h"
#include "install/pkg.h"
#include "install/source.h"
#include "util.h"

#include <cctype>
#include <chrono>
#include <cstdio>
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

    bool cancelled() const { return progress && progress->cancel.load(); }
    void count()
    {
        out.looked++;
        if (progress) progress->looked = out.looked;
    }

    /* one spelling of a source, to know it again: a path as the file system has it */
    static std::string key(const fs::path& id)
    {
        if (!source_is_path(id)) return utf8(id);
        std::error_code ec;
        const fs::path c = fs::weakly_canonical(id, ec);
        return utf8(ec ? id : c);
    }

    bool skipped(const fs::path& dir) const
    {
        if (!source_is_path(dir)) return false;
        std::error_code ec;
        for (const fs::path& s : skip)
            if (fs::equivalent(dir, s, ec)) return true;
        return false;
    }

    /* a folder nobody keeps a game in */
    static bool dull(const std::string& name)
    {
        return name.empty() || name[0] == '.' || name[0] == '$' || name == "System Volume Information" ||
               name == "lost+found";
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

    void folder(const SourceEntry& dir, int root, int depth)
    {
        if (cancelled() || skipped(dir.id)) return;
        count();
        std::vector<SourceEntry> kids;
        std::string err;
        if (!source_list(dir.id, &kids, &err)) return;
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
        if ((disc && source_find(dir.id, "PS3_GAME/PARAM.SFO", &sfo)) ||
            (!disc && undub && meant_as(dir.id) == SourceKind::Mod)) {
            take(dir, root, false);
            return;   /* what is under a disc is the disc's */
        }
        const ScanRoot& r = roots[(size_t)root];
        for (const SourceEntry& k : kids) {
            if (cancelled()) return;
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
    Walk w{ roots, skip, progress, {}, {}, 0 };
    for (size_t i = 0; i < roots.size() && !w.cancelled(); i++) {
        SourceEntry e;
        if (!source_stat(roots[i].id, &e) || !e.dir) {
            w.out.unreadable.push_back((int)i);
            continue;
        }
        if (!w.seen.insert("root:" + Walk::key(e.id)).second) continue;   /* the same folder given twice */
        w.folder(e, (int)i, 0);
    }
    return w.out;
}

int scan_cli(const std::vector<fs::path>& folders)
{
    std::vector<ScanRoot> roots;
    for (const fs::path& f : folders) roots.push_back({ f, utf8(f), roots.empty(), 3 });
    const auto t0 = std::chrono::steady_clock::now();
    const ScanResult r = scan(roots, {}, nullptr);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    for (int i : r.unreadable) printf("unreadable %s\n", utf8(roots[(size_t)i].id).c_str());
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
