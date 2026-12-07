/* Updates from the port's GitHub releases: see install/update.h. */
#include "install/update.h"
#include "install/crypto.h"    /* Sha256 */
#include "install/file.h"
#include "install/install.h"   /* free_bytes */
#include "install/zip.h"
#include "lang.h"
#include "util.h"
#include "app_version.h"       /* generated: the port's version label */

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <utility>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#endif
#ifdef __APPLE__
#include <climits>
#include <curl/curl.h>       /* the system's libcurl */
#include <mach-o/dyld.h>     /* _NSGetExecutablePath */
#include <mutex>
#include <spawn.h>
#include <sys/stat.h>
#include <unistd.h>
extern char** environ;
#endif

namespace dod3setup {

namespace {

const char kReleasesApi[] = "https://api.github.com/repos/soyjxck/dod3-recomp/releases?per_page=20";
[[maybe_unused]] const char kWorkDir[] = ".update";   /* Windows' (work_of) */
const char kFromFile[] = "updated-from.txt";   /* in the work folder: the version an update came from */

/* Files an earlier release had beside dod3.exe that this one neither ships nor loads. An update writes only
 * what the new release holds, so they would stay in the player's folder for good: update_cleanup removes
 * them, by these exact names, in the program's folder itself and nowhere else. A DLL this program has loaded
 * is never removed, whatever this list says.
 *   zlib1.dll   zlib's DLL up to 0.7.1 (z.dll since, with zlib 1.3.2)
 *   SDL2.dll    SDL up to 0.7.1 (SDL3.dll since) */
[[maybe_unused]] const char* const kObsolete[] = { "zlib1.dll", "SDL2.dll" };   /* Windows' */

/* ---- JSON, as much as GitHub's release list needs -------------------------------- */

struct Json {
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> a;
    std::vector<std::pair<std::string, Json>> o;

    const Json* get(const char* key) const
    {
        for (const auto& kv : o)
            if (kv.first == key) return &kv.second;
        return nullptr;
    }
    std::string str(const char* key) const
    {
        const Json* j = get(key);
        return j && j->kind == Str ? j->s : std::string();
    }
};

struct JsonReader {
    const char* p;
    const char* end;   /* the text ends in a NUL (std::string), so strtod stops there too */
    int depth = 0;

    void ws()
    {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
    }
    bool lit(const char* t)
    {
        const size_t n = strlen(t);
        if ((size_t)(end - p) < n || memcmp(p, t, n) != 0) return false;
        p += n;
        return true;
    }
    bool hex4(uint32_t* v)
    {
        if (end - p < 4) return false;
        *v = 0;
        for (int i = 0; i < 4; i++) {
            const char c = *p++;
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            *v = *v << 4 | (uint32_t)d;
        }
        return true;
    }
    static void put_utf8(std::string& s, uint32_t c)
    {
        if (c < 0x80) {
            s += (char)c;
        } else if (c < 0x800) {
            s += (char)(0xC0 | c >> 6);
            s += (char)(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            s += (char)(0xE0 | c >> 12);
            s += (char)(0x80 | (c >> 6 & 0x3F));
            s += (char)(0x80 | (c & 0x3F));
        } else {
            s += (char)(0xF0 | c >> 18);
            s += (char)(0x80 | (c >> 12 & 0x3F));
            s += (char)(0x80 | (c >> 6 & 0x3F));
            s += (char)(0x80 | (c & 0x3F));
        }
    }
    bool string(std::string* out)
    {
        if (p >= end || *p != '"') return false;
        p++;
        while (p < end && *p != '"') {
            const char c = *p++;
            if ((unsigned char)c < 0x20) return false;
            if (c != '\\') {
                *out += c;
                continue;
            }
            if (p >= end) return false;
            switch (*p++) {
            case '"': *out += '"'; break;
            case '\\': *out += '\\'; break;
            case '/': *out += '/'; break;
            case 'b': *out += '\b'; break;
            case 'f': *out += '\f'; break;
            case 'n': *out += '\n'; break;
            case 'r': *out += '\r'; break;
            case 't': *out += '\t'; break;
            case 'u': {
                uint32_t u, lo;
                if (!hex4(&u)) return false;
                if (u >= 0xD800 && u < 0xDC00) {   /* a surrogate pair */
                    if (!lit("\\u") || !hex4(&lo) || lo < 0xDC00 || lo >= 0xE000) return false;
                    u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                }
                put_utf8(*out, u);
                break;
            }
            default: return false;
            }
        }
        if (p >= end) return false;
        p++;
        return true;
    }
    bool value(Json* v)
    {
        if (++depth > 64) return false;
        ws();
        if (p >= end) return false;
        bool ok = true;
        if (*p == '{' || *p == '[') {
            const bool obj = *p == '{';
            const char close = obj ? '}' : ']';
            v->kind = obj ? Json::Obj : Json::Arr;
            p++;
            ws();
            if (p < end && *p == close) {
                p++;
            } else {
                for (;;) {
                    Json* item;
                    if (obj) {
                        std::string k;
                        ws();
                        if (!string(&k)) return false;
                        ws();
                        if (p >= end || *p != ':') return false;
                        p++;
                        v->o.emplace_back(std::move(k), Json());
                        item = &v->o.back().second;
                    } else {
                        v->a.emplace_back();
                        item = &v->a.back();
                    }
                    if (!value(item)) return false;
                    ws();
                    if (p < end && *p == ',') {
                        p++;
                        continue;
                    }
                    if (p < end && *p == close) {
                        p++;
                        break;
                    }
                    return false;
                }
            }
        } else if (*p == '"') {
            v->kind = Json::Str;
            ok = string(&v->s);
        } else if (lit("true")) {
            v->kind = Json::Bool;
            v->b = true;
        } else if (lit("false")) {
            v->kind = Json::Bool;
        } else if (lit("null")) {
            v->kind = Json::Null;
        } else {
            char* e = nullptr;
            v->n = strtod(p, &e);
            if (e == p || e > end) return false;
            v->kind = Json::Num;
            p = e;
        }
        depth--;
        return ok;
    }
};

bool json_parse(const std::string& text, Json* out)
{
    JsonReader r{ text.data(), text.data() + text.size() };
    if (!r.value(out)) return false;
    r.ws();
    return r.p == r.end;
}

/* ---- versions ----------------------------------------------------------------- */

struct Version {
    std::vector<unsigned> nums;
    int rank = 3;        /* alpha 0, beta 1, rc 2, a final release 3 */
    unsigned extra = 0;  /* "beta.2": 2 */
};

Version parse_version(std::string v)
{
    Version r;
    size_t i = 0;
    while (i < v.size() && (v[i] == 'v' || v[i] == 'V' || v[i] == ' ')) i++;
    while (i < v.size() && isdigit((unsigned char)v[i])) {
        unsigned n = 0;
        while (i < v.size() && isdigit((unsigned char)v[i])) n = n * 10 + (unsigned)(v[i++] - '0');
        r.nums.push_back(n);
        if (i < v.size() && v[i] == '.' && i + 1 < v.size() && isdigit((unsigned char)v[i + 1]))
            i++;
        else
            break;
    }
    std::string rest;
    for (; i < v.size(); i++) rest += (char)tolower((unsigned char)v[i]);
    if (rest.find("alpha") != std::string::npos || rest.find("preview") != std::string::npos)
        r.rank = 0;
    else if (rest.find("beta") != std::string::npos)
        r.rank = 1;
    else if (rest.find("rc") != std::string::npos)
        r.rank = 2;
    size_t k = rest.size();
    while (k > 0 && isdigit((unsigned char)rest[k - 1])) k--;
    if (k < rest.size()) r.extra = (unsigned)strtoul(rest.c_str() + k, nullptr, 10);
    return r;
}

/* "v0.4.2-alpha" -> "0.4.2 alpha" */
std::string label_of(const std::string& tag)
{
    std::string l = tag;
    if (!l.empty() && (l[0] == 'v' || l[0] == 'V')) l.erase(0, 1);
    std::replace(l.begin(), l.end(), '-', ' ');
    return l;
}

bool ends_with(const std::string& s, const char* t)
{
    const size_t n = strlen(t);
    return s.size() >= n && s.compare(s.size() - n, n, t) == 0;
}

bool is_hex64(const std::string& s)
{
    if (s.size() != 64) return false;
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

/* A path the release may name inside the program folder: relative, '/' separated, no "." or ".." part, no
 * drive, no control characters. */
bool safe_path(const std::string& p)
{
    if (p.empty() || p[0] == '/' || p.find('\\') != std::string::npos || p.find(':') != std::string::npos) return false;
    size_t at = 0;
    for (;;) {
        const size_t e = p.find('/', at);
        const std::string part = p.substr(at, e == std::string::npos ? std::string::npos : e - at);
        if (part.empty() || part == "." || part == "..") return false;
        for (char c : part)
            if ((unsigned char)c < 0x20) return false;
        if (e == std::string::npos) return true;
        at = e + 1;
    }
}

/* Paths an update never writes: the installed game, the saves, and the player's settings and photo mode logo
 * when there are some (the logo that comes with the game is a placeholder for the player's own). */
[[maybe_unused]] bool kept(const std::string& rel, const fs::path& dir)   /* Windows' */
{
    std::string l = rel;
    for (char& c : l) c = (char)tolower((unsigned char)c);
    if (!l.compare(0, 5, "game/") || !l.compare(0, 9, "gamedata/") || !l.compare(0, 8, ".update/")) return true;
    std::error_code ec;
    return (l == "dod3.ini" || l == "photomode_logo.png") && fs::exists(dir / l, ec);
}

/* The work folder: the download, the unpacked files, the version an update came from. Windows': .update in
 * the program's folder. The Mac's, where `dir` is the app bundle, is beside the app and hidden --
 * <folder>/.<app name>.update -- as is the old bundle while it is set aside (mac_old): each move is then a
 * rename within one folder. */
fs::path work_of(const fs::path& dir)
{
#ifdef __APPLE__
    return dir.parent_path() / ("." + dir.filename().string() + ".update");
#else
    return dir / kWorkDir;
#endif
}

#ifdef __APPLE__
fs::path mac_old(const fs::path& app)
{
    return app.parent_path() / ("." + app.filename().string() + ".old");
}

/* Why the app at `app` cannot be replaced where it is; "" when it can. */
std::string mac_cannot_update(const fs::path& app)
{
    const std::string a = app.string();
    /* run from a download as macOS first opens it: a read-only copy in a random place (App Translocation) */
    if (a.find("/AppTranslocation/") != std::string::npos)
        return dod3::tr("macOS runs this app from a temporary copy until it is moved: move Drakengard 3 Recompiled "
                        "to Applications, open it from there and update again.");
    if (access(app.parent_path().c_str(), W_OK) != 0)
        return dod3::trf("The app's folder ({1}) cannot be written: move Drakengard 3 Recompiled to a folder of "
                         "yours, such as Applications, and update again.",
                         app.parent_path().string());
    return {};
}
#endif

/* ---- HTTPS ---------------------------------------------------------------------- */

#ifdef _WIN32
/* http_get's error when it was cancelled: a cancel is told from a failure by it; it is not what is shown */
const char kCancelled[] = "Cancelled";

std::wstring wide(const std::string& s)
{
    std::wstring w(s.size(), L'\0');
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size());
    w.resize(n > 0 ? (size_t)n : 0);
    return w;
}

struct Handle {
    HINTERNET h = nullptr;
    ~Handle()
    {
        if (h) WinHttpCloseHandle(h);
    }
};

/* GET `url` (https only; GitHub's redirects to its download host followed); the body to `sink` as it
 * arrives, its length to *total when the answer gives one. `api`: GitHub's API headers. */
bool http_get(const std::string& url, bool api, const std::function<bool(const uint8_t*, size_t)>& sink,
              std::atomic<uint64_t>* got, std::atomic<uint64_t>* total, const std::atomic<bool>* cancel,
              std::string* err)
{
    const std::wstring w = wide(url);
    URL_COMPONENTS parts = {};
    parts.dwStructSize = sizeof parts;
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(w.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) {
        *err = dod3::trf("not an https address: {1}", url);
        return false;
    }
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    const std::wstring object = std::wstring(parts.lpszUrlPath, parts.dwUrlPathLength) +
                                std::wstring(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    std::string agent = std::string("dod3-recomp/") + DOD3_VERSION_STRING;
    std::replace(agent.begin(), agent.end(), ' ', '-');
    Handle s, c, q;
    s.h = WinHttpOpen(wide(agent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                      WINHTTP_NO_PROXY_BYPASS, 0);
    if (s.h) WinHttpSetTimeouts(s.h, 15000, 15000, 15000, 30000);
    if (s.h) c.h = WinHttpConnect(s.h, host.c_str(), parts.nPort, 0);
    if (c.h)
        q.h = WinHttpOpenRequest(c.h, L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 WINHTTP_FLAG_SECURE);
    const wchar_t* headers = api ? L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n" : nullptr;
    if (!q.h || !WinHttpSendRequest(q.h, headers ? headers : WINHTTP_NO_ADDITIONAL_HEADERS, headers ? (DWORD)-1L : 0,
                                    WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(q.h, nullptr)) {
        *err = dod3::trf("GitHub could not be reached (error {1})", GetLastError());
        return false;
    }
    DWORD code = 0, len = sizeof code;
    WinHttpQueryHeaders(q.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code,
                        &len, WINHTTP_NO_HEADER_INDEX);
    if (code != 200) {
        *err = dod3::trf("GitHub answered {1}", code);
        return false;
    }
    DWORD clen = 0;
    len = sizeof clen;
    if (total && WinHttpQueryHeaders(q.h, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                     WINHTTP_HEADER_NAME_BY_INDEX, &clen, &len, WINHTTP_NO_HEADER_INDEX) && clen)
        *total = clen;
    std::vector<uint8_t> buf(1 << 16);
    for (;;) {
        if (cancel && *cancel) {
            *err = kCancelled;
            return false;
        }
        DWORD avail = 0, read = 0;
        if (!WinHttpQueryDataAvailable(q.h, &avail)) {
            *err = dod3::trf("the download stopped (error {1})", GetLastError());
            return false;
        }
        if (!avail) return true;
        if (!WinHttpReadData(q.h, buf.data(), std::min<DWORD>(avail, (DWORD)buf.size()), &read)) {
            *err = dod3::trf("the download stopped (error {1})", GetLastError());
            return false;
        }
        if (!sink(buf.data(), read)) {
            *err = dod3::tr("could not write the download");
            return false;
        }
        if (got) *got += read;
    }
}

bool move_file(const fs::path& from, const fs::path& to, bool replace)
{
    return MoveFileExW(from.c_str(), to.c_str(), replace ? MOVEFILE_REPLACE_EXISTING : 0) != 0;
}
#endif

#ifdef __APPLE__
/* http_get's error when it was cancelled: a cancel is told from a failure by it; it is not what is shown */
const char kCancelled[] = "Cancelled";

/* One GET, for libcurl's callbacks. */
struct CurlGet {
    CURL* c = nullptr;
    const std::function<bool(const uint8_t*, size_t)>* sink = nullptr;
    std::atomic<uint64_t>* got = nullptr;
    std::atomic<uint64_t>* total = nullptr;
    const std::atomic<bool>* cancel = nullptr;
    long code = 0;          /* the answer's status, at its first bytes */
    bool started = false;   /* its first bytes have come */
    bool wrote_fail = false;
};

size_t curl_body(char* p, size_t size, size_t n, void* user)
{
    CurlGet* g = (CurlGet*)user;
    if (!g->started) {   /* the answer's status and length, after any redirect */
        g->started = true;
        curl_easy_getinfo(g->c, CURLINFO_RESPONSE_CODE, &g->code);
        curl_off_t len = -1;
        if (g->total && curl_easy_getinfo(g->c, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &len) == CURLE_OK && len > 0)
            *g->total = (uint64_t)len;
    }
    if (g->code != 200 || (g->cancel && *g->cancel)) return 0;
    if (!(*g->sink)((const uint8_t*)p, size * n)) {
        g->wrote_fail = true;
        return 0;
    }
    if (g->got) *g->got += size * n;
    return size * n;
}

int curl_progress(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    const CurlGet* g = (const CurlGet*)user;
    return g->cancel && *g->cancel ? 1 : 0;   /* nonzero stops the transfer */
}

/* GET `url` (https only; GitHub's redirects to its download host followed); the body to `sink` as it
 * arrives, its length to *total when the answer gives one. `api`: GitHub's API headers. */
bool http_get(const std::string& url, bool api, const std::function<bool(const uint8_t*, size_t)>& sink,
              std::atomic<uint64_t>* got, std::atomic<uint64_t>* total, const std::atomic<bool>* cancel,
              std::string* err)
{
    if (url.compare(0, 8, "https://") != 0) {
        *err = dod3::trf("not an https address: {1}", url);
        return false;
    }
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    CurlGet g;
    g.c = curl_easy_init();
    if (!g.c) {
        *err = dod3::trf("GitHub could not be reached (error {1})", "curl_easy_init");
        return false;
    }
    std::string agent = std::string("dod3-recomp/") + DOD3_VERSION_STRING;
    std::replace(agent.begin(), agent.end(), ' ', '-');
    curl_slist* headers = nullptr;
    if (api) {
        headers = curl_slist_append(headers, "Accept: application/vnd.github+json");
        headers = curl_slist_append(headers, "X-GitHub-Api-Version: 2022-11-28");
    }
    g.sink = &sink;
    g.got = got;
    g.total = total;
    g.cancel = cancel;
    curl_easy_setopt(g.c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(g.c, CURLOPT_USERAGENT, agent.c_str());
    if (headers) curl_easy_setopt(g.c, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(g.c, CURLOPT_PROTOCOLS_STR, "https");   /* older libcurls ignore these two: */
    curl_easy_setopt(g.c, CURLOPT_REDIR_PROTOCOLS_STR, "https");   /* the address is checked above */
    curl_easy_setopt(g.c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(g.c, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(g.c, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(g.c, CURLOPT_LOW_SPEED_LIMIT, 1L);   /* nothing for 30 s: stopped, as Windows' timeout */
    curl_easy_setopt(g.c, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(g.c, CURLOPT_NOSIGNAL, 1L);          /* off the main thread */
    curl_easy_setopt(g.c, CURLOPT_WRITEFUNCTION, curl_body);
    curl_easy_setopt(g.c, CURLOPT_WRITEDATA, &g);
    curl_easy_setopt(g.c, CURLOPT_XFERINFOFUNCTION, curl_progress);
    curl_easy_setopt(g.c, CURLOPT_XFERINFODATA, &g);
    curl_easy_setopt(g.c, CURLOPT_NOPROGRESS, 0L);
    const CURLcode rc = curl_easy_perform(g.c);
    if (!g.started) curl_easy_getinfo(g.c, CURLINFO_RESPONSE_CODE, &g.code);   /* an empty body */
    curl_easy_cleanup(g.c);
    curl_slist_free_all(headers);
    if (cancel && *cancel) {
        *err = kCancelled;
        return false;
    }
    if (g.code && g.code != 200) {
        *err = dod3::trf("GitHub answered {1}", g.code);
        return false;
    }
    if (g.wrote_fail) {
        *err = dod3::tr("could not write the download");
        return false;
    }
    if (rc != CURLE_OK) {
        *err = g.started ? dod3::trf("the download stopped (error {1})", curl_easy_strerror(rc))
                         : dod3::trf("GitHub could not be reached (error {1})", curl_easy_strerror(rc));
        return false;
    }
    return true;
}
#endif

}  // namespace

/* ---- the release list ------------------------------------------------------------- */

bool version_newer(const std::string& a, const std::string& b)
{
    const Version x = parse_version(a), y = parse_version(b);
    for (size_t i = 0; i < std::max(x.nums.size(), y.nums.size()); i++) {
        const unsigned m = i < x.nums.size() ? x.nums[i] : 0, n = i < y.nums.size() ? y.nums[i] : 0;
        if (m != n) return m > n;
    }
    if (x.rank != y.rank) return x.rank > y.rank;
    return x.extra > y.extra;
}

bool pick_release(const std::string& json, const std::string& current, const char* asset_end, Release* out,
                  std::string* err)
{
    Json root;
    if (!json_parse(json, &root) || root.kind != Json::Arr) {
        if (err) *err = "GitHub's list of releases could not be read";
        return false;
    }
    bool any = false;
    for (const Json& r : root.a) {
        if (r.kind != Json::Obj) continue;
        const Json* draft = r.get("draft");
        if (draft && draft->kind == Json::Bool && draft->b) continue;
        const std::string tag = r.str("tag_name");
        if (tag.empty() || !version_newer(tag, current) || (any && !version_newer(tag, out->tag))) continue;
        const Json* assets = r.get("assets");
        if (!assets || assets->kind != Json::Arr) continue;
        for (const Json& a : assets->a) {
            const std::string name = a.str("name"), url = a.str("browser_download_url");
            std::string digest = a.str("digest");
            for (char& c : digest) c = (char)tolower((unsigned char)c);
            /* GitHub's own download link, a plain file name, and a SHA-256 to check it against */
            if (!ends_with(name, asset_end) || !safe_path(name) || name.find('/') != std::string::npos ||
                url.compare(0, 19, "https://github.com/") != 0 || digest.compare(0, 7, "sha256:") != 0 ||
                !is_hex64(digest.substr(7)))
                continue;
            const Json* size = a.get("size");
            Release rel;
            rel.tag = tag;
            rel.label = label_of(tag);
            rel.page = r.str("html_url");
            rel.notes = r.str("body");
            rel.date = r.str("published_at").substr(0, 10);
            rel.url = url;
            rel.name = name;
            rel.size = size && size->kind == Json::Num && size->n > 0 ? (uint64_t)size->n : 0;
            rel.sha256 = digest.substr(7);
            *out = rel;
            any = true;
            break;
        }
    }
    return any;
}

bool updates_by_other_launcher()
{
    const char* e = getenv("RECOMPLAUNCHER");
    return e && *e && strcmp(e, "0") != 0;
}

std::string update_current_version()
{
    const char* as = getenv("DOD3_UPDATE_AS");
    return as && *as ? as : DOD3_VERSION_STRING;
}

/* ---- the check ---------------------------------------------------------------------- */

void UpdateCheck::start()
{
    state = std::make_shared<State>();
    std::thread([st = state] {
        std::string json, err;
        bool read = false;
        if (const char* f = getenv("DOD3_UPDATE_API"); f && *f) {
            File in(fs::u8path(f), "rb");
            if (in.f) {
                char b[4096];
                for (size_t n; (n = fread(b, 1, sizeof b, in.f)) > 0;) json.append(b, n);
                read = true;
            } else {
                err = std::string("cannot read ") + f;
            }
        } else {
#if defined(_WIN32) || defined(__APPLE__)
            read = http_get(kReleasesApi, true,
                            [&](const uint8_t* p, size_t n) {
                                json.append((const char*)p, n);
                                return json.size() < (8u << 20);
                            },
                            nullptr, nullptr, nullptr, &err);
#else
            err = "not on this platform";
#endif
        }
        /* Each kind of build fetches its own download: "-win64.zip", or the NoAVX2 build's "-win64-NoAVX2.zip"
         * (gen/app_version.h). Neither name ends as the other does. */
        if (read) st->found = pick_release(json, update_current_version(), DOD3_UPDATE_ASSET, &st->release, &err);
        if (st->found)
            fprintf(stderr, "[update] %s is out (this is %s)\n", st->release.label.c_str(),
                    update_current_version().c_str());
        else
            fprintf(stderr, "[update] no newer release%s%s\n", err.empty() ? "" : ": ", err.c_str());
        st->error = err;
        st->finished = true;
    }).detach();
}

bool UpdateCheck::collect()
{
    if (!state || !state->finished) return false;
    found = state->found;
    release = state->release;
    error = state->error;
    state.reset();
    return true;
}

/* ---- the install ---------------------------------------------------------------------- */

UpdateJob::~UpdateJob()
{
    cancel = true;
    if (thread.joinable()) thread.join();
}

std::string UpdateJob::what() const
{
    switch (step.load()) {
    case kDownloading: return dod3::tr("Downloading");
    case kChecking: return dod3::tr("Checking the download");
    case kUnpacking: return dod3::tr("Unpacking");
    case kInstalling: return dod3::tr("Installing");
    default: return dod3::tr("Done");
    }
}

bool UpdateJob::collect()
{
    if (!thread.joinable() || !finished) return false;
    thread.join();
    return true;
}

void UpdateJob::start(const fs::path& dir, const Release& r)
{
    thread = std::thread([this, dir, r] {
        const auto fail = [&](const std::string& why) {
            std::error_code ec;
            fs::remove_all(work_of(dir), ec);   /* nothing of a failed try is kept: the download, the unpacked files */
            error = why;
            fprintf(stderr, "[update] failed: %s\n", why.c_str());
            finished = true;
        };
#if !defined(_WIN32) && !defined(__APPLE__)
        (void)dir;
        (void)r;
        fail(dod3::tr("Updates are installed this way on Windows only."));
#else
        std::error_code ec;
#ifdef __APPLE__
        if (const std::string why = mac_cannot_update(dir); !why.empty()) return fail(why);
#endif
        const fs::path work = work_of(dir), files = work / "files";
        fs::remove_all(files, ec);   /* a cancelled or failed attempt's */
        fs::create_directories(files, ec);
        if (ec) return fail(dod3::trf("Could not make the folder {1}.", dod3::utf8(files)));
        const uint64_t space = free_bytes(dir);
        if (space && r.size && space < r.size * 4)
            return fail(dod3::trf("Not enough space on the drive: the update needs about {1} MB while it is "
                                  "installed.",
                                  r.size * 4 >> 20));

        /* 1. the download, hashed as it is written */
        step = kDownloading;
        done = 0;
        total = r.size ? r.size : 1;
        const fs::path zip = work / r.name;
        Sha256 sha;
        uint64_t got = 0;
        {
            File out(zip, "wb");
            if (!out.f) return fail(dod3::trf("Could not write {1}.", dod3::utf8(zip)));
            const auto sink = [&](const uint8_t* p, size_t n) {
                sha.update(p, n);
                got += n;
                return fwrite(p, 1, n, out.f) == n;
            };
            std::string err;
            bool whole;
            if (const char* test = getenv("DOD3_UPDATE_ZIP"); test && *test) {   /* tests: a local file */
                File in(fs::u8path(test), "rb");
                whole = in.f != nullptr;
                std::vector<uint8_t> b(1 << 16);
                for (size_t n; whole && (n = fread(b.data(), 1, b.size(), in.f)) > 0;) {
                    whole = sink(b.data(), n) && !cancel;
                    done += n;
                }
                if (!whole) err = cancel ? kCancelled : dod3::trf("cannot read {1}", test);
            } else {
                whole = http_get(r.url, false, sink, &done, &total, &cancel, &err);
            }
            if (!whole)
                return fail(err == kCancelled ? dod3::tr("Cancelled") : dod3::trf("The download failed: {1}.", err));
        }

        /* 2. its size and hash, as GitHub lists them */
        step = kChecking;
        if (r.size && got != r.size)
            return fail(dod3::tr("The download is not the size GitHub lists for it. Nothing was installed."));
        if (sha.hex() != r.sha256)
            return fail(
                dod3::tr("The download does not match the SHA-256 GitHub lists for it. Nothing was installed."));

        /* 3. unpacked, every entry checked against its CRC-32 */
        step = kUnpacking;
        std::vector<ZipEntry> entries;
        std::string err;
        if (!zip_list(zip, &entries, &err)) return fail(dod3::trf("The download could not be unpacked: {1}.", err));
        /* the release's files sit in one folder named after it: its name is left off */
        std::string top;
        for (const ZipEntry& e : entries) {
            std::string n = e.name;
            std::replace(n.begin(), n.end(), '\\', '/');
            const size_t sl = n.find('/');
            const std::string first = sl == std::string::npos ? "" : n.substr(0, sl + 1);
            if (&e == &entries[0])
                top = first;
            else if (first != top)
                top.clear();
        }
        struct Item {
            const ZipEntry* e;
            std::string rel;
        };
        std::vector<Item> items;
        uint64_t packed = 0;
        bool has_exe = false;
#ifdef __APPLE__
        std::string bundle;   /* the app's folder in the download, "<name>.app" */
#endif
        for (const ZipEntry& e : entries) {
            /* names as Windows PowerShell's Compress-Archive writes them: '\' separated, so a folder's entry
             * ends in '\' (install/zip.h knows folders by a '/') */
            std::string n = e.name;
            std::replace(n.begin(), n.end(), '\\', '/');
            if (e.dir || n.empty() || n.back() == '/') continue;
            if (n.compare(0, top.size(), top) != 0) continue;
            const std::string rel = n.substr(top.size());
            if (!safe_path(rel))
                return fail(dod3::trf("The download names a file outside its folder ({1}). Nothing was installed.", n));
#ifdef __APPLE__
            /* only the app, whatever it is called in the download (the one installed keeps its own name) */
            const size_t sl = rel.find('/');
            if (sl == std::string::npos || !ends_with(rel.substr(0, sl), ".app")) continue;
            if (bundle.empty()) bundle = rel.substr(0, sl);
            if (rel.compare(0, sl, bundle) != 0) continue;
            has_exe |= rel == bundle + "/Contents/MacOS/dod3";
#else
            if (kept(rel, dir)) continue;
            has_exe |= rel == "dod3.exe";
#endif
            items.push_back({ &e, rel });
            packed += e.csize;
        }
#ifdef __APPLE__
        if (!has_exe) return fail(dod3::tr("The download has no Drakengard 3 Recompiled app. Nothing was installed."));
#else
        if (!has_exe) return fail(dod3::tr("The download has no dod3.exe. Nothing was installed."));
#endif
        done = 0;
        total = packed ? packed : 1;
        uint64_t before = 0;
        for (const Item& it : items) {
            if (!zip_extract(zip, *it.e, files / fs::u8path(it.rel),
                             [&](uint64_t n) {
                                 done = before + n;
                                 return !cancel;
                             },
                             &err))
                return fail(cancel ? dod3::tr("Cancelled")
                                   : dod3::trf("The download could not be unpacked ({1}): {2}.", it.rel, err));
#ifdef __APPLE__
            if (it.e->mode & 0777)   /* the program's x bit above all: a zip keeps it, a plain write does not */
                chmod((files / fs::u8path(it.rel)).c_str(), it.e->mode & 0777);
#endif
            before += it.e->csize;
        }
        fs::remove(zip, ec);

#ifdef __APPLE__
        /* 4. the app swapped in: the old one aside beside it (mac_old), the new one in its place, each a rename
         * in the one folder; a failure puts the old one back. The old one goes at the new version's first
         * start (update_cleanup). */
        step = kInstalling;
        done = 0;
        total = 1;
        const fs::path old = mac_old(dir), fresh = files / fs::u8path(bundle);
        fs::remove_all(old, ec);   /* an earlier update's, if its cleanup never ran */
        const std::string app_name = dir.filename().string();
        if (rename(dir.c_str(), old.c_str()) != 0)
            return fail(dod3::trf("{1} could not be replaced (is another program using it?). Every file was put "
                                  "back as it was.",
                                  app_name));
        if (rename(fresh.c_str(), dir.c_str()) != 0) {
            const bool back = rename(old.c_str(), dir.c_str()) == 0;
            changed = !back;
            return fail(back ? dod3::trf("{1} could not be replaced (is another program using it?). Every file was "
                                         "put back as it was.",
                                         app_name)
                             : dod3::trf("{1} could not be replaced (is another program using it?). Some files could "
                                         "not be put back: unzip the release over this folder to finish.",
                                         app_name));
        }
        done = 1;
        fs::remove_all(files, ec);
        fprintf(stderr, "[update] the app of %s installed\n", r.label.c_str());
#else
        /* 4. swapped in: the old file aside as <name>.old, the new one in its place; any failure puts back
         * every file swapped so far */
        step = kInstalling;
        done = 0;
        total = items.size();
        struct Swap {
            fs::path target;
            bool had;
        };
        std::vector<Swap> swapped;
        std::string failed;
        for (const Item& it : items) {
            const fs::path target = dir / fs::u8path(it.rel), old = fs::path(target.native() + L".old");
            fs::create_directories(target.parent_path(), ec);
            const bool had = fs::exists(target, ec);
            if (had && !move_file(target, old, true)) {
                failed = it.rel;
                break;
            }
            if (!move_file(files / fs::u8path(it.rel), target, false)) {
                if (had) move_file(old, target, true);
                failed = it.rel;
                break;
            }
            swapped.push_back({ target, had });
            done++;
        }
        if (!failed.empty()) {
            bool back = true;
            for (auto s = swapped.rbegin(); s != swapped.rend(); ++s) {
                const fs::path old = fs::path(s->target.native() + L".old");
                if (!DeleteFileW(s->target.c_str()) && s->had) back = false;
                if (s->had && !move_file(old, s->target, true)) back = false;
            }
            changed = !back;
            return fail(back ? dod3::trf("{1} could not be replaced (is another program using it?). Every file was put "
                                         "back as it was.",
                                         failed)
                             : dod3::trf("{1} could not be replaced (is another program using it?). Some files could "
                                         "not be put back: unzip the release over this folder to finish.",
                                         failed));
        }

        /* 5. what is left goes at the new version's first start (update_cleanup): the running program's .old
         * cannot be deleted while it runs */
        for (const Swap& s : swapped)
            if (s.had) fs::remove(fs::path(s.target.native() + L".old"), ec);
        fs::remove_all(files, ec);
        fprintf(stderr, "[update] %zu files of %s installed\n", items.size(), r.label.c_str());
#endif
        if (File f(work / kFromFile, "wb"); f.f) fputs(update_current_version().c_str(), f.f);
        step = kDone;
        ok = true;
        finished = true;
#endif
    });
}

/* ---- after an update -------------------------------------------------------------- */

bool update_cleanup(const fs::path& dir, std::string* from)
{
    std::error_code ec;
    if (dir.empty()) return false;   /* the Mac's dod3 run from a build folder, not the app */
    const fs::path work = work_of(dir);
    if (!fs::is_directory(work, ec)) return false;
    bool updated = false;
    if (File f(work / kFromFile, "rb"); f.f) {
        char b[64] = {};
        const size_t n = fread(b, 1, sizeof b - 1, f.f);
        *from = std::string(b, n);
        updated = true;
    }
    fs::remove(work / kFromFile, ec);   /* said once */
#ifdef __APPLE__
    /* the old app the update set aside, then the work folder */
    std::thread([dir, work] {
        std::error_code ec;
        fs::remove_all(mac_old(dir), ec);
        if (!ec) fs::remove_all(work, ec);
    }).detach();
    return updated;
#else
    /* <name>.old beside each file of the program's own folders (not the game's, not the saves): the files
     * the update set aside; and the files of kObsolete. Retried for a few seconds: the program that installed
     * it may still be closing. The work folder goes once none is left, so a later start tries again. */
    std::thread([dir, work] {
        bool left = true;
        for (int tries = 0; tries < 40 && left; tries++) {
            if (tries) std::this_thread::sleep_for(std::chrono::milliseconds(250));
            left = false;
            std::error_code walk, ec;
            for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, walk), end;
                 !walk && it != end; it.increment(walk)) {
                const fs::path p = it->path();
                if (it.depth() == 0 && it->is_directory(ec)) {
                    std::string n = dod3::utf8(p.filename());
                    for (char& c : n) c = (char)tolower((unsigned char)c);
                    if (n == "game" || n == "gamedata" || n == kWorkDir) it.disable_recursion_pending();
                    continue;
                }
                if (p.extension() != ".old" || !it->is_regular_file(ec)) continue;
                if (!fs::exists(fs::path(p).replace_extension(), ec)) continue;   /* only the copies an update set aside */
                if (!fs::remove(p, ec)) left = true;
            }
            for (const char* name : kObsolete) {
                const fs::path p = dir / name;
#ifdef _WIN32
                if (GetModuleHandleW(p.filename().c_str())) continue;   /* this program's own: not obsolete */
#endif
                if (fs::is_regular_file(p, ec) && !fs::remove(p, ec)) left = true;
            }
        }
        std::error_code ec;
        if (!left) fs::remove_all(work, ec);
    }).detach();
    return updated;
#endif
}

fs::path update_program_dir()
{
#ifdef _WIN32
    wchar_t exe[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    return fs::path(exe).parent_path();
#elif defined(__APPLE__)
    /* the app bundle, from <name>.app/Contents/MacOS/dod3; "" when this dod3 is not in one */
    char exe[PATH_MAX], real[PATH_MAX];
    uint32_t n = sizeof exe;
    if (_NSGetExecutablePath(exe, &n) != 0 || !realpath(exe, real)) return fs::path();
    const fs::path macos = fs::path(real).parent_path(), contents = macos.parent_path(), app = contents.parent_path();
    if (macos.filename() != "MacOS" || contents.filename() != "Contents" || app.extension() != ".app") return fs::path();
    return app;
#else
    return fs::path();
#endif
}

bool update_restart(const fs::path& dir)
{
#ifdef _WIN32
    const fs::path exe = dir / "dod3.exe";
    std::wstring cmd = L"\"" + exe.native() + L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#elif defined(__APPLE__)
    /* the new app's program, with this one's environment, as Windows' CreateProcess starts dod3.exe */
    const std::string exe = (dir / "Contents" / "MacOS" / "dod3").string();
    char* const argv[] = { const_cast<char*>(exe.c_str()), nullptr };
    pid_t pid;
    return posix_spawn(&pid, exe.c_str(), nullptr, nullptr, argv, environ) == 0;
#else
    (void)dir;
    return false;
#endif
}

void open_in_browser(const std::string& url)
{
    if (url.compare(0, 8, "https://") != 0) return;
#ifdef _WIN32
    ShellExecuteW(nullptr, L"open", wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
    char* const argv[] = { const_cast<char*>("/usr/bin/open"), const_cast<char*>(url.c_str()), nullptr };
    pid_t pid;
    posix_spawn(&pid, "/usr/bin/open", nullptr, nullptr, argv, environ);
#endif
}

}  // namespace dod3setup
