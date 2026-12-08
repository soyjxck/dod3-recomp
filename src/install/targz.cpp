/* Reading a .tar.gz: see install/targz.h. */
#include "install/targz.h"
#include "install/file.h"
#include "lang.h"

#include <algorithm>
#include <cstring>
#include <system_error>
#include <vector>

#include <zlib.h>

namespace dod3setup {

namespace {

namespace fs = std::filesystem;

/* A number field of a header: octal digits between spaces or NULs, or GNU tar's base-256 (the first byte's top
 * bit set), which it writes for sizes of 8 GB and over. False when it is neither. */
bool number(const unsigned char* p, size_t n, uint64_t* v)
{
    *v = 0;
    if (p[0] & 0x80) {
        if (p[0] & 0x40) return false;   /* negative */
        uint64_t x = p[0] & 0x3F;
        for (size_t i = 1; i < n; i++) {
            if (x >> 56) return false;
            x = x << 8 | p[i];
        }
        *v = x;
        return true;
    }
    size_t i = 0;
    while (i < n && p[i] == ' ') i++;
    for (; i < n && p[i] >= '0' && p[i] <= '7'; i++) {
        if (*v >> 61) return false;
        *v = *v * 8 + (p[i] - '0');
    }
    for (; i < n; i++)
        if (p[i] != ' ' && p[i] != 0) return false;
    return true;
}

/* The header's checksum: its bytes summed with the checksum's own field as spaces (unsigned, as POSIX has it;
 * some old tars summed signed bytes, which is accepted too). */
bool checksum_ok(const unsigned char* h)
{
    uint64_t want;
    if (!number(h + 148, 8, &want)) return false;
    long sum = 0, ssum = 0;
    for (int i = 0; i < 512; i++) {
        const unsigned char c = i >= 148 && i < 156 ? ' ' : h[i];
        sum += c;
        ssum += (signed char)c;
    }
    return (uint64_t)sum == want || (uint64_t)ssum == want;
}

std::string text(const unsigned char* p, size_t n)
{
    size_t l = 0;
    while (l < n && p[l]) l++;
    return std::string((const char*)p, l);
}

/* The "path" record of a POSIX extended header's "<length> <key>=<value>\n" records; "" when it has none. */
std::string pax_path(const std::string& r)
{
    std::string path;
    for (size_t at = 0; at < r.size();) {
        const size_t sp = r.find(' ', at);
        if (sp == std::string::npos) break;
        const unsigned long len = strtoul(r.c_str() + at, nullptr, 10);
        if (len <= sp - at || at + len > r.size()) break;
        const std::string rec = r.substr(sp + 1, at + len - sp - 1);   /* "key=value\n" */
        const size_t eq = rec.find('=');
        if (eq != std::string::npos && rec.compare(0, eq, "path") == 0)
            path = rec.substr(eq + 1, rec.size() - eq - 1 - (rec.back() == '\n' ? 1 : 0));
        at += len;
    }
    return path;
}

struct Gz {
    gzFile f = nullptr;
    std::vector<unsigned char> skip = std::vector<unsigned char>(1 << 16);   /* what is passed over goes here */
    ~Gz()
    {
        if (f) gzclose(f);
    }
    /* n bytes into p (p null: passed over); 1 read, 0 the archive ended first, -1 an error */
    int read(void* p, uint64_t n)
    {
        while (n) {
            const unsigned want = (unsigned)std::min<uint64_t>(n, skip.size());
            const int got = gzread(f, p ? p : skip.data(), want);
            if (got < 0) return -1;
            if (got == 0) return 0;
            n -= (unsigned)got;
            if (p) p = (unsigned char*)p + got;
        }
        return 1;
    }
    uint64_t offset() const   /* bytes of the .tar.gz read */
    {
        const z_off_t o = gzoffset(f);
        return o > 0 ? (uint64_t)o : 0;
    }
};

}  // namespace

bool targz_read(const fs::path& gz, const std::function<fs::path(const TarEntry&)>& dest,
                const std::function<bool(uint64_t)>& progress, std::string* err)
{
    Gz in;
    in.f = gzopen(gz.string().c_str(), "rb");
    if (!in.f) {
        *err = dod3::tr("cannot read the archive");
        return false;
    }
    gzbuffer(in.f, 1 << 17);
    const auto cut = [&](int r) {
        *err = r < 0 ? dod3::tr("cannot read the archive") : dod3::tr("the archive is cut short");
        return false;
    };
    std::string long_name, ext_path;   /* the next entry's name, from a GNU 'L' or a POSIX 'x' header */
    std::vector<unsigned char> buf(1 << 16);
    for (;;) {
        unsigned char h[512];
        if (const int r = in.read(h, sizeof h); r <= 0) return cut(r);
        bool zero = true;
        for (unsigned char c : h) zero &= c == 0;
        if (zero) break;   /* the end: two such blocks, then padding */
        uint64_t size, mode;
        if (!checksum_ok(h) || !number(h + 124, 12, &size) || !number(h + 100, 8, &mode)) {
            *err = dod3::tr("cannot read the archive");
            return false;
        }
        const char type = (char)h[156];
        const uint64_t padded = (size + 511) & ~uint64_t(511);
        if (type == 'L' || type == 'x') {   /* the next entry's long name, or its extended header */
            if (size > (1u << 20)) {
                *err = dod3::tr("cannot read the archive");
                return false;
            }
            std::string data(size, '\0');
            if (const int r = in.read(data.data(), size); r <= 0) return cut(r);
            if (const int r = in.read(nullptr, padded - size); r <= 0) return cut(r);
            if (type == 'L')
                long_name = data.substr(0, strnlen(data.c_str(), data.size()));
            else if (std::string p = pax_path(data); !p.empty())
                ext_path = p;
            continue;
        }
        if (type == 'K' || type == 'g') {   /* a link's long target; a global extended header: passed over */
            if (const int r = in.read(nullptr, padded); r <= 0) return cut(r);
            continue;
        }
        TarEntry e;
        if (!ext_path.empty())
            e.name = ext_path;
        else if (!long_name.empty())
            e.name = long_name;
        else if (memcmp(h + 257, "ustar", 5) == 0 && h[345])   /* ustar's prefix, then the name */
            e.name = text(h + 345, 155) + "/" + text(h, 100);
        else
            e.name = text(h, 100);
        long_name.clear();
        ext_path.clear();
        e.size = size;
        e.mode = (uint32_t)(mode & 07777);
        e.file = type == '0' || type == '\0' || type == '7';
        e.dir = type == '5';
        const fs::path to = dest ? dest(e) : fs::path();
        if (e.file && !to.empty()) {
            std::error_code ec;
            fs::create_directories(to.parent_path(), ec);
            File out(to, "wb");
            if (!out.f) {
                *err = dod3::trf("Could not write {1}.", dod3::utf8(to));
                return false;
            }
            for (uint64_t left = size; left;) {
                const size_t n = (size_t)std::min<uint64_t>(left, buf.size());
                if (const int r = in.read(buf.data(), n); r <= 0) return cut(r);
                if (fwrite(buf.data(), 1, n, out.f) != n) {
                    *err = dod3::trf("Could not write {1}.", dod3::utf8(to));
                    return false;
                }
                left -= n;
                if (progress && !progress(in.offset())) {
                    *err = dod3::tr("Cancelled");
                    return false;
                }
            }
            if (fflush(out.f) != 0) {   /* (a full drive can refuse the last bytes only now) */
                *err = dod3::trf("Could not write {1}.", dod3::utf8(to));
                return false;
            }
            if (const int r = in.read(nullptr, padded - size); r <= 0) return cut(r);
        } else if (const int r = in.read(nullptr, padded); r <= 0) {
            return cut(r);
        }
        if (progress && !progress(in.offset())) {
            *err = dod3::tr("Cancelled");
            return false;
        }
    }
    /* the rest (the second end block, the padding), so gzread checks the stream's CRC-32 and length */
    for (int r; (r = gzread(in.f, buf.data(), (unsigned)buf.size())) != 0;)
        if (r < 0) return cut(r);
    int z = Z_OK;
    gzerror(in.f, &z);   /* a stream cut short in its last bytes ends the reads without an error of their own */
    return z == Z_OK || cut(0);
}

}  // namespace dod3setup
