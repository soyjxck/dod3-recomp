/* The script package in memory (src/patches/script_package.h). The functions
 * and what is known of them are in menu_patch_data*.h, which
 * tools/menu_patch.py makes: a function's new body as ranges to copy from the
 * original one and the bytes that are new, and, for a mod's package, SHA-1s
 * of the original and the earlier bodies. No bytecode of the title's. */
#include "patches/script_package.h"

#include <zlib.h>
#include <string.h>
#include "install/crypto.h"
#include "util.h"
#if DOD3_EBOOT == 101
#include "patches/menu_patch_data_101.h"
#else
#include "patches/menu_patch_data.h"
#endif

namespace dod3script {

const PatchInfo kPatch = { k_menu_patch_version, k_menu_patch_mods, k_menu_patch_eboot, k_menu_patch_orig_sha1,
                           k_menu_patch_sha1 };

namespace {

const uint32_t kPackageTag = 0x9E2A83C1u;
const uint32_t kMaxPackage = 512u << 20;   /* inflated; the game's is 44 MB */

uint32_t le32(const uint8_t* p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

std::string sha1_of(const uint8_t* p, size_t n)
{
    dod3setup::Sha1 s;
    s.update(p, n);
    return s.hex();
}

/* is [at, at + n) in the package? */
bool within(const Bytes& u, size_t at, size_t n) { return at <= u.size() && n <= u.size() - at; }

/* ---- the patch's functions ------------------------------------------------- */

struct Fn {
    uint32_t exp, oldsz, newsz, nops;   /* its export (1-based), its body's sizes, the edits */
    const uint8_t* ops;
};

/* k_menu_patch_ops taken apart */
bool read_fns(std::vector<Fn>& out)
{
    const uint8_t* s = k_menu_patch_ops;
    const uint8_t* end = s + sizeof k_menu_patch_ops;
    for (unsigned k = 0; k < k_menu_patch_count; k++) {
        if (end - s < 16) return false;
        Fn f{ le32(s), le32(s + 4), le32(s + 8), le32(s + 12), s + 16 };
        s += 16;
        for (uint32_t i = 0; i < f.nops; i++) {
            if (end - s < 5) return false;
            const size_t n = *s == 0 ? 9 : 5 + (size_t)le32(s + 1);
            if ((size_t)(end - s) < n) return false;
            s += n;
        }
        out.push_back(f);
    }
    return true;
}

/* a function's new body, from the original one (f.oldsz bytes); empty if it does not come out */
Bytes new_body(const Fn& f, const uint8_t* old)
{
    Bytes body;
    body.reserve(f.newsz);
    const uint8_t* s = f.ops;
    for (uint32_t i = 0; i < f.nops; i++) {
        if (*s == 0) {
            const uint32_t a = le32(s + 1), n = le32(s + 5);
            if ((size_t)a + n > f.oldsz) return Bytes();
            body.insert(body.end(), old + a, old + a + n);
            s += 9;
        } else {
            const uint32_t n = le32(s + 1);
            body.insert(body.end(), s + 5, s + 5 + n);
            s += 5 + n;
        }
    }
    if (body.size() != f.newsz) body.clear();
    return body;
}

/* The body appended, and the export entry at `e` pointed at it. */
void place(Bytes& u, size_t e, const Bytes& body)
{
    const uint32_t at = (uint32_t)u.size();
    u.insert(u.end(), body.begin(), body.end());
    dod3_put_be32(&u[e + 32], (uint32_t)body.size());
    dod3_put_be32(&u[e + 36], at);
}

/* ---- a package's tables ------------------------------------------------------ */

/* The package's first `want` names, imports and exports (it may have more of
 * each): where each of those exports' entries is, and the SHA-1 of what the
 * numbers in a function's body mean -- the version, the names, the imports
 * and each export's class, super, outer, name and archetype, as
 * tools/menu_patch.py makes it (tables_sha1). False if the package has fewer
 * or is cut short. Summary (v860): tag, version, header size, folder name
 * (FString), package flags, name count/offset, export count/offset, import
 * count/offset, ... */
bool read_tables(const Bytes& u, const unsigned want[3], std::vector<size_t>& exps, std::string& sha)
{
    if (!within(u, 0, 16) || dod3_be32(&u[0]) != kPackageTag) return false;
    /* an FString's length in bytes, its count included */
    auto fstring = [&](size_t p, size_t* n) {
        if (!within(u, p, 4)) return false;
        const int64_t c = (int32_t)dod3_be32(&u[p]);
        *n = 4 + (size_t)(c >= 0 ? c : -2 * c);
        return within(u, p, *n);
    };
    size_t p = 12, n = 0;
    if (!fstring(p, &n)) return false;
    p += n + 4;   /* the folder name, the package flags */
    if (!within(u, p, 24)) return false;
    const uint32_t names = dod3_be32(&u[p]), exports = dod3_be32(&u[p + 8]), imports = dod3_be32(&u[p + 16]);
    const size_t name_at = dod3_be32(&u[p + 4]), exp_at = dod3_be32(&u[p + 12]), imp_at = dod3_be32(&u[p + 20]);
    if (names < want[0] || imports < want[1] || exports < want[2]) return false;

    dod3setup::Sha1 h;
    h.update(&u[4], 4);
    p = name_at;
    for (unsigned i = 0; i < want[0]; i++) {
        if (!fstring(p, &n)) return false;
        h.update(&u[p], n);
        p += n + 8;   /* the name's flags */
    }
    if (!within(u, imp_at, 28 * (size_t)want[1])) return false;
    h.update(&u[imp_at], 28 * (size_t)want[1]);
    p = exp_at;
    exps.clear();
    exps.reserve(want[2]);
    for (unsigned i = 0; i < want[2]; i++) {
        /* class, super, outer, name (2), archetype, object flags (8), size,
         * offset, export flags, net-object counts (n + array), guid, package flags */
        if (!within(u, p, 48)) return false;
        h.update(&u[p], 24);
        exps.push_back(p);
        p += 48 + 4 * (size_t)dod3_be32(&u[p + 44]) + 16 + 4;
    }
    sha = h.hex();
    return true;
}

/* An export's body: false if it is not in the package. */
bool body_of(const Bytes& u, size_t e, size_t* at, size_t* n)
{
    *n = dod3_be32(&u[e + 32]);
    *at = dod3_be32(&u[e + 36]);
    return within(u, *at, *n);
}

/* SHA-1 of every property and struct, as tools/menu_patch.py makes it (props_sha1). */
bool props_sha1(const Bytes& u, const std::vector<size_t>& exps, std::string& sha)
{
    dod3setup::Sha1 h;
    for (const size_t e : exps) {
        const int cls = (int32_t)dod3_be32(&u[e]);
        bool prop = false;
        for (int k : k_menu_patch_props) prop |= cls == k;
        if (!prop) continue;
        size_t at, n;
        if (!body_of(u, e, &at, &n)) return false;
        h.update(&u[e + 32], 4);
        h.update(u.data() + at, n);
    }
    sha = h.hex();
    return true;
}

}  // namespace

std::string sha1_hex(const Bytes& d) { return sha1_of(d.data(), d.size()); }

/* Tag, block size, total compressed and uncompressed sizes, a (compressed,
 * uncompressed) pair a block, the blocks. */
bool inflate_full(const Bytes& f, Bytes& u, uint32_t& bs)
{
    if (f.size() < 16 || dod3_be32(&f[0]) != kPackageTag) return false;
    bs = dod3_be32(&f[4]);
    const uint32_t usz = dod3_be32(&f[12]);
    if (!bs || !usz || usz > kMaxPackage) return false;
    const size_t nb = ((size_t)usz + bs - 1) / bs;
    if ((f.size() - 16) / 8 < nb) return false;
    u.resize(usz);
    size_t src = 16 + 8 * nb, dst = 0;
    for (size_t i = 0; i < nb; i++) {
        const uint32_t c = dod3_be32(&f[16 + 8 * i]), b = dod3_be32(&f[20 + 8 * i]);
        if (!c || !b || !within(f, src, c) || !within(u, dst, b)) return false;
        uLongf out = b;
        if (uncompress(&u[dst], &out, &f[src], c) != Z_OK || out != b) return false;
        src += c;
        dst += b;
    }
    return dst == usz;
}

Bytes deflate_full(const Bytes& u, uint32_t bs)
{
    if (bs < 0x1000 || bs > 0x1000000) bs = 0x10000;   /* the cooker's */
    const size_t nb = (u.size() + bs - 1) / bs;
    Bytes out(16 + 8 * nb);
    dod3_put_be32(&out[0], kPackageTag);
    dod3_put_be32(&out[4], bs);
    dod3_put_be32(&out[12], (uint32_t)u.size());
    uint32_t total = 0;
    Bytes tmp(compressBound(bs));
    for (size_t i = 0; i < nb; i++) {
        const size_t off = i * bs, b = u.size() - off < bs ? u.size() - off : bs;
        uLongf c = (uLongf)tmp.size();
        compress2(tmp.data(), &c, &u[off], (uLong)b, Z_BEST_SPEED);
        dod3_put_be32(&out[16 + 8 * i], (uint32_t)c);
        dod3_put_be32(&out[20 + 8 * i], (uint32_t)b);
        out.insert(out.end(), tmp.begin(), tmp.begin() + c);
        total += (uint32_t)c;
    }
    dod3_put_be32(&out[8], total);
    return out;
}

bool patch_original(Bytes& u)
{
    std::vector<Fn> fns;
    std::vector<size_t> exps;
    std::string sha;
    if (!read_fns(fns) || !read_tables(u, k_menu_patch_tables, exps, sha)) return false;
    for (const Fn& f : fns) {
        size_t at, n;
        if (!f.exp || f.exp > exps.size() || !body_of(u, exps[f.exp - 1], &at, &n) || n != f.oldsz) return false;
        const Bytes body = new_body(f, &u[at]);
        if (body.empty()) return false;
        place(u, exps[f.exp - 1], body);
    }
    return u.size() == k_menu_patch_size && sha1_hex(u) == k_menu_patch_sha1;
}

ModPatch patch_mod(Bytes& u, const std::function<const Bytes*()>& original)
{
    ModPatch r;
    std::vector<Fn> fns;
    std::vector<size_t> exps;
    std::string sha;
    const size_t count = sizeof k_menu_patch_fns / sizeof *k_menu_patch_fns;
    const size_t ngroups = sizeof k_menu_patch_groups / sizeof *k_menu_patch_groups;
    if (!read_fns(fns) || fns.size() != count) return r;
    if (!read_tables(u, k_menu_patch_tables, exps, sha) || sha != k_menu_patch_tables_sha1) {
        r.notes.push_back("nothing of the port's is put into it: its names, imports or exports are not the original's");
        return r;
    }
    if (!props_sha1(u, exps, sha) || sha != k_menu_patch_props_sha1) {
        r.notes.push_back("nothing of the port's is put into it: its properties or structs are not the original's");
        return r;
    }

    /* what the mod has of each function */
    struct Have {
        enum { There, Ready, Not } is = Not;   /* this version's; its new body is made; neither */
        const char* why = "is the mod's own";
        Bytes body;
    };
    std::vector<Have> have(count);
    const Bytes* kept = nullptr;
    bool asked = false;
    for (size_t k = 0; k < count; k++) {
        const Fn& f = fns[k];
        const auto& know = k_menu_patch_fns[k];
        Have& h = have[k];
        size_t at, n;
        if (!f.exp || f.exp > exps.size() || !body_of(u, exps[f.exp - 1], &at, &n)) continue;
        const std::string is = sha1_of(u.data() + at, n);
        if (is == know.now) {
            h.is = Have::There;
            continue;
        }
        const uint8_t* old = nullptr;   /* the original body */
        if (is == know.orig) {
            old = u.data() + at;
        } else {
            bool past = false;
            for (const auto& p : k_menu_patch_past) past |= (size_t)p.fn == k && is == p.sha1;
            if (!past) continue;
            auto in = [&](const Bytes& d) {
                return within(d, know.at, f.oldsz) && sha1_of(d.data() + know.at, f.oldsz) == know.orig
                           ? d.data() + know.at
                           : nullptr;
            };
            old = in(u);
            if (!old) {
                if (!asked) kept = original ? original() : nullptr;
                asked = true;
                if (kept) old = in(*kept);
            }
            h.why = "is an earlier version's, and the original is not there to make it from";
        }
        if (!old) continue;
        h.body = new_body(f, old);
        if (!h.body.empty() && sha1_hex(h.body) == know.now)
            h.is = Have::Ready;
        else
            h.why = "did not come out";
    }

    /* which groups go in: a whole one only if all of it does, and one that
     * needs another only if that one does (which comes before it) */
    std::vector<bool> all(ngroups, true), go(ngroups);
    std::vector<size_t> first(ngroups, count);   /* a group's first function that does not */
    for (size_t k = 0; k < count; k++)
        if (have[k].is == Have::Not) {
            const size_t g = (size_t)k_menu_patch_fns[k].group;
            all[g] = false;
            if (first[g] == count) first[g] = k;
        }
    for (size_t g = 0; g < ngroups; g++) {
        const int needs = k_menu_patch_groups[g].needs;
        go[g] = (all[g] || !k_menu_patch_groups[g].whole) && (needs < 0 || (go[needs] && all[needs]));
    }
    r.pages = go[k_menu_patch_menu_group];

    unsigned there = 0;
    for (size_t k = 0; k < count; k++) {
        there += have[k].is == Have::There;
        if (have[k].is != Have::Ready || !go[k_menu_patch_fns[k].group]) continue;
        place(u, exps[fns[k].exp - 1], have[k].body);
        r.placed++;
    }
    r.notes.push_back(std::to_string(r.placed) + " of the port's " + std::to_string(count) +
                      " functions put into it, " + std::to_string(there) + " there already");
    for (size_t g = 0; g < ngroups; g++) {
        const std::string what = k_menu_patch_groups[g].what;
        if (go[g] && all[g]) continue;
        if (!all[g] && k_menu_patch_groups[g].whole) {
            const size_t k = first[g];
            r.notes.push_back("as the mod has it: " + what + " (" + k_menu_patch_fns[k].name + " " + have[k].why + ")");
        } else if (!go[g]) {
            r.notes.push_back("as the mod has it: " + what + " (needs " +
                              k_menu_patch_groups[k_menu_patch_groups[g].needs].what + ")");
        } else {
            for (size_t k = first[g]; k < count; k++)
                if ((size_t)k_menu_patch_fns[k].group == g && have[k].is == Have::Not)
                    r.notes.push_back("as the mod has it: " + std::string(k_menu_patch_fns[k].name) + ", " + what +
                                      " (" + have[k].why + ")");
        }
    }
    return r;
}

}  // namespace dod3script
