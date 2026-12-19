/* The installer's disc reader: see install/iso.h. */
#include "install/iso.h"
#include "install/crypto.h"
#include "install/source.h"
#include "lang.h"
#include "util.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <unordered_map>

namespace dod3setup {

const char* const kEbootElfSha256 = "82e0f955658428b226828c4045d0865185cabc3a57c91fb54fbe2186f44290bb";
const char* const kEbootBinSha256 = "d251717ade653a74290fd2d5028083c575b9c6f9a253ca0c230f65ea6f5197c8";
const char* const kTitleId = "BLUS31197";
const char* const kAppVer = "01.00";

using dod3::utf8;

std::string sha256_file(const fs::path& p)
{
    std::string err;
    const std::unique_ptr<SourceReader> f = source_open(p, &err);
    if (!f) return "";
    Sha256 s;
    std::unique_ptr<uint8_t[]> buf(new uint8_t[1 << 20]);
    for (uint64_t pos = 0, size = f->size(); pos < size;) {
        const size_t n = (size_t)std::min<uint64_t>(1 << 20, size - pos);
        if (!f->read(pos, buf.get(), n)) return "";
        s.update(buf.get(), n);
        pos += n;
    }
    return s.hex();
}

/* ---- PARAM.SFO -------------------------------------------------------------- */
namespace {

/* Each of an SFO's entries to `each(key, value)`, the value as text up to its
 * first NUL; false if it is not an SFO. */
template <typename F> bool sfo_entries(const std::vector<uint8_t>& d, F each)
{
    auto le32 = [&](size_t o) {
        return (uint32_t)d[o] | (uint32_t)d[o + 1] << 8 | (uint32_t)d[o + 2] << 16 | (uint32_t)d[o + 3] << 24;
    };
    auto le16 = [&](size_t o) { return (uint32_t)d[o] | (uint32_t)d[o + 1] << 8; };
    if (d.size() < 20 || memcmp(d.data(), "\0PSF", 4) != 0) return false;
    const uint32_t kt = le32(8), dt = le32(12), n = le32(16);
    if ((uint64_t)20 + (uint64_t)n * 16 > d.size()) return false;
    for (uint32_t i = 0; i < n; i++) {
        const size_t e = 20 + (size_t)i * 16;
        const uint32_t ko = le16(e), len = le32(e + 4), dof = le32(e + 12);
        if ((uint64_t)kt + ko >= d.size() || (uint64_t)dt + dof + len > d.size()) continue;
        const size_t kmax = d.size() - (kt + ko);
        const std::string key((const char*)&d[kt + ko], strnlen((const char*)&d[kt + ko], kmax));
        std::string val((const char*)&d[dt + dof], len);
        val = val.c_str();                                   /* to the first NUL */
        each(key, val);
    }
    return true;
}

}  // namespace

bool param_sfo(const std::vector<uint8_t>& d, std::string* title_id, std::string* app_ver)
{
    return sfo_entries(d, [&](const std::string& key, const std::string& val) {
        if (key == "TITLE_ID" && title_id) *title_id = val;
        if (key == "APP_VER" && app_ver) *app_ver = val;
    });
}

bool param_sfo_text(const std::vector<uint8_t>& d, const char* key, std::string* value)
{
    bool found = false;
    const bool sfo = sfo_entries(d, [&](const std::string& k, const std::string& val) {
        if (k != key) return;
        *value = val;
        found = true;
    });
    return sfo && found;
}

bool disc_installed(const fs::path& base)
{
    std::error_code ec;
    /* not EBOOT.BIN: a 1.01 build's comes from the update, and a PSN install
     * has none there */
    return fs::exists(base / "game/disc/PS3_GAME/PARAM.SFO", ec) &&
           fs::exists(base / "game/disc/PS3_GAME/USRDIR/SQEX03GAME/PS3TOC.TXT", ec);
}

/* ---- ISO 9660 ------------------------------------------------------------------
 * The primary volume descriptor's tree, or Joliet's when the image has one (its
 * names are not truncated). Multi-extent files (over 4 GB) are not expected on
 * this disc and are refused. */
namespace {
constexpr uint32_t kSector = 2048;

struct Iso {
    std::unique_ptr<SourceReader> f;
    bool read(uint64_t off, void* dst, size_t n) { return off + n <= f->size() && f->read(off, dst, n); }
};

uint32_t le32(const uint8_t* p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

std::string iso_name(const uint8_t* p, size_t n, bool joliet)
{
    std::string s;
    if (joliet) {
        for (size_t i = 0; i + 1 < n; i += 2) {
            const uint32_t c = (uint32_t)p[i] << 8 | p[i + 1];
            if (c < 0x80)
                s += (char)c;
            else if (c < 0x800) {
                s += (char)(0xC0 | (c >> 6));
                s += (char)(0x80 | (c & 0x3F));
            } else {
                s += (char)(0xE0 | (c >> 12));
                s += (char)(0x80 | ((c >> 6) & 0x3F));
                s += (char)(0x80 | (c & 0x3F));
            }
        }
    } else {
        s.assign((const char*)p, n);
    }
    const size_t semi = s.find(';');
    if (semi != std::string::npos) s.resize(semi);
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

bool disc_component(const std::string& name)
{
    return !name.empty() && name.back() != '.' && name.back() != ' ' &&
           name.find_first_of("/\\:") == std::string::npos && name.find('\0') == std::string::npos;
}

bool walk(Iso& iso, uint32_t lba, uint32_t len, const std::string& prefix, bool joliet, std::vector<DiscFile>* out,
          int depth, std::string* err)
{
    if (depth > 32) {
        *err = dod3::tr("the disc image's folders nest too deep (not an ISO 9660 image?)");
        return false;
    }
    std::vector<uint8_t> dir(len);
    if (!iso.read((uint64_t)lba * kSector, dir.data(), len)) {
        *err = dod3::tr("the disc image is truncated");
        return false;
    }
    for (uint32_t o = 0; o < len;) {
        const uint8_t rl = dir[o];
        if (rl == 0) {
            o = (o / kSector + 1) * kSector;
            continue;
        }      /* records do not span sectors */
        if (o + rl > len || rl < 34) break;
        const uint8_t* r = &dir[o];
        const uint32_t ext = le32(r + 2), size = le32(r + 10);
        const uint8_t flags = r[25], nl = r[32];
        o += rl;
        if (nl == 1 && (r[33] == 0 || r[33] == 1)) continue;            /* . and .. */
        if (flags & 0x80) {
            *err = dod3::tr("the disc image has a file split over several extents, which is not supported");
            return false;
        }
        if (nl > rl - 33 || (joliet && (nl & 1))) {
            *err = dod3::tr("the archive is cut short");
            return false;
        }
        const std::string name = iso_name(r + 33, nl, joliet);
        if (!disc_component(name)) {
            *err = dod3::trf("could not read {1}", name);
            return false;
        }
        const std::string path = prefix.empty() ? name : prefix + "/" + name;
        if (flags & 0x02) {
            if (!walk(iso, ext, size, path, joliet, out, depth + 1, err)) return false;
        } else {
            out->push_back({ path, (uint64_t)ext * kSector, size, {} });
        }
    }
    return true;
}

bool list_iso(const fs::path& p, std::vector<DiscFile>* files, std::string* err)
{
    Iso iso;
    iso.f = source_open(p, err);
    if (!iso.f) return false;
    uint8_t vd[kSector];
    const uint8_t* root = nullptr;
    bool joliet = false;
    uint8_t pvd_root[34] = {}, svd_root[34] = {};
    bool have_pvd = false, have_svd = false;
    for (uint32_t s = 16; s < 64; s++) {
        if (!iso.read((uint64_t)s * kSector, vd, kSector)) break;
        if (memcmp(vd + 1, "CD001", 5) != 0) break;
        if (vd[0] == 1 && !have_pvd) {
            memcpy(pvd_root, vd + 156, 34);
            have_pvd = true;
        }
        if (vd[0] == 2 && vd[88] == '%' && vd[89] == '/' && (vd[90] == '@' || vd[90] == 'C' || vd[90] == 'E')) {
            memcpy(svd_root, vd + 156, 34);
            have_svd = true;
        }
        if (vd[0] == 255) break;
    }
    if (!have_pvd) {
        *err = dod3::tr("this is not an ISO 9660 disc image");
        return false;
    }
    if (have_svd) {
        root = svd_root;
        joliet = true;
    } else
        root = pvd_root;
    return walk(iso, le32(root + 2), le32(root + 10), "", joliet, files, 0, err);
}

/* A folder: what the game reads from a disc (PS3_DISC.SFB and PS3_GAME), not
 * whatever else the folder holds -- an installed copy's update and DLC, a
 * drive's other folders. */
bool list_folder(const fs::path& p, std::vector<DiscFile>* files, std::string* err)
{
    SourceEntry e;
    if (source_find(p, "PS3_DISC.SFB", &e) && !e.dir) files->push_back({ e.name, 0, e.size, e.id });
    if (!source_find(p, "PS3_GAME", &e) || !e.dir) return true;   /* open_disc says what is missing */
    const std::string top = e.name;
    std::vector<SourceEntry> all;
    if (!source_walk(e.id, &all, err)) return false;
    for (SourceEntry& f : all) files->push_back({ top + "/" + f.name, 0, f.size, f.id });
    return true;
}

const DiscFile* find(const Disc& d, const std::string& path)
{
    for (const auto& f : d.files) {
        if (f.path.size() != path.size()) continue;
        bool same = true;                                   /* ISO names are upper case; folders may not be */
        for (size_t i = 0; i < path.size() && same; i++)
            same = toupper((unsigned char)f.path[i]) == toupper((unsigned char)path[i]);
        if (same) return &f;
    }
    return nullptr;
}
}  // namespace

bool read_disc_file(const Disc& disc, const std::string& path, std::vector<uint8_t>* out)
{
    const DiscFile* f = find(disc, path);
    if (!f || f->size > (256u << 20)) return false;
    out->resize((size_t)f->size);
    std::string err;
    const std::unique_ptr<SourceReader> in = source_open(disc.is_iso ? disc.source : f->id, &err);
    return in && (out->empty() || in->read(disc.is_iso ? f->offset : 0, out->data(), out->size()));
}

bool is_iso9660(const fs::path& p)
{
    std::string err;
    const std::unique_ptr<SourceReader> f = source_open(p, &err);
    uint8_t vd[6];
    return f && f->size() >= 17u * kSector && f->read(16u * kSector, vd, sizeof vd) && vd[0] == 1 &&
           memcmp(vd + 1, "CD001", 5) == 0;
}

std::string disc_title_id(const fs::path& source)
{
    std::vector<uint8_t> sfo;
    std::string err, tid, ver;
    if (source_is_dir(source)) {
        SourceEntry e;
        if (!source_find(source, "PS3_GAME/PARAM.SFO", &e) || !source_read_all(e.id, 1u << 20, &sfo)) return "";
    } else {
        Disc disc;
        disc.source = source;
        disc.is_iso = true;
        if (!list_iso(source, &disc.files, &err) || !read_disc_file(disc, "PS3_GAME/PARAM.SFO", &sfo)) return "";
    }
    return param_sfo(sfo, &tid, &ver) ? tid : std::string();
}

TocGaps toc_gaps(const std::vector<uint8_t>& toc, const std::function<int(const std::string&, uint64_t*)>& have)
{
    TocGaps g;
    size_t at = 0;
    while (at < toc.size()) {
        size_t end = at;
        while (end < toc.size() && toc[end] != '\n') end++;
        std::string line((const char*)toc.data() + at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        /* "<size> <uncompressed size> <path> 0": the path between the second space and the last */
        const size_t a = line.find(' '), b = a == std::string::npos ? a : line.find(' ', a + 1), c = line.rfind(' ');
        if (b == std::string::npos || c <= b || a == 0) continue;
        bool digits = true;
        for (size_t i = 0; i < a; i++) digits &= line[i] >= '0' && line[i] <= '9';
        if (!digits) continue;
        const uint64_t size = strtoull(line.c_str(), nullptr, 10);
        std::string key = line.substr(b + 1, c - b - 1);
        for (char& ch : key) ch = ch == '\\' ? '/' : (char)toupper((unsigned char)ch);
        if (key.compare(0, 3, "../") == 0) key.erase(0, 3);
        if (key.compare(0, 11, "SQEX03GAME/") != 0 || key == "SQEX03GAME/PS3TOC.TXT") continue;
        uint64_t got = 0;
        const int h = have(key, &got);
        if (h == 2) continue;
        g.checked++;
        if (h == 0) {
            if (!g.missing++) g.first_missing = key;
        } else if (got != size) {
            if (!g.wrong++) g.first_wrong = key;
        }
    }
    return g;
}

namespace {
bool disc_whole(const Disc& disc, std::string* err);   /* below open_disc */
}

int toc_selftest()
{
    int bad = 0;
    auto check = [&](bool ok, const char* what) {
        printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
        bad += !ok;
    };
    auto list = [](const char* s) { return std::vector<uint8_t>(s, s + strlen(s)); };
    /* a made-up list the shape of the title's, and a source holding some of it */
    const std::vector<uint8_t> toc = list("100 0 ..\\Binaries\\PS3\\Tool.elf 0\r\n"
                                          "200 0 ..\\Engine\\Stats\\Chart.html 0\r\n"
                                          "300 0 ..\\Sqex03Game\\CookedPS3\\Core.xxx 0\r\n"
                                          "400 1234 ..\\Sqex03Game\\CookedPS3\\Packed.xxx 0\r\n"
                                          "500 0 ..\\Sqex03Game\\Movies\\Opening.bik 0\r\n"
                                          "600 0 ..\\Sqex03Game\\Movies\\Ending.bik 0\r\n"
                                          "700 0 ..\\Sqex03Game\\CookedPS3\\Short.xxx 0\r\n"
                                          "800 0 ..\\Sqex03Game\\CookedPS3\\Licensed.bin.edat 0\r\n"
                                          "10 0 ..\\Sqex03Game\\PS3TOC.txt 0\r\n"
                                          "not a line of the list\r\n"
                                          "900 0 ..\\Sqex03Game\\CookedSound\\Last.xxx 0");   /* no line end */
    const std::map<std::string, uint64_t> files = { { "SQEX03GAME/COOKEDPS3/CORE.XXX", 300 },
                                                    { "SQEX03GAME/COOKEDPS3/PACKED.XXX", 400 },
                                                    { "SQEX03GAME/COOKEDPS3/SHORT.XXX", 650 },
                                                    { "SQEX03GAME/COOKEDSOUND/LAST.XXX", 900 },
                                                    { "SQEX03GAME/PS3TOC.TXT", 99999 } };
    auto have = [&](const std::string& key, uint64_t* size) {
        if (key.size() > 5 && key.compare(key.size() - 5, 5, ".EDAT") == 0) return 2;
        const auto it = files.find(key);
        if (it == files.end()) return 0;
        *size = it->second;
        return 1;
    };
    const TocGaps g = toc_gaps(toc, have);
    check(g.missing == 2 && g.first_missing == "SQEX03GAME/MOVIES/OPENING.BIK",
          "a disc's file list: the files it names that are not there, the first of them in its order");
    check(g.wrong == 1 && g.first_wrong == "SQEX03GAME/COOKEDPS3/SHORT.XXX", "a disc's file list: a file of another size");
    check(g.checked == 6,
          "a disc's file list: the engine's and the build's lines, the list's own and the ones left to the source "
          "are not checked; the last line is, without its line end");
    const TocGaps whole = toc_gaps(toc, [](const std::string& key, uint64_t* size) {
        static const std::map<std::string, uint64_t> all = {
            { "SQEX03GAME/COOKEDPS3/CORE.XXX", 300 },  { "SQEX03GAME/COOKEDPS3/PACKED.XXX", 400 },
            { "SQEX03GAME/MOVIES/OPENING.BIK", 500 },  { "SQEX03GAME/MOVIES/ENDING.BIK", 600 },
            { "SQEX03GAME/COOKEDPS3/SHORT.XXX", 700 }, { "SQEX03GAME/COOKEDPS3/LICENSED.BIN.EDAT", 800 },
            { "SQEX03GAME/COOKEDSOUND/LAST.XXX", 900 } };
        const auto it = all.find(key);
        if (it == all.end()) return 0;
        *size = it->second;
        return 1;
    });
    check(!whole.missing && !whole.wrong && whole.checked == 7, "a disc's file list: a whole disc passes");
    check(toc_gaps(list(""), have).checked == 0 && toc_gaps(list("\n\n"), have).checked == 0,
          "a disc's file list: an empty one names nothing");
    return bad;
}

bool open_disc(const fs::path& source, Disc* disc, std::string* err)
{
    disc->source = source;
    disc->files.clear();
    disc->is_iso = source_is_file(source);
    if (!disc->is_iso && source_is_path(source)) {
        /* The folder that holds PS3_GAME; accept PS3_GAME itself too. */
        std::error_code ec;
        if (!fs::exists(source / "PS3_GAME", ec) && fs::exists(source / "PARAM.SFO", ec) &&
            fs::exists(source / "USRDIR", ec))
            disc->source = source.parent_path();
    }
    if (!(disc->is_iso ? list_iso(disc->source, &disc->files, err) : list_folder(disc->source, &disc->files, err)))
        return false;
    /* What the game reads from the disc: PS3_DISC.SFB and PS3_GAME/. Not an
     * image's PS3_UPDATE (system software), nor, in a folder that is an
     * installed copy, its game/ (the update and DLC) and cache/. */
    auto on_disc = [](const std::string& p) {
        auto starts = [&](const char* s) {
            for (size_t i = 0; s[i]; i++)
                if (i >= p.size() || toupper((unsigned char)p[i]) != s[i]) return false;
            return true;
        };
        return starts("PS3_GAME/") || (starts("PS3_DISC.SFB") && p.size() == 12);
    };
    disc->files.erase(
        std::remove_if(disc->files.begin(), disc->files.end(), [&](const DiscFile& f) { return !on_disc(f.path); }),
        disc->files.end());
    disc->total = 0;
    for (const auto& f : disc->files) disc->total += f.size;

    std::vector<uint8_t> sfo;
    std::string tid, ver;
    if (!read_disc_file(*disc, "PS3_GAME/PARAM.SFO", &sfo) || !param_sfo(sfo, &tid, &ver)) {
        *err = disc->is_iso
                   ? dod3::tr("no PS3_GAME/PARAM.SFO in this disc image: it is not a PS3 game disc, or it is still "
                              "disc-encrypted")
                   : dod3::tr("no PS3_GAME/PARAM.SFO in this folder: choose the folder that contains PS3_GAME");
        return false;
    }
    if (tid != kTitleId) {
        *err = dod3::trf("this is {1}, not Drakengard 3 (US) {2}. Only the US disc is supported.", tid, kTitleId);
        return false;
    }
    if (ver != kAppVer) {
        *err = dod3::trf("this disc is version {1}; only version {2} is supported.", ver, kAppVer);
        return false;
    }
    std::vector<uint8_t> eboot;
    if (!read_disc_file(*disc, "PS3_GAME/USRDIR/EBOOT.BIN", &eboot)) {
        *err = dod3::tr("the disc has no PS3_GAME/USRDIR/EBOOT.BIN");
        return false;
    }
    Sha256 s;
    s.update(eboot.data(), eboot.size());
    if (s.hex() != kEbootBinSha256) {
        *err = disc->is_iso
                   ? dod3::tr("this disc image's EBOOT.BIN does not match the supported release. If the image came "
                              "straight from a disc drive it is still disc-encrypted: make a decrypted one "
                              "(for example with PS3 Disc Dumper).")
                   : dod3::tr("this folder's EBOOT.BIN does not match the supported release (BLUS31197 v01.00, no "
                              "update).");
        return false;
    }
    return disc_whole(*disc, err);
}

namespace {

std::string gb(uint64_t n)
{
    char t[32];
    snprintf(t, sizeof t, "%.1f", (double)n / 1073741824.0);
    return t;
}

/* Is the disc whole (open_disc): an image as long as its files reach, and the
 * files the title's list names, each with its size. */
bool disc_whole(const Disc& disc, std::string* err)
{
    if (const char* e = getenv("DOD3_DISC_CHECK"); e && e[0] == '0' && !e[1]) {
        fprintf(stderr, "[setup] DOD3_DISC_CHECK=0: the disc's files are not checked against its file list\n");
        return true;
    }
    if (disc.is_iso) {
        /* a download or a copy cut short: the image ends before its files do */
        uint64_t reach = 0;
        for (const DiscFile& f : disc.files) reach = std::max(reach, f.offset + f.size);
        const uint64_t size = source_size(disc.source);
        if (reach > size) {
            *err = dod3::trf("the disc image is cut short: it holds {1} GB of the {2} GB its files take. Make or "
                             "download the image again",
                             gb(size), gb(reach));
            return false;
        }
    }
    const char* kToc = "PS3_GAME/USRDIR/SQEX03GAME/PS3TOC.TXT";
    std::vector<uint8_t> toc;
    if (!read_disc_file(disc, kToc, &toc)) {
        *err = disc.is_iso ? dod3::trf("the disc image is incomplete: it has no file list ({1}). Make the image again",
                                       kToc)
                           : dod3::trf("the disc is incomplete: it has no file list ({1}). Copy the whole disc again",
                                       kToc);
        return false;
    }
    /* the disc's files by their path under USRDIR, upper case */
    std::unordered_map<std::string, uint64_t> files;
    files.reserve(disc.files.size());
    const std::string usrdir = "PS3_GAME/USRDIR/";
    for (const DiscFile& f : disc.files) {
        std::string k = f.path;
        for (char& c : k) c = (char)toupper((unsigned char)c);
        if (k.compare(0, usrdir.size(), usrdir) == 0) files[k.substr(usrdir.size())] = f.size;
    }
    const TocGaps g = toc_gaps(toc, [&](const std::string& key, uint64_t* size) {
        const auto it = files.find(key);
        if (it == files.end()) return 0;
        *size = it->second;
        return 1;
    });
    if (!g.missing && !g.wrong) return true;
    if (g.missing) {
        const std::string first = usrdir + g.first_missing;
        *err = disc.is_iso ? dod3::trnf(g.missing,
                                        "the disc image is incomplete: {1} file is missing ({2}). Make the image again",
                                        "the disc image is incomplete: {1} files are missing (the first: {2}). Make "
                                        "the image again",
                                        g.missing, first)
                           : dod3::trnf(g.missing,
                                        "the disc is incomplete: {1} file is missing ({2}). Copy the whole disc again",
                                        "the disc is incomplete: {1} files are missing (the first: {2}). Copy the "
                                        "whole disc again",
                                        g.missing, first);
    } else {
        const std::string first = usrdir + g.first_wrong;
        *err = disc.is_iso ? dod3::trnf(g.wrong,
                                        "the disc image is incomplete: {1} file has the wrong size ({2}). Make the "
                                        "image again",
                                        "the disc image is incomplete: {1} files have the wrong size (the first: {2}). "
                                        "Make the image again",
                                        g.wrong, first)
                           : dod3::trnf(g.wrong,
                                        "the disc is incomplete: {1} file has the wrong size ({2}). Copy the whole "
                                        "disc again",
                                        "the disc is incomplete: {1} files have the wrong size (the first: {2}). Copy "
                                        "the whole disc again",
                                        g.wrong, first);
    }
    fprintf(stderr, "[setup] %s: %zu of the %zu files its list names are missing, %zu have the wrong size\n",
            utf8(disc.source).c_str(), g.missing, g.checked, g.wrong);
    return false;
}

}  // namespace

bool copy_disc(const Disc& disc, const fs::path& dest, const std::function<bool(uint64_t, uint64_t)>& progress,
               std::string* err)
{
    std::error_code ec;
    fs::create_directories(dest, ec);
    std::unique_ptr<SourceReader> iso;
    if (disc.is_iso) {
        iso = source_open(disc.source, err);
        if (!iso) return false;
    }
    std::unique_ptr<char[]> buf(new char[4 << 20]);
    uint64_t done = 0;
    for (const auto& f : disc.files) {
        const fs::path rel = fs::u8path(f.path);
        fs::path to = dest;
        if (rel.empty() || rel.has_root_path()) {
            *err = dod3::trf("could not read {1}", f.path);
            return false;
        }
        // Append only individual relative components. Reject existing links,
        // including dangling ones, before creating directories or files.
        for (const auto& part : rel) {
            to /= part;
            const auto status = fs::symlink_status(to, ec);
            if (!disc_component(utf8(part)) || fs::is_symlink(status) ||
                (ec && ec != std::errc::no_such_file_or_directory)) {
                *err = dod3::trf("could not write {1}", utf8(to));
                return false;
            }
        }
        fs::create_directories(to.parent_path(), ec);
        if (ec) {
            *err = dod3::trf("could not write {1}", utf8(to));
            return false;
        }
        std::ofstream out(to, std::ios::binary | std::ios::trunc);
        if (!out) {
            *err = dod3::trf("could not write {1}", utf8(to));
            return false;
        }
        std::unique_ptr<SourceReader> in;
        if (!disc.is_iso) {
            std::string why;
            in = source_open(f.id, &why);
            if (!in) {
                *err = dod3::trf("could not read {1}", f.path);
                return false;
            }
        }
        SourceReader& src = disc.is_iso ? *iso : *in;
        uint64_t at = disc.is_iso ? f.offset : 0;
        for (uint64_t left = f.size; left;) {
            const size_t n = (size_t)(left < (4u << 20) ? left : (4u << 20));
            const bool got = src.read(at, buf.get(), n);
            at += n;
            if (!got) {
                *err = dod3::trf("a read failed in {1} (the disc image is truncated?)", f.path);
                return false;
            }
            out.write(buf.get(), (std::streamsize)n);
            if (!out) {
                *err = dod3::trf("a write failed for {1} (disk full?)", utf8(to));
                return false;
            }
            left -= n;
            done += n;
            if (!progress(done, disc.total)) {
                *err = dod3::tr("cancelled");
                return false;
            }
        }
        out.close();
        if (!out) {
            *err = dod3::trf("a write failed for {1} (disk full?)", utf8(to));
            return false;
        }
    }
    return true;
}

}  // namespace dod3setup
