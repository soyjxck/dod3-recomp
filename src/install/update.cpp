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
#include <set>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#endif
#ifdef DOD3_UPDATE_LINUX
#include "install/targz.h"   /* the Linux release is a .tar.gz */
#include <dlfcn.h>           /* libcurl, loaded when it is first needed */
#include <mutex>
#include <spawn.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
extern char** environ;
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
#ifdef DOD3_UPDATE_ANDROID
#include <SDL3/SDL.h>
#include <jni.h>
#include <sys/statvfs.h>
#include <unistd.h>
extern "C" const char* dod3_linux_data_dir(void);
#endif

namespace dod3setup {

namespace {

const char kReleasesApi[] = "https://api.github.com/repos/soyjxck/dod3-recomp/releases?per_page=20";
[[maybe_unused]] const char kWorkDir[] = ".update";   /* Windows' and Linux's (work_of) */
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
    std::vector<std::string> keys;   /* an object's: keys[i] names vals[i] (a vector of pairs holding a Json would */
    std::vector<Json> vals;          /* need Json complete first with libstdc++) */

    const Json* get(const char* key) const;
    std::string str(const char* key) const;
};
const Json* Json::get(const char* key) const
{
    for (size_t i = 0; i < keys.size(); i++)
        if (keys[i] == key) return &vals[i];
    return nullptr;
}
std::string Json::str(const char* key) const
{
    const Json* j = get(key);
    return j && j->kind == Str ? j->s : std::string();
}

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
                        v->keys.push_back(std::move(k));
                        v->vals.emplace_back();
                        item = &v->vals.back();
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
[[maybe_unused]] bool kept(const std::string& rel, const fs::path& dir)   /* Windows' and Linux's */
{
    std::string l = rel;
    for (char& c : l) c = (char)tolower((unsigned char)c);
    if (!l.compare(0, 5, "game/") || !l.compare(0, 9, "gamedata/") || !l.compare(0, 8, ".update/")) return true;
    std::error_code ec;
    return (l == "dod3.ini" || l == "photomode_logo.png") && fs::exists(dir / l, ec);
}

/* The work folder: the download, the unpacked files, the version an update came from. Windows' and Linux's:
 * .update in the program's folder. The Mac's, where `dir` is the app bundle, is beside the app and hidden --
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

/* Where an update sets a file of the program's folder aside while it is replaced: <name>.old beside it
 * (Windows' and Linux's) */
[[maybe_unused]] fs::path old_of(const fs::path& p)
{
    fs::path o = p;
    o += ".old";
    return o;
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

bool delete_file(const fs::path& p)
{
    return DeleteFileW(p.c_str()) != 0;
}
#endif

#ifdef DOD3_UPDATE_LINUX
/* A rename: a running program can be renamed, and one replaced by another (its pages stay mapped). Without
 * `replace` a file already at `to` is left where it is. */
bool move_file(const fs::path& from, const fs::path& to, bool replace)
{
    if (!replace && access(to.c_str(), F_OK) == 0) return false;
    return rename(from.c_str(), to.c_str()) == 0;
}

bool delete_file(const fs::path& p)
{
    return unlink(p.c_str()) == 0;
}

/* libcurl, loaded when the first request is made rather than linked: a release's dod3 needs nothing from the
 * system but glibc, libstdc++ and zlib (tools/package_linux.sh), and the desktop distributions and SteamOS
 * have libcurl.so.4 (Debian's GnuTLS build as libcurl-gnutls.so.4). The names below are curl/curl.h's, so
 * http_get is the Mac's; the types and numbers are libcurl's ABI, unchanged since 7.x. */
typedef void CURL;
struct curl_slist {
    char* data;
    curl_slist* next;
};
typedef int64_t curl_off_t;
typedef int CURLcode;
typedef int CURLoption;
typedef int CURLINFO;
enum : int {
    CURLE_OK = 0,
    CURLOPT_LOW_SPEED_LIMIT = 19,
    CURLOPT_LOW_SPEED_TIME = 20,
    CURLOPT_NOPROGRESS = 43,
    CURLOPT_FOLLOWLOCATION = 52,
    CURLOPT_MAXREDIRS = 68,
    CURLOPT_CONNECTTIMEOUT = 78,
    CURLOPT_NOSIGNAL = 99,
    CURLOPT_WRITEDATA = 10001,
    CURLOPT_URL = 10002,
    CURLOPT_USERAGENT = 10018,
    CURLOPT_HTTPHEADER = 10023,
    CURLOPT_XFERINFODATA = 10057,
    CURLOPT_PROTOCOLS_STR = 10318,
    CURLOPT_REDIR_PROTOCOLS_STR = 10319,
    CURLOPT_WRITEFUNCTION = 20011,
    CURLOPT_XFERINFOFUNCTION = 20219,
    CURLINFO_RESPONSE_CODE = 0x200002,
    CURLINFO_CONTENT_LENGTH_DOWNLOAD_T = 0x60000F,
};
constexpr long CURL_GLOBAL_DEFAULT = 3;

struct LibCurl {
    CURLcode (*global_init)(long);
    CURL* (*easy_init)();
    CURLcode (*easy_setopt)(CURL*, CURLoption, ...);
    CURLcode (*easy_perform)(CURL*);
    CURLcode (*easy_getinfo)(CURL*, CURLINFO, ...);
    void (*easy_cleanup)(CURL*);
    const char* (*easy_strerror)(CURLcode);
    curl_slist* (*slist_append)(curl_slist*, const char*);
    void (*slist_free_all)(curl_slist*);
} g_curl;

/* libcurl loaded and set up, once; false (with `err`) when this system has none */
bool curl_ready(std::string* err)
{
    static std::once_flag once;
    static bool ok = false;
    std::call_once(once, [] {
        for (const char* name : { "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so" }) {
            void* lib = dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if (!lib) continue;
            const auto sym = [&](auto* fn, const char* s) {
                *fn = reinterpret_cast<std::remove_pointer_t<decltype(fn)>>(dlsym(lib, s));
                return *fn != nullptr;
            };
            if (sym(&g_curl.global_init, "curl_global_init") && sym(&g_curl.easy_init, "curl_easy_init") &&
                sym(&g_curl.easy_setopt, "curl_easy_setopt") && sym(&g_curl.easy_perform, "curl_easy_perform") &&
                sym(&g_curl.easy_getinfo, "curl_easy_getinfo") && sym(&g_curl.easy_cleanup, "curl_easy_cleanup") &&
                sym(&g_curl.easy_strerror, "curl_easy_strerror") && sym(&g_curl.slist_append, "curl_slist_append") &&
                sym(&g_curl.slist_free_all, "curl_slist_free_all")) {
                ok = g_curl.global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
                fprintf(stderr, "[update] %s%s\n", name, ok ? "" : ": curl_global_init failed");
                return;
            }
            dlclose(lib);
        }
        fprintf(stderr, "[update] no libcurl (libcurl.so.4) on this system\n");
    });
    if (!ok) *err = dod3::trf("GitHub could not be reached (error {1})", "libcurl.so.4");
    return ok;
}

CURL* curl_easy_init() { return g_curl.easy_init(); }
template <class T> CURLcode curl_easy_setopt(CURL* c, CURLoption o, T v) { return g_curl.easy_setopt(c, o, v); }
CURLcode curl_easy_perform(CURL* c) { return g_curl.easy_perform(c); }
template <class T> CURLcode curl_easy_getinfo(CURL* c, CURLINFO i, T* v) { return g_curl.easy_getinfo(c, i, v); }
void curl_easy_cleanup(CURL* c) { g_curl.easy_cleanup(c); }
const char* curl_easy_strerror(CURLcode e) { return g_curl.easy_strerror(e); }
curl_slist* curl_slist_append(curl_slist* l, const char* s) { return g_curl.slist_append(l, s); }
void curl_slist_free_all(curl_slist* l) { g_curl.slist_free_all(l); }
#endif

#ifdef __APPLE__
/* the system's libcurl, linked, set up once */
bool curl_ready(std::string*)
{
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    return true;
}
#endif

#if defined(__APPLE__) || defined(DOD3_UPDATE_LINUX)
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
    if (!curl_ready(err)) return false;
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

#ifdef DOD3_UPDATE_ANDROID
/* http_get's error when it was cancelled: a cancel is told from a failure by it; it is not what is shown */
const char kCancelled[] = "Cancelled";

bool jni_clear(JNIEnv* env, std::string* err)
{
    if (!env->ExceptionCheck()) return false;
    std::string text = "the Java call failed";
    if (jthrowable t = env->ExceptionOccurred()) {
        env->ExceptionClear();
        jclass tc = env->FindClass("java/lang/Throwable");
        if (tc) {
            jmethodID ts = env->GetMethodID(tc, "toString", "()Ljava/lang/String;");
            if (ts) {
                if (jstring s = (jstring)env->CallObjectMethod(t, ts)) {
                    if (const char* c = env->GetStringUTFChars(s, nullptr)) {
                        text = c;
                        env->ReleaseStringUTFChars(s, c);
                    }
                    env->DeleteLocalRef(s);
                }
            }
            env->DeleteLocalRef(tc);
        }
        env->DeleteLocalRef(t);
    } else {
        env->ExceptionClear();
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (err) *err = text;
    return true;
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
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    if (!env) {
        *err = dod3::trf("GitHub could not be reached (error {1})", "JNI");
        return false;
    }
    if (env->PushLocalFrame(64) != 0) {
        env->ExceptionClear();
        *err = dod3::trf("GitHub could not be reached (error {1})", "JNI");
        return false;
    }
    bool ok = false;
    jobject conn = nullptr;
    jobject stream = nullptr;
    jclass http = nullptr;
    auto cleanup = [&] {
        if (stream) {
            if (jclass is_cls = env->FindClass("java/io/InputStream")) {
                if (jmethodID close_m = env->GetMethodID(is_cls, "close", "()V"))
                    env->CallVoidMethod(stream, close_m);
            }
            env->ExceptionClear();
        }
        if (conn && http) {
            if (jmethodID disconnect = env->GetMethodID(http, "disconnect", "()V"))
                env->CallVoidMethod(conn, disconnect);
            env->ExceptionClear();
        }
        env->PopLocalFrame(nullptr);
    };

    jclass url_class = env->FindClass("java/net/URL");
    jmethodID url_ctor = url_class ? env->GetMethodID(url_class, "<init>", "(Ljava/lang/String;)V") : nullptr;
    jmethodID open = url_class ? env->GetMethodID(url_class, "openConnection", "()Ljava/net/URLConnection;") : nullptr;
    std::string jerr;
    if (!url_ctor || !open || jni_clear(env, &jerr)) {
        *err = dod3::trf("GitHub could not be reached (error {1})", jerr.empty() ? "URL" : jerr);
        cleanup();
        return false;
    }
    jstring jurl = env->NewStringUTF(url.c_str());
    jobject url_obj = jurl ? env->NewObject(url_class, url_ctor, jurl) : nullptr;
    if (jurl) env->DeleteLocalRef(jurl);
    if (!url_obj || jni_clear(env, &jerr)) {
        *err = dod3::trf("GitHub could not be reached (error {1})", jerr.empty() ? "URL" : jerr);
        cleanup();
        return false;
    }
    conn = env->CallObjectMethod(url_obj, open);
    env->DeleteLocalRef(url_obj);
    if (!conn || jni_clear(env, &jerr)) {
        *err = dod3::trf("GitHub could not be reached (error {1})", jerr.empty() ? "openConnection" : jerr);
        cleanup();
        return false;
    }

    http = env->FindClass("java/net/HttpURLConnection");
    jclass uconn = env->FindClass("java/net/URLConnection");
    if (!http || !uconn || jni_clear(env, &jerr)) {
        *err = dod3::trf("GitHub could not be reached (error {1})", jerr.empty() ? "HttpURLConnection" : jerr);
        cleanup();
        return false;
    }
    if (jmethodID m = env->GetMethodID(http, "setConnectTimeout", "(I)V")) env->CallVoidMethod(conn, m, 15000);
    if (jmethodID m = env->GetMethodID(http, "setReadTimeout", "(I)V")) env->CallVoidMethod(conn, m, 30000);
    if (jmethodID m = env->GetMethodID(http, "setInstanceFollowRedirects", "(Z)V"))
        env->CallVoidMethod(conn, m, JNI_TRUE);
    if (jmethodID set_prop = env->GetMethodID(uconn, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V")) {
        auto set_hdr = [&](const char* k, const char* v) {
            jstring jk = env->NewStringUTF(k);
            jstring jv = env->NewStringUTF(v);
            if (jk && jv) env->CallVoidMethod(conn, set_prop, jk, jv);
            if (jk) env->DeleteLocalRef(jk);
            if (jv) env->DeleteLocalRef(jv);
        };
        std::string agent = std::string("dod3-recomp/") + DOD3_VERSION_STRING;
        std::replace(agent.begin(), agent.end(), ' ', '-');
        set_hdr("User-Agent", agent.c_str());
        if (api) {
            set_hdr("Accept", "application/vnd.github+json");
            set_hdr("X-GitHub-Api-Version", "2022-11-28");
        }
    }
    if (jni_clear(env, &jerr)) {
        *err = dod3::trf("GitHub could not be reached (error {1})", jerr);
        cleanup();
        return false;
    }

    jmethodID get_code = env->GetMethodID(http, "getResponseCode", "()I");
    if (!get_code || jni_clear(env, &jerr)) {
        *err = dod3::trf("GitHub could not be reached (error {1})", jerr.empty() ? "getResponseCode" : jerr);
        cleanup();
        return false;
    }
    const jint code = env->CallIntMethod(conn, get_code);
    if (jni_clear(env, &jerr)) {
        *err = dod3::trf("GitHub could not be reached (error {1})", jerr);
        cleanup();
        return false;
    }
    if (code != 200) {
        *err = dod3::trf("GitHub answered {1}", (int)code);
        cleanup();
        return false;
    }

    if (total) {
        if (jmethodID get_len = env->GetMethodID(http, "getContentLengthLong", "()J")) {
            const jlong l = env->CallLongMethod(conn, get_len);
            if (l > 0) *total = (uint64_t)l;
            env->ExceptionClear();
        }
    }
    jmethodID get_in = env->GetMethodID(http, "getInputStream", "()Ljava/io/InputStream;");
    stream = get_in ? env->CallObjectMethod(conn, get_in) : nullptr;
    if (!stream || jni_clear(env, &jerr)) {
        *err = dod3::trf("GitHub could not be reached (error {1})", jerr.empty() ? "getInputStream" : jerr);
        cleanup();
        return false;
    }
    jclass is_class = env->FindClass("java/io/InputStream");
    jmethodID read = is_class ? env->GetMethodID(is_class, "read", "([B)I") : nullptr;
    jbyteArray buf = read ? env->NewByteArray(65536) : nullptr;
    if (!buf || jni_clear(env, &jerr)) {
        *err = dod3::trf("the download stopped (error {1})", jerr.empty() ? "buffer" : jerr);
        cleanup();
        return false;
    }

    std::vector<uint8_t> chunk(65536);
    for (;;) {
        if (cancel && *cancel) {
            *err = kCancelled;
            break;
        }
        const jint n = env->CallIntMethod(stream, read, buf);
        if (jni_clear(env, &jerr)) {
            *err = dod3::trf("the download stopped (error {1})", jerr);
            break;
        }
        if (n < 0) {
            ok = true;
            break;
        }
        if (n == 0) continue;
        env->GetByteArrayRegion(buf, 0, n, reinterpret_cast<jbyte*>(chunk.data()));
        if (!sink(chunk.data(), (size_t)n)) {
            *err = dod3::tr("could not write the download");
            break;
        }
        if (got) *got += (uint64_t)n;
    }
    cleanup();
    return ok;
}

int android_install_apk(const fs::path& apk)
{
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    if (!env) return -2;
    if (env->PushLocalFrame(16) != 0) {
        env->ExceptionClear();
        return -2;
    }
    int rc = -2;
    jobject act = (jobject)SDL_GetAndroidActivity();
    if (act) {
        jclass cls = env->GetObjectClass(act);
        jmethodID mid = cls ? env->GetStaticMethodID(cls, "installApk", "(Ljava/lang/String;)I") : nullptr;
        if (mid) {
            const std::string path = dod3::utf8(apk);
            jstring jpath = env->NewStringUTF(path.c_str());
            if (jpath) rc = (int)env->CallStaticIntMethod(cls, mid, jpath);
        }
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            rc = -2;
        }
    }
    env->PopLocalFrame(nullptr);
    return rc;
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
#if defined(_WIN32) || defined(__APPLE__) || defined(DOD3_UPDATE_LINUX) || defined(DOD3_UPDATE_ANDROID)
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

#ifdef DOD3_UPDATE_ANDROID
/* The Android callback can arrive before the download thread returns, or after
 * the launcher has closed. Never keep a pointer to a job on the Java side. */
struct InstallResult {
    int session;
    bool success;
    bool cancelled;
};
static std::atomic<InstallResult> install_result{ { -1, false, false } };

extern "C" JNIEXPORT void JNICALL Java_io_github_soyjxck_dod3recomp_Dod3Activity_nativeInstallResult(
    JNIEnv*, jclass, jint session, jboolean success, jboolean cancelled)
{
    install_result.store({ session, success == JNI_TRUE, cancelled == JNI_TRUE });
}
#endif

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
#ifdef DOD3_UPDATE_ANDROID
    if (thread.joinable()) {
        if (!finished) return false;
        thread.join();
        if (step != kAwaitingInstaller) return true;   /* download, permission or handoff failed */
    }
    if (step != kAwaitingInstaller) return false;
    const auto result = install_result.load();
    if (result.session != install_session) return false;
    step = kDone;
    ok = result.success;
    if (!ok) {
        cancel = result.cancelled;
        error = cancel ? dod3::tr("Cancelled") : dod3::tr("Android could not install the update. Try again.");
        std::error_code ec;
        const auto dir = update_program_dir();
        if (!dir.empty()) fs::remove(work_of(dir) / kFromFile, ec);
    }
#else
    if (!thread.joinable() || !finished) return false;
    thread.join();
#endif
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
#if !defined(_WIN32) && !defined(__APPLE__) && !defined(DOD3_UPDATE_LINUX) && !defined(DOD3_UPDATE_ANDROID)
        (void)dir;
        (void)r;
        fail(dod3::tr("Updates are installed this way on Windows only."));
#else
        std::error_code ec;
#ifdef __APPLE__
        if (const std::string why = mac_cannot_update(dir); !why.empty()) return fail(why);
#endif
#ifdef DOD3_UPDATE_ANDROID
        const fs::path work = work_of(dir);
        fs::remove_all(work, ec);
        fs::create_directories(work, ec);
        if (ec) return fail(dod3::trf("Could not make the folder {1}.", dod3::utf8(work)));
        const uint64_t space = free_bytes(dir);
        const uint64_t need = r.size * 2 + (32ull << 20);
#else
        const fs::path work = work_of(dir), files = work / "files";
        fs::remove_all(files, ec);   /* a cancelled or failed attempt's */
        fs::create_directories(files, ec);
        if (ec) return fail(dod3::trf("Could not make the folder {1}.", dod3::utf8(files)));
        const uint64_t space = free_bytes(dir);
        const uint64_t need = r.size * 4;
#endif
        if (space && r.size && space < need)
            return fail(dod3::trf("Not enough space on the drive: the update needs about {1} MB while it is "
                                  "installed.",
                                  need >> 20));

        /* 1. the download, hashed as it is written */
        step = kDownloading;
        done = 0;
        total = r.size ? r.size : 1;
#ifdef DOD3_UPDATE_ANDROID
        const fs::path zip = work / "update.apk";
#else
        const fs::path zip = work / r.name;
#endif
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

#ifdef DOD3_UPDATE_ANDROID
        /* 3. hand the verified APK to Android's PackageInstaller */
        step = kInstalling;
        done = 0;
        total = 1;
        if (File f(work / kFromFile, "wb"); f.f) fputs(update_current_version().c_str(), f.f);
        install_session = android_install_apk(zip);
        fs::remove(zip, ec);   /* A committed session has its own copy. */
        if (install_session >= 0) {
            done = 1;
            fprintf(stderr, "[update] APK of %s handed to Android installer\n", r.label.c_str());
            step = kAwaitingInstaller;
            finished = true;
        } else {
            fs::remove(work / kFromFile, ec);
            ok = false;
            error = install_session == -1
                        ? dod3::tr("Allow installing updates for this app in Android Settings, then try again.")
                        : dod3::tr("Could not launch the Android package installer.");
            fprintf(stderr, "[update] installApk returned %d\n", install_session);
            finished = true;
        }
#else
        /* 3. unpacked: a zip's entries each checked against its CRC-32 (install/zip.h), Linux's .tar.gz against
         * gzip's (install/targz.h) */
        step = kUnpacking;
        struct Entry {
            std::string name;
            bool dir;
            uint64_t bytes;   /* of the archive, for the progress: a zip entry's packed size, a tar entry's own */
            uint32_t mode;    /* its Unix mode, 0 when it has none */
        };
        std::vector<Entry> all;
        std::string err;
#ifdef DOD3_UPDATE_LINUX
        /* read twice, the list and then the files: each pass is half the progress, in the archive's bytes */
        done = 0;
        total = got ? got : 1;
        if (!targz_read(
                zip,
                [&](const TarEntry& e) {
                    if (e.file || e.dir) all.push_back({ e.name, e.dir, e.size, e.mode });
                    return fs::path();
                },
                [&](uint64_t n) {
                    done = std::min(n, got) / 2;
                    return !cancel;
                },
                &err))
            return fail(cancel ? dod3::tr("Cancelled") : dod3::trf("The download could not be unpacked: {1}.", err));
#else
        std::vector<ZipEntry> entries;
        if (!zip_list(zip, &entries, &err)) return fail(dod3::trf("The download could not be unpacked: {1}.", err));
        for (const ZipEntry& e : entries) all.push_back({ e.name, e.dir, e.csize, e.mode });
#endif
        /* the release's files sit in one folder named after it: its name is left off */
        std::string top;
        for (const Entry& e : all) {
            std::string n = e.name;
            std::replace(n.begin(), n.end(), '\\', '/');
            const size_t sl = n.find('/');
            const std::string first = sl == std::string::npos ? "" : n.substr(0, sl + 1);
            if (&e == &all[0])
                top = first;
            else if (first != top)
                top.clear();
        }
        struct Item {
            size_t at;   /* in all */
            std::string rel;
        };
        std::vector<Item> items;
        std::set<std::string> named;   /* a file the archive names twice is taken once: its old copy is set aside once */
        [[maybe_unused]] uint64_t packed = 0;   /* the zip's progress (Linux's: the .tar.gz's length) */
        bool has_exe = false;
#ifdef __APPLE__
        std::string bundle;   /* the app's folder in the download, "<name>.app" */
#endif
        for (size_t i = 0; i < all.size(); i++) {
            /* names as Windows PowerShell's Compress-Archive writes them: '\' separated, so a folder's entry
             * ends in '\' (install/zip.h knows folders by a '/') */
            std::string n = all[i].name;
            std::replace(n.begin(), n.end(), '\\', '/');
            if (all[i].dir || n.empty() || n.back() == '/') continue;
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
#elif defined(DOD3_UPDATE_LINUX)
            if (kept(rel, dir)) continue;
            has_exe |= rel == "dod3";
#else
            if (kept(rel, dir)) continue;
            has_exe |= rel == "dod3.exe";
#endif
            if (!named.insert(rel).second) continue;
            items.push_back({ i, rel });
            packed += all[i].bytes;
        }
#ifdef __APPLE__
        if (!has_exe) return fail(dod3::tr("The download has no Drakengard 3 Recompiled app. Nothing was installed."));
#elif defined(DOD3_UPDATE_LINUX)
        if (!has_exe) return fail(dod3::tr("The download has no dod3. Nothing was installed."));
#else
        if (!has_exe) return fail(dod3::tr("The download has no dod3.exe. Nothing was installed."));
#endif
#ifdef DOD3_UPDATE_LINUX
        /* the second pass through the archive, each file wanted written to its place as it comes */
        std::unordered_map<std::string, std::string> rel_of;   /* the archive's name: where it goes */
        for (const Item& it : items) rel_of[all[it.at].name] = it.rel;
        if (!targz_read(
                zip,
                [&](const TarEntry& e) {
                    const auto f = e.file ? rel_of.find(e.name) : rel_of.end();
                    return f == rel_of.end() ? fs::path() : files / fs::u8path(f->second);
                },
                [&](uint64_t n) {
                    done = got / 2 + std::min(n, got) / 2;
                    return !cancel;
                },
                &err))
            return fail(cancel ? dod3::tr("Cancelled") : dod3::trf("The download could not be unpacked: {1}.", err));
        for (const Item& it : items)   /* the program's x bit above all */
            if (all[it.at].mode & 0777) chmod((files / fs::u8path(it.rel)).c_str(), all[it.at].mode & 0777);
#else
        done = 0;
        total = packed ? packed : 1;
        uint64_t before = 0;
        for (const Item& it : items) {
            if (!zip_extract(zip, entries[it.at], files / fs::u8path(it.rel),
                             [&](uint64_t n) {
                                 done = before + n;
                                 return !cancel;
                             },
                             &err))
                return fail(cancel ? dod3::tr("Cancelled")
                                   : dod3::trf("The download could not be unpacked ({1}): {2}.", it.rel, err));
#ifdef __APPLE__
            if (all[it.at].mode & 0777)   /* the program's x bit above all: a zip keeps it, a plain write does not */
                chmod((files / fs::u8path(it.rel)).c_str(), all[it.at].mode & 0777);
#endif
            before += all[it.at].bytes;
        }
#endif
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
        bool back = true;   /* every file as it was, once a failure is undone */
        for (const Item& it : items) {
            const fs::path target = dir / fs::u8path(it.rel), old = old_of(target);
            fs::create_directories(target.parent_path(), ec);
            const bool had = fs::exists(target, ec);
            if (had && !move_file(target, old, true)) {
                failed = it.rel;
                break;
            }
            if (!move_file(files / fs::u8path(it.rel), target, false)) {
                if (had && !move_file(old, target, true)) back = false;
                failed = it.rel;
                break;
            }
            swapped.push_back({ target, had });
            done++;
        }
        if (!failed.empty()) {
            for (auto s = swapped.rbegin(); s != swapped.rend(); ++s) {
                const fs::path old = old_of(s->target);
                if (!delete_file(s->target) && s->had) back = false;
                if (s->had && !move_file(old, s->target, true)) back = false;
            }
            changed = !back;
            if (back)
                return fail(dod3::trf("{1} could not be replaced (is another program using it?). Every file was put "
                                      "back as it was.",
                                      failed));
#ifdef DOD3_UPDATE_LINUX
            return fail(dod3::trf("{1} could not be replaced (is another program using it?). Some files could not be "
                                  "put back: unpack the release over this folder to finish.",
                                  failed));
#else
            return fail(dod3::trf("{1} could not be replaced (is another program using it?). Some files could not be "
                                  "put back: unzip the release over this folder to finish.",
                                  failed));
#endif
        }

        /* 5. what is left goes at the new version's first start (update_cleanup): the running program's .old
         * cannot be deleted while it runs */
        for (const Swap& s : swapped)
            if (s.had) fs::remove(old_of(s.target), ec);
        fs::remove_all(files, ec);
        fprintf(stderr, "[update] %zu files of %s installed\n", items.size(), r.label.c_str());
#endif
        if (File f(work / kFromFile, "wb"); f.f) fputs(update_current_version().c_str(), f.f);
        step = kDone;
        ok = true;
        finished = true;
#endif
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
        std::string saved(b, n);
        while (!saved.empty() && (saved.back() == '\n' || saved.back() == '\r')) saved.pop_back();
#ifdef DOD3_UPDATE_ANDROID
        if (!saved.empty() && saved != update_current_version()) {
            *from = saved;
            updated = true;
        }
#else
        *from = saved;
        updated = true;
#endif
    }
    fs::remove(work / kFromFile, ec);   /* said once */
#if defined(__APPLE__) || defined(DOD3_UPDATE_LINUX) || defined(DOD3_UPDATE_ANDROID)
    /* the Mac's old app the update set aside, then the work folder. Linux's .old files went as the update
     * ended (a running program's file can be removed there), so nothing else is looked for: the program's
     * folder may be one the player shares with other things. Android's work folder holds update.apk. */
    std::thread([dir, work] {
        std::error_code ec;
#ifdef __APPLE__
        fs::remove_all(mac_old(dir), ec);
        if (ec) return;
#else
        (void)dir;
#endif
        fs::remove_all(work, ec);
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
#elif defined(DOD3_UPDATE_LINUX)
    /* the folder dod3 runs from, when it is a release's -- it has the release's dod3.default.ini, which a build
     * folder has not -- and can be written; "" otherwise (a build folder, or an install a package manager
     * looks after) */
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    if (ec || exe.empty()) return fs::path();
    const fs::path dir = exe.parent_path();
    if (!fs::is_regular_file(dir / "dod3.default.ini", ec) || access(dir.c_str(), W_OK) != 0) return fs::path();
    return dir;
#elif defined(DOD3_UPDATE_ANDROID)
    const char* data = dod3_linux_data_dir();
    return data && *data ? fs::u8path(data) : fs::path();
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
#elif defined(__APPLE__) || defined(DOD3_UPDATE_LINUX)
    /* the new program (the Mac's in the new app), with this one's environment, as Windows' CreateProcess starts
     * dod3.exe */
#ifdef __APPLE__
    const std::string exe = (dir / "Contents" / "MacOS" / "dod3").string();
#else
    const std::string exe = (dir / "dod3").string();
#endif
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
#elif defined(DOD3_UPDATE_LINUX)
    char* const argv[] = { const_cast<char*>("xdg-open"), const_cast<char*>(url.c_str()), nullptr };
    pid_t pid;
    posix_spawnp(&pid, "xdg-open", nullptr, nullptr, argv, environ);
#elif defined(DOD3_UPDATE_ANDROID)
    SDL_OpenURL(url.c_str());
#endif
}

}  // namespace dod3setup
