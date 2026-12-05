/* The installer's sources: see install/source.h. Plain paths are answered
 * here; a platform's provider (Android's) for its own ids. */
#include "install/source.h"
#include "lang.h"
#include "util.h"

#include <cctype>
#include <cstdio>
#include <mutex>
#include <system_error>

namespace dod3setup {

namespace {

using dod3::utf8;

std::mutex g_mu;
std::vector<SourceProvider*> g_providers;

SourceProvider* provider_of(const fs::path& id)
{
    std::lock_guard<std::mutex> l(g_mu);
    for (SourceProvider* p : g_providers)
        if (p->owns(id)) return p;
    return nullptr;
}

std::string upper(std::string s)
{
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}

/* a file on the computer, read at any offset; consecutive reads do not seek */
class PathReader : public SourceReader {
public:
    PathReader(FILE* f, uint64_t size) : f_(f), size_(size) {}
    ~PathReader() override { fclose(f_); }
    uint64_t size() const override { return size_; }
    bool read(uint64_t off, void* dst, size_t n) override
    {
        if (off != pos_) {
#ifdef _WIN32
            if (_fseeki64(f_, (long long)off, SEEK_SET) != 0) return false;
#else
            if (fseeko(f_, (off_t)off, SEEK_SET) != 0) return false;
#endif
            pos_ = off;
        }
        const size_t got = fread(dst, 1, n, f_);
        pos_ += got;
        return got == n;
    }

private:
    FILE* f_;
    uint64_t size_, pos_ = 0;
};

bool path_stat(const fs::path& p, SourceEntry* e)
{
    std::error_code ec;
    const fs::file_status st = fs::status(p, ec);
    if (ec || !(fs::is_directory(st) || fs::is_regular_file(st))) return false;
    e->id = p;
    e->dir = fs::is_directory(st);
    e->size = e->dir ? 0 : (uint64_t)fs::file_size(p, ec);
    if (ec) e->size = 0;
    /* a drive's or the file system's root has no file name: the whole of it then */
    fs::path name = p.filename();
    if (name.empty()) name = p.parent_path().filename();
    e->name = utf8(name.empty() ? p : name);
    return true;
}

bool path_list(const fs::path& dir, std::vector<SourceEntry>* out, std::string* err)
{
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        SourceEntry e;
        std::error_code ec2;
        const fs::file_status st = it->status(ec2);
        if (ec2 || !(fs::is_directory(st) || fs::is_regular_file(st))) continue;
        e.id = it->path();
        e.name = utf8(it->path().filename());
        e.dir = fs::is_directory(st);
        e.size = e.dir ? 0 : (uint64_t)it->file_size(ec2);
        if (ec2) e.size = 0;
        out->push_back(std::move(e));
    }
    if (ec) {
        if (err) *err = dod3::trf("the folder could not be read: {1}", dod3::error_text(ec));
        return false;
    }
    return true;
}

}  // namespace

void source_register(SourceProvider* p)
{
    std::lock_guard<std::mutex> l(g_mu);
    g_providers.push_back(p);
}

std::string SourceProvider::key(const fs::path& id) const { return utf8(id); }

std::string source_key(const fs::path& id)
{
    if (SourceProvider* p = provider_of(id)) return p->key(id);
    std::error_code ec;
    const fs::path c = fs::weakly_canonical(id, ec);
    return utf8(ec ? id : c);
}

bool source_is_path(const fs::path& id) { return provider_of(id) == nullptr; }

bool source_stat(const fs::path& id, SourceEntry* e)
{
    if (SourceProvider* p = provider_of(id)) return p->stat(id, e);
    return path_stat(id, e);
}

std::string source_name(const fs::path& id)
{
    SourceEntry e;
    if (source_stat(id, &e)) return e.name;
    /* a path that is not there still has a name to speak of it by */
    return source_is_path(id) ? utf8(id.filename().empty() ? id : id.filename()) : std::string();
}

bool source_is_dir(const fs::path& id)
{
    SourceEntry e;
    return source_stat(id, &e) && e.dir;
}

bool source_is_file(const fs::path& id)
{
    SourceEntry e;
    return source_stat(id, &e) && !e.dir;
}

uint64_t source_size(const fs::path& id)
{
    SourceEntry e;
    return source_stat(id, &e) && !e.dir ? e.size : 0;
}

std::string source_ext(const fs::path& id)
{
    const std::string n = source_name(id);
    const size_t dot = n.rfind('.');
    return dot == std::string::npos || dot == 0 ? std::string() : upper(n.substr(dot));
}

std::unique_ptr<SourceReader> source_open(const fs::path& id, std::string* err)
{
    if (SourceProvider* p = provider_of(id)) {
        std::string why;
        std::unique_ptr<SourceReader> r = p->open(id, &why);
        if (!r && err) *err = why.empty() ? dod3::tr("the file could not be opened") : why;
        return r;
    }
    std::error_code ec;
    const uint64_t size = (uint64_t)fs::file_size(id, ec);
    FILE* f = ec ? nullptr : dod3::open_file(id, "rb");
    if (!f) {
        if (err) *err = dod3::tr("the file could not be opened");
        return nullptr;
    }
    return std::make_unique<PathReader>(f, size);
}

bool source_list(const fs::path& dir, std::vector<SourceEntry>* out, std::string* err)
{
    out->clear();
    if (SourceProvider* p = provider_of(dir)) return p->list(dir, out, err);
    return path_list(dir, out, err);
}

bool source_find(const fs::path& dir, const std::string& rel, SourceEntry* e)
{
    SourceEntry at;
    if (!source_stat(dir, &at) || !at.dir) return false;
    size_t i = 0;
    while (i <= rel.size()) {
        const size_t sl = rel.find('/', i);
        const std::string name = rel.substr(i, sl == std::string::npos ? std::string::npos : sl - i);
        i = sl == std::string::npos ? rel.size() + 1 : sl + 1;
        if (name.empty()) continue;
        if (!at.dir) return false;
        /* a path: the name as it is spelt, when that is there (no listing) */
        if (source_is_path(at.id)) {
            SourceEntry direct;
            if (path_stat(at.id / fs::u8path(name), &direct)) {
                at = direct;
                continue;
            }
        }
        std::vector<SourceEntry> kids;
        if (!source_list(at.id, &kids, nullptr)) return false;
        const std::string want = upper(name);
        bool found = false;
        for (SourceEntry& k : kids)
            if (upper(k.name) == want) {
                at = std::move(k);
                found = true;
                break;
            }
        if (!found) return false;
    }
    *e = at;
    return true;
}

namespace {
bool walk(const fs::path& dir, const std::string& prefix, int depth, std::vector<SourceEntry>* files, std::string* err)
{
    if (depth > 64) return true;   /* a loop of links: deeper than any disc */
    std::vector<SourceEntry> kids;
    if (!source_list(dir, &kids, err)) return false;
    for (SourceEntry& k : kids) {
        const std::string rel = prefix.empty() ? k.name : prefix + "/" + k.name;
        if (k.dir) {
            if (!walk(k.id, rel, depth + 1, files, err)) return false;
        } else {
            k.name = rel;
            files->push_back(std::move(k));
        }
    }
    return true;
}
}  // namespace

bool source_walk(const fs::path& dir, std::vector<SourceEntry>* files, std::string* err)
{
    files->clear();
    return walk(dir, "", 0, files, err);
}

bool source_read_all(const fs::path& id, uint64_t max, std::vector<uint8_t>* out)
{
    std::string err;
    std::unique_ptr<SourceReader> r = source_open(id, &err);
    if (!r || r->size() > max) return false;
    out->resize((size_t)r->size());
    return out->empty() || r->read(0, out->data(), out->size());
}

bool source_copy(const fs::path& id, const fs::path& to, std::string* err)
{
    std::unique_ptr<SourceReader> r = source_open(id, err);
    if (!r) return false;
    FILE* out = dod3::open_file(to, "wb");
    if (!out) {
        *err = dod3::trf("could not write {1}", utf8(to));
        return false;
    }
    std::vector<uint8_t> buf(4u << 20);
    bool ok = true;
    for (uint64_t pos = 0, size = r->size(); pos < size && ok;) {
        const size_t n = (size_t)(size - pos < buf.size() ? size - pos : buf.size());
        if (!r->read(pos, buf.data(), n)) {
            *err = dod3::trf("a read failed in {1}", source_name(id));
            ok = false;
        } else if (fwrite(buf.data(), 1, n, out) != n) {
            *err = dod3::trf("a write failed for {1} (disk full?)", utf8(to));
            ok = false;
        }
        pos += n;
    }
    if (fclose(out) != 0 && ok) {
        *err = dod3::trf("a write failed for {1} (disk full?)", utf8(to));
        ok = false;
    }
    return ok;
}

bool source_erase(const fs::path& id)
{
    if (SourceProvider* p = provider_of(id)) return p->erase(id);
    std::error_code ec;
    return fs::is_regular_file(id, ec) && fs::remove(id, ec) && !ec;
}

}  // namespace dod3setup
