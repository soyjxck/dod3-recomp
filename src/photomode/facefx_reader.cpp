/*
 * The photo mode's face poses, read from the game's own files
 * (facefx_reader.h). What the files hold, as far as this reader needs it:
 *
 * The package. PL_ALL_SF.XXX (PS3_GAME/USRDIR/SQEX03GAME/COOKEDPS3) is a UE3
 * package as the PS3 cook writes them: version 860, big-endian, compressed in
 * zlib chunks. Its first export is the FaceFXAsset PL_00_demo_FaceFX_Asset.
 * Some sixty cutscene packages carry the same asset byte for byte; this one
 * is small and has the asset inside its first compressed chunk, so that one
 * chunk is all that is inflated. The package summary gives where the name,
 * import and export tables are, and the chunks (uncompressed offset and
 * size, compressed offset and size); the bytes before the first chunk are
 * stored as they are. A chunk is a tag, a block size, its compressed and
 * uncompressed sizes, a (compressed, uncompressed) size pair per block, then
 * the blocks, each one zlib stream.
 *
 * The export. A net index, the tagged properties up to "None" (it has none),
 * then RawFaceFXActorBytes as a byte array (a count, the bytes): FaceFX's own
 * data, its "archive". An empty RawFaceFXSessionBytes follows.
 *
 * The FaceFX archive (FaceFX 1.7, SDK version 1740), big-endian. A string is
 * a 32-bit length and the bytes, with no terminator; every name after the
 * name table is an index into it.
 *   "FACB", the SDK version, a word, two strings (licensee, project), the
 *     licensee version, a 16-bit word.
 *   The class table, a hash table written as its used buckets: a count, then
 *     per bucket its index and its entries (a count; per class its name and
 *     16-bit version). A class's version says how it is written; this reader
 *     knows FxActor 3, FxMasterBoneList 2, FxCompiledFaceGraph 0, FxBone 0
 *     and FxName 1, and reads nothing else.
 *   The name table: a count, the strings.
 *   The actor: its name and a word (0).
 *   The master bone list: a count; per bone its rest pose (an FxBone: name,
 *     position xyz, rotation wxyz, scale xyz), the rest rotation's inverse,
 *     the bone's index in the skeleton the asset was made with, a weight, and
 *     its links: a count; per link a face graph node and the bone as that
 *     node's pose has it (an FxBone again: name, position as an offset from
 *     the rest position, the whole rotation, scale as an offset).
 *   The compiled face graph: a node count; per node its type (4 a bone pose,
 *     0 a combiner), name, four floats (its ranges), a word (0), its inputs
 *     (a count; per input the source node, the link function and its
 *     parameters: a count and the floats) and a word (0).
 *   The animation groups, the phoneme map and the rest, which are not read.
 *
 * A pose's entries. Each bone with a link to the pose's node gives one, in
 * the bone list's order. The engine's y axis points the other way from
 * FaceFX's: an offset (x, y, z) is (x, -y, z) in the engine, and a FaceFX
 * rotation (w, x, y, z) is the engine's quaternion (x, -y, z, w). The
 * entry's translation is the link's offset, converted so. Its rotation is the
 * turn that takes the rest rotation to the link's rotation, applied in front
 * of the rest rotation (posed * inverse(rest)), as an axis times an angle. A
 * turn under a micro-radian counts as none: it is rounding left in the file.
 *
 * Zero's right lashes and lids (R_ bones) have no links at all. So in a pose
 * that moves the right side of the face, each of them takes its left twin's
 * move, mirrored, as the entry right after the twin's. A mirrored request
 * gives every entry to the twin instead. Mirrored, a move (dx, dy, dz),
 * (rx, ry, rz) becomes (-dx, dy, dz), (rx, -ry, -rz).
 */
#include "photomode/facefx_reader.h"

#include <zlib.h>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>

namespace dod3photo {

namespace {

namespace fs = std::filesystem;

const char kPackageName[] = "PL_ALL_SF.XXX";
const char kAssetName[] = "PL_00_demo_FaceFX_Asset";
const char kAssetClass[] = "FaceFXAsset";
const uint32_t kPackageTag = 0x9E2A83C1u;
const uint32_t kPackageVersion = 860;
const uint32_t kFaceFxSdk = 1740;
const double kNoTurn = 1e-6;   /* radians */

/* Limits on what a file may claim, so a damaged one cannot ask for much. */
const uint64_t kMaxChunkBytes = 64u << 20;
const uint32_t kMaxCount = 1u << 20;
const uint32_t kMaxString = 4096;

/* Reads big-endian values from [p, p + n). A read past the end sets `bad`
 * and gives 0, and so does every read after it. */
struct Cursor {
    const uint8_t* p;
    size_t n;
    size_t at;
    bool bad = false;

    Cursor(const uint8_t* data, size_t size, size_t from = 0) : p(data), n(size), at(from)
    {
        if (at > n) {
            at = n;
            bad = true;
        }
    }
    bool skip(size_t k)
    {
        if (bad || k > n - at) {
            bad = true;
            return false;
        }
        at += k;
        return true;
    }
    uint32_t u32()
    {
        if (!skip(4)) return 0;
        const uint8_t* b = p + at - 4;
        return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    }
    uint16_t u16()
    {
        if (!skip(2)) return 0;
        const uint8_t* b = p + at - 2;
        return (uint16_t)(b[0] << 8 | b[1]);
    }
    float f32()
    {
        const uint32_t w = u32();
        float f;
        memcpy(&f, &w, 4);
        return f;
    }
    /* A FaceFX string: a length, then the bytes. */
    std::string fx_string()
    {
        const uint32_t len = u32();
        if (len > kMaxString) bad = true;
        if (!skip(len)) return {};
        return std::string((const char*)p + at - len, len);
    }
    /* A UE3 FString: a length that counts the terminator, negative for UTF-16
     * (of which only ASCII is kept; anything else becomes '?'). */
    std::string ue_string()
    {
        const int32_t len = (int32_t)u32();
        const uint32_t chars = len >= 0 ? (uint32_t)len : 0u - (uint32_t)len;
        if (chars > kMaxString) bad = true;
        const size_t bytes = len >= 0 ? chars : (size_t)chars * 2;
        if (!skip(bytes)) return {};
        const uint8_t* s = p + at - bytes;
        std::string out;
        for (uint32_t i = 0; i < chars; i++) {
            if (len >= 0)
                out.push_back((char)s[i]);
            else
                out.push_back(s[i * 2] == 0 && s[i * 2 + 1] < 0x80 ? (char)s[i * 2 + 1] : '?');
        }
        while (!out.empty() && out.back() == '\0') out.pop_back();
        return out;
    }
};

std::string format(const char* fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    return buf;
}

bool fail(std::string* why, std::string what)
{
    if (why) *why = std::move(what);
    return false;
}

/* A UE3 package file, read as needed: the uncompressed bytes asked for come
 * from the stored start of the file or from the chunks that hold them, each
 * chunk inflated once. */
class Package {
public:
    uint32_t header_size = 0;
    uint32_t name_n = 0, name_off = 0, export_n = 0, export_off = 0, import_n = 0, import_off = 0;

    bool open(const fs::path& path, std::string* why)
    {
        f_.open(path, std::ios::binary);
        if (!f_) return fail(why, "cannot be opened");
        f_.seekg(0, std::ios::end);
        const std::streamoff end = f_.tellg();
        if (end < 0) return fail(why, "cannot be read");
        file_size_ = (uint64_t)end;
        std::vector<uint8_t> head((size_t)std::min<uint64_t>(file_size_, 64u << 10));
        if (!read_file(0, head.size(), head.data())) return fail(why, "cannot be read");

        Cursor c(head.data(), head.size());
        if (c.u32() != kPackageTag) return fail(why, "is not a UE3 package");
        const uint32_t version = c.u32() & 0xFFFFu;
        if (version != kPackageVersion)
            return fail(why, format("is a version %u package, not %u", version, kPackageVersion));
        header_size = c.u32();
        c.ue_string();   /* folder name */
        c.u32();         /* package flags */
        name_n = c.u32();
        name_off = c.u32();
        export_n = c.u32();
        export_off = c.u32();
        import_n = c.u32();
        import_off = c.u32();
        c.u32();      /* depends offset */
        c.skip(16);   /* import/export GUIDs offset and counts, thumbnail table offset */
        c.skip(16);   /* GUID */
        const uint32_t generations = c.u32();
        if (generations > kMaxCount) c.bad = true;
        c.skip((size_t)generations * 12);
        c.skip(8);   /* engine and cooker versions */
        const uint32_t compression = c.u32();
        const uint32_t n_chunks = c.u32();
        if (n_chunks > 4096) c.bad = true;
        for (uint32_t i = 0; i < n_chunks && !c.bad; i++) {
            Chunk k;
            k.uoff = c.u32();
            k.usz = c.u32();
            k.coff = c.u32();
            k.csz = c.u32();
            if (k.usz > kMaxChunkBytes || k.coff + k.csz > file_size_) return fail(why, "has a damaged chunk table");
            chunks_.push_back(std::move(k));
        }
        if (c.bad) return fail(why, "has a damaged summary");
        if (!chunks_.empty() && compression != 1) return fail(why, "is compressed with something other than zlib");
        raw_end_ = file_size_;
        for (const Chunk& k : chunks_) raw_end_ = std::min(raw_end_, k.uoff);
        return true;
    }

    /* `len` bytes at `off` of the uncompressed package. */
    bool get(uint64_t off, uint64_t len, std::vector<uint8_t>* out, std::string* why)
    {
        if (len > (256u << 20)) return fail(why, "asks for too much");
        out->resize((size_t)len);
        uint64_t done = 0;
        while (done < len) {
            const uint64_t at = off + done;
            if (at < raw_end_) {
                const uint64_t k = std::min(len - done, raw_end_ - at);
                if (!read_file(at, k, out->data() + done)) return fail(why, "cannot be read");
                done += k;
                continue;
            }
            Chunk* c = nullptr;
            for (Chunk& k : chunks_)
                if (at >= k.uoff && at < k.uoff + k.usz) c = &k;
            if (!c) return fail(why, "is shorter than its tables say");
            if (!c->loaded && !inflate(*c, why)) return false;
            const uint64_t from = at - c->uoff;
            const uint64_t k = std::min(len - done, c->usz - from);
            memcpy(out->data() + done, c->data.data() + from, (size_t)k);
            done += k;
        }
        return true;
    }

private:
    struct Chunk {
        uint64_t uoff = 0, usz = 0, coff = 0, csz = 0;
        std::vector<uint8_t> data;
        bool loaded = false;
    };
    std::ifstream f_;
    uint64_t file_size_ = 0;
    uint64_t raw_end_ = 0;   /* [0, raw_end_) is stored as it is */
    std::vector<Chunk> chunks_;

    bool read_file(uint64_t off, uint64_t len, uint8_t* dst)
    {
        if (off > file_size_ || len > file_size_ - off) return false;
        f_.clear();
        f_.seekg((std::streamoff)off);
        f_.read((char*)dst, (std::streamsize)len);
        return (uint64_t)f_.gcount() == len;
    }

    bool inflate(Chunk& k, std::string* why)
    {
        std::vector<uint8_t> raw((size_t)k.csz);
        if (k.csz < 16 || !read_file(k.coff, k.csz, raw.data())) return fail(why, "has a chunk it cannot read");
        Cursor c(raw.data(), raw.size());
        const uint32_t tag = c.u32(), block = c.u32();
        c.u32();   /* compressed size */
        const uint32_t usz = c.u32();
        if (tag != kPackageTag || block == 0 || usz != k.usz) return fail(why, "has a damaged chunk");
        const uint32_t n_blocks = (uint32_t)((usz + (uint64_t)block - 1) / block);
        std::vector<uint32_t> sizes((size_t)n_blocks * 2);
        for (uint32_t& s : sizes) s = c.u32();
        if (c.bad) return fail(why, "has a damaged chunk");
        k.data.resize((size_t)usz);
        size_t in = c.at, out = 0;
        for (uint32_t b = 0; b < n_blocks; b++) {
            const uint32_t cb = sizes[b * 2], ub = sizes[b * 2 + 1];
            if (cb > raw.size() - in || ub > usz - out) return fail(why, "has a damaged chunk");
            uLongf got = ub;
            if (uncompress(k.data.data() + out, &got, raw.data() + in, cb) != Z_OK || got != ub)
                return fail(why, "has a chunk that does not inflate");
            in += cb;
            out += ub;
        }
        if (out != usz) return fail(why, "has a damaged chunk");
        k.loaded = true;
        return true;
    }
};

/* The engine's quaternion for a FaceFX rotation (w, x, y, z). */
struct Quat {
    double x, y, z, w;
};
Quat engine_quat(const float r[4]) { return { r[1], -(double)r[2], r[3], r[0] }; }

/* a * b, written as vector and scalar parts, so that a rotation times its own
 * inverse gives a vector part of exactly zero. */
Quat mul(const Quat& a, const Quat& b)
{
    const double cx = a.y * b.z - a.z * b.y;
    const double cy = a.z * b.x - a.x * b.z;
    const double cz = a.x * b.y - a.y * b.x;
    return { a.w * b.x + b.w * a.x + cx, a.w * b.y + b.w * a.y + cy, a.w * b.z + b.w * a.z + cz,
             a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
}

/* The turn from rotation `rest` to `posed`, applied in front of `rest`, as an
 * axis times an angle in radians. */
void turn(const float rest[4], const float posed[4], float rv[3])
{
    const Quat r = engine_quat(rest);
    Quat q = mul(engine_quat(posed), Quat{ -r.x, -r.y, -r.z, r.w });
    if (q.w < 0) q = { -q.x, -q.y, -q.z, -q.w };
    const double s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    const double angle = 2 * std::atan2(s, q.w);
    if (angle <= kNoTurn) {
        rv[0] = rv[1] = rv[2] = 0.0f;
        return;
    }
    const double k = angle / s;
    rv[0] = (float)(q.x * k);
    rv[1] = (float)(q.y * k);
    rv[2] = (float)(q.z * k);
}

/* A move given to the bone on the other side of the face. */
void mirror(FaceFxBoneDelta* d, int bone)
{
    d->bone = (uint8_t)bone;
    d->dp[0] = -d->dp[0];
    d->rv[1] = -d->rv[1];
    d->rv[2] = -d->rv[2];
}

/* 'L' or 'R' for a bone named "L_..." or "R_...", else 0. */
char side(const std::string& name)
{ return name.size() > 2 && name[1] == '_' && (name[0] == 'L' || name[0] == 'R') ? name[0] : 0; }

/* The bone of the same name on the other side ("L_X" <-> "R_X"), or -1. */
int twin_of(const std::vector<std::string>& names, size_t bone)
{
    const char s = side(names[bone]);
    if (!s) return -1;
    const std::string other = (s == 'L' ? "R" : "L") + names[bone].substr(1);
    for (size_t i = 0; i < names.size(); i++)
        if (names[i] == other) return (int)i;
    return -1;
}

}  // namespace

bool facefx_read_archive(const fs::path& package, std::vector<uint8_t>* archive, FaceFxSource* source, std::string* why)
{
    archive->clear();
    *source = FaceFxSource{};
    Package pkg;
    if (!pkg.open(package, why)) return false;
    if (pkg.header_size > (64u << 20) || pkg.name_n > kMaxCount || pkg.import_n > kMaxCount || pkg.export_n > kMaxCount)
        return fail(why, "has a damaged summary");
    std::vector<uint8_t> hdr;
    if (!pkg.get(0, pkg.header_size, &hdr, why)) return false;

    std::vector<std::string> names(pkg.name_n);
    Cursor c(hdr.data(), hdr.size(), pkg.name_off);
    for (std::string& n : names) {
        n = c.ue_string();
        c.skip(8);   /* flags */
    }
    if (c.bad) return fail(why, "has a damaged name table");
    auto name = [&](uint32_t i) -> const std::string& {
        static const std::string none;
        return i < names.size() ? names[i] : none;
    };
    std::vector<uint32_t> import_names(pkg.import_n);
    c = Cursor(hdr.data(), hdr.size(), pkg.import_off);
    for (uint32_t& n : import_names) {
        c.skip(16 + 4);   /* class package, class name, outer */
        n = c.u32();
        c.skip(4);   /* name number */
    }
    if (c.bad) return fail(why, "has a damaged import table");

    c = Cursor(hdr.data(), hdr.size(), pkg.export_off);
    std::string last_why = std::string("has no ") + kAssetName;
    for (uint32_t i = 0; i < pkg.export_n; i++) {
        const int32_t cls = (int32_t)c.u32();
        c.skip(8);   /* super, outer */
        const uint32_t obj_name = c.u32(), obj_number = c.u32();
        c.skip(4 + 8);   /* archetype, object flags */
        const int32_t size = (int32_t)c.u32(), off = (int32_t)c.u32();
        c.skip(4);   /* export flags */
        const uint32_t net_objects = c.u32();
        if (net_objects > kMaxCount) c.bad = true;
        c.skip((size_t)net_objects * 4 + 16 + 4);   /* net object counts, package GUID, package flags */
        if (c.bad) return fail(why, "has a damaged export table");

        const int64_t imp = -(int64_t)cls - 1;
        if (cls >= 0 || imp >= (int64_t)import_names.size() || name(import_names[(size_t)imp]) != kAssetClass ||
            name(obj_name) != kAssetName || obj_number != 0)
            continue;
        std::vector<uint8_t> exp;
        std::string w;
        if (size <= 0 || off <= 0 || !pkg.get((uint64_t)off, (uint64_t)size, &exp, &w)) {
            last_why = w.empty() ? std::string("has an empty ") + kAssetName : w;
            continue;
        }
        /* the net index, the tagged properties up to "None", then the FaceFX data */
        Cursor e(exp.data(), exp.size());
        e.skip(4);
        for (int guard = 0; guard < 256 && !e.bad; guard++) {
            const uint32_t prop = e.u32();
            e.skip(4);
            if (name(prop) == "None") break;
            const std::string& type = name(e.u32());
            e.skip(4);
            const uint32_t prop_size = e.u32();
            e.skip(4);   /* array index */
            if (type == "StructProperty" || type == "ByteProperty") e.skip(8);   /* struct or enum name */
            e.skip(type == "BoolProperty" ? 1 : prop_size);
        }
        const uint32_t count = e.u32();
        if (e.bad || count > e.n - e.at) {
            last_why = std::string("has a damaged ") + kAssetName;
            continue;
        }
        archive->assign(exp.begin() + (ptrdiff_t)e.at, exp.begin() + (ptrdiff_t)(e.at + count));
        source->package = package;
        source->export_index = (int)i + 1;
        source->export_offset = (uint64_t)off;
        source->export_size = (uint32_t)size;
        source->archive_offset = (uint32_t)e.at;
        source->archive_size = count;
        return true;
    }
    return fail(why, last_why);
}

bool facefx_parse_poses(const uint8_t* data, size_t size, const FaceFxPoseRequest* req, int n_req, FaceFxPoses* out,
                        std::string* why)
{
    *out = FaceFxPoses{};
    auto bad = [&](std::string what) {
        *out = FaceFxPoses{};
        return fail(why, std::move(what));
    };
    if (!data || size < 4 || memcmp(data, "FACB", 4) != 0) return bad("has no big-endian FaceFX data");
    Cursor c(data, size, 4);
    const uint32_t sdk = c.u32();
    if (sdk != kFaceFxSdk) return bad(format("has FaceFX data of SDK version %u, not %u", sdk, kFaceFxSdk));
    c.skip(4);
    c.fx_string();   /* licensee */
    c.fx_string();   /* project */
    c.skip(4 + 2);   /* licensee version, a 16-bit word */

    struct Layout {
        const char* cls;
        uint16_t version;
        bool seen;
    } layout[] = { { "FxActor", 3, false },
                   { "FxMasterBoneList", 2, false },
                   { "FxCompiledFaceGraph", 0, false },
                   { "FxBone", 0, false },
                   { "FxName", 1, false } };
    const uint32_t buckets = c.u32();
    if (buckets > 4096) c.bad = true;
    for (uint32_t b = 0; b < buckets && !c.bad; b++) {
        c.skip(4);   /* bucket */
        const uint32_t n = c.u32();
        if (n > 4096) c.bad = true;
        for (uint32_t i = 0; i < n && !c.bad; i++) {
            const std::string cls = c.fx_string();
            const uint16_t version = c.u16();
            for (Layout& l : layout)
                if (cls == l.cls) l.seen = l.version == version;
        }
    }
    for (const Layout& l : layout)
        if (!l.seen) return bad(format("has FaceFX data whose %s is not the version this reader knows", l.cls));

    const uint32_t n_names = c.u32();
    if (n_names > 65536) return bad("has a damaged FaceFX name table");
    std::vector<std::string> names(n_names);
    for (std::string& n : names) n = c.fx_string();
    const uint32_t actor_name = c.u32();
    if (c.u32() != 0 || actor_name >= n_names) return bad("has a FaceFX actor this reader does not know");

    struct Link {
        uint32_t node;
        float pos[3];
        float rot[4];
    };
    struct Bone {
        uint32_t name;
        float rot[4];
        std::vector<Link> links;
    };
    out->source.bones_offset = (uint32_t)c.at;
    const uint32_t n_bones = c.u32();
    if (n_bones == 0 || n_bones > (uint32_t)kFaceFxMaxBones)
        return bad(format("has a FaceFX face of %u bones (this reader takes 1 to %d)", n_bones, kFaceFxMaxBones));
    std::vector<Bone> bones(n_bones);
    for (Bone& b : bones) {
        b.name = c.u32();
        c.skip(12);   /* rest position */
        for (float& v : b.rot) v = c.f32();
        c.skip(12 + 16 + 4 + 4);   /* scale, inverse rotation, skeleton index, weight */
        const uint32_t n_links = c.u32();
        if (n_links > 65536 || b.name >= n_names) c.bad = true;
        if (c.bad) return bad("has a damaged FaceFX bone list");
        b.links.resize(n_links);
        for (Link& l : b.links) {
            l.node = c.u32();
            if (c.u32() != b.name) c.bad = true;
            for (float& v : l.pos) v = c.f32();
            for (float& v : l.rot) v = c.f32();
            c.skip(12);   /* scale */
        }
        if (c.bad) return bad("has a damaged FaceFX bone list");
    }

    out->source.graph_offset = (uint32_t)c.at;
    const uint32_t n_nodes = c.u32();
    if (n_nodes > 65536) return bad("has a damaged FaceFX face graph");
    std::vector<uint32_t> node_names(n_nodes);
    for (uint32_t& nn : node_names) {
        c.skip(4);   /* type */
        nn = c.u32();
        c.skip(16);   /* ranges */
        const uint32_t word = c.u32(), inputs = c.u32();
        if (word != 0 || inputs > 1024 || nn >= n_names) c.bad = true;
        for (uint32_t i = 0; i < inputs && !c.bad; i++) {
            c.skip(8);   /* source node, link function */
            const uint32_t params = c.u32();
            if (params > 64) c.bad = true;
            c.skip((size_t)params * 4);
        }
        if (c.u32() != 0 || c.bad) return bad("has a FaceFX face graph this reader does not know");
    }
    out->source.graph_nodes = n_nodes;
    for (const Bone& b : bones)
        for (const Link& l : b.links)
            if (l.node >= n_nodes) return bad("has a damaged FaceFX bone list");

    for (const Bone& b : bones) out->bone_names.push_back(names[b.name]);
    std::vector<int> twin(n_bones);
    for (uint32_t i = 0; i < n_bones; i++) twin[i] = twin_of(out->bone_names, i);
    auto on_side = [&](const FaceFxBoneDelta& d, char s) { return side(out->bone_names[d.bone]) == s; };

    for (int r = 0; r < n_req; r++) {
        const char* want = req[r].node ? req[r].node : "";
        uint32_t node = 0;
        while (node < n_nodes && names[node_names[node]] != want) node++;
        if (node == n_nodes) return bad(format("lacks the FaceFX pose %s", want));

        std::vector<FaceFxBoneDelta> pose;
        for (uint32_t bi = 0; bi < n_bones; bi++) {
            for (const Link& l : bones[bi].links) {
                if (l.node != node) continue;
                FaceFxBoneDelta d{};
                d.bone = (uint8_t)bi;
                d.dp[0] = l.pos[0];
                d.dp[1] = -l.pos[1];
                d.dp[2] = l.pos[2];
                turn(bones[bi].rot, l.rot, d.rv);
                pose.push_back(d);
                break;
            }
        }
        if (req[r].mirrored) {
            for (FaceFxBoneDelta& d : pose) mirror(&d, twin[d.bone] >= 0 ? twin[d.bone] : d.bone);
        } else if (std::any_of(pose.begin(), pose.end(), [&](const FaceFxBoneDelta& d) { return on_side(d, 'R'); })) {
            std::vector<FaceFxBoneDelta> filled;
            for (const FaceFxBoneDelta& d : pose) {
                filled.push_back(d);
                const int t = twin[d.bone];
                if (on_side(d, 'L') && t >= 0 && bones[(size_t)t].links.empty()) {
                    filled.push_back(d);
                    mirror(&filled.back(), t);
                }
            }
            pose.swap(filled);
        }
        if (out->deltas.size() + pose.size() > 65535) return bad("has too many FaceFX pose entries");
        out->ranges.push_back({ (uint16_t)out->deltas.size(), (uint16_t)pose.size() });
        out->deltas.insert(out->deltas.end(), pose.begin(), pose.end());
    }
    return true;
}

bool facefx_read_poses(const fs::path& game_root, const FaceFxPoseRequest* req, int n_req, FaceFxPoses* out,
                       std::string* why)
{
    *out = FaceFxPoses{};
    try {
        const fs::path root = game_root.has_filename() ? game_root : game_root.parent_path();
        const fs::path cooked = fs::path("SQEX03GAME") / "COOKEDPS3" / kPackageName;
        /* where the game would load the package from, first to last: the
         * update's folder, a mod's copy of the game-data install, the disc */
        const fs::path candidates[] = {
            root / "game" / "BLES00000" / "USRDIR" / "PATCH" / cooked,
            root.parent_path() / "mods" / "game" / "BLES00000DATA" / "USRDIR" / "FIOS-UNREALENGINE3" / cooked,
            root / "PS3_GAME" / "USRDIR" / cooked,
        };
        std::string first_why;
        for (const fs::path& p : candidates) {
            std::error_code ec;
            if (!fs::is_regular_file(p, ec)) continue;
            std::vector<uint8_t> archive;
            FaceFxSource src;
            std::string w;
            if (facefx_read_archive(p, &archive, &src, &w) &&
                facefx_parse_poses(archive.data(), archive.size(), req, n_req, out, &w)) {
                src.bones_offset = out->source.bones_offset;
                src.graph_offset = out->source.graph_offset;
                src.graph_nodes = out->source.graph_nodes;
                out->source = src;
                return true;
            }
            if (first_why.empty()) first_why = std::string(kPackageName) + " " + w;
        }
        return fail(why, first_why.empty() ? std::string(kPackageName) + " is not in the game folder" : first_why);
    } catch (const std::exception& e) {
        *out = FaceFxPoses{};
        return fail(why, std::string("the face poses could not be read: ") + e.what());
    }
}

}  // namespace dod3photo
