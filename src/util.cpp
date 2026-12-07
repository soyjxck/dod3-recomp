/* Small helpers shared by the port's sources: see util.h. */
#include "util.h"

#include <stdlib.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi.h>
#endif

extern "C" uint64_t dod3_now_us(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint64_t)(c.QuadPart / f.QuadPart) * 1000000ull +
           (uint64_t)(c.QuadPart % f.QuadPart) * 1000000ull / (uint64_t)f.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)ts.tv_nsec / 1000u;
#endif
}

#ifdef _WIN32
/* UTF-8 as UTF-16; false if `s` is not UTF-8 */
static bool wide_utf8(const char* s, std::wstring* out)
{
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, nullptr, 0);
    if (n <= 0) return false;
    out->resize((size_t)n);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, out->data(), n);
    out->resize((size_t)n - 1);
    return true;
}
#endif

extern "C" int dod3_setenv(const char* name, const char* value, int overwrite)
{
#ifdef _WIN32
    /* the CRT's _putenv_s: getenv, and so the runtime, sees it */
    if (!overwrite && getenv(name)) return 0;
    if (_putenv_s(name, value)) return -1;
    /* _putenv_s sets the process's environment too, as the ANSI code page
     * reads the bytes. A UTF-8 value (a path in dod3.ini) is set there as the
     * text it is, which dod3::env_path reads; getenv keeps the bytes. */
    for (const char* c = value; *c; c++)
        if ((unsigned char)*c >= 0x80) {
            std::wstring wn, wv;
            if (wide_utf8(name, &wn) && wide_utf8(value, &wv)) SetEnvironmentVariableW(wn.c_str(), wv.c_str());
            break;
        }
    return 0;
#else
    return setenv(name, value, overwrite);
#endif
}

extern "C" int dod3_unsetenv(const char* name)
{
#ifdef _WIN32
    return _putenv_s(name, "") ? -1 : 0;   /* an empty value removes it */
#else
    return unsetenv(name);
#endif
}

FILE* dod3::open_file(const std::filesystem::path& p, const char* mode)
{
#ifdef _WIN32
    wchar_t m[8] = {};
    for (int i = 0; i < 7 && mode[i]; i++) m[i] = (wchar_t)mode[i];
    return _wfopen(p.c_str(), m);
#else
    return fopen(p.c_str(), mode);
#endif
}

std::filesystem::path dod3::exe_path()
{
#ifdef _WIN32
    std::wstring w(MAX_PATH, L'\0');
    while (w.size() <= 32768) {
        const DWORD n = GetModuleFileNameW(nullptr, w.data(), (DWORD)w.size());
        if (n == 0) return {};
        if (n < w.size()) {
            w.resize(n);
            return std::filesystem::path(w);
        }
        w.resize(w.size() * 2);   /* cut short: a longer one */
    }
#endif
    return {};
}

std::filesystem::path dod3::env_path(const char* name)
{
#ifdef _WIN32
    std::wstring wn, v(MAX_PATH, L'\0');
    if (!wide_utf8(name, &wn)) return {};
    for (int i = 0; i < 4; i++) {
        const DWORD n = GetEnvironmentVariableW(wn.c_str(), v.data(), (DWORD)v.size());
        if (n == 0) return {};   /* unset or empty */
        if (n < v.size()) {
            v.resize(n);
            return std::filesystem::path(v);
        }
        v.resize(n);   /* the size it needs */
    }
    return {};
#else
    const char* v = getenv(name);
    return v && *v ? std::filesystem::u8path(v) : std::filesystem::path();
#endif
}

std::string dod3::error_text(const std::error_code& ec)
{
#ifdef _WIN32
    /* a system error: Windows' own text for it, in the display language, as UTF-8 */
    if (ec.category() == std::system_category()) {
        wchar_t* w = nullptr;
        DWORD n =
            FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                           nullptr, (DWORD)ec.value(), 0, (LPWSTR)&w, 0, nullptr);
        while (n && (w[n - 1] == L'\r' || w[n - 1] == L'\n' || w[n - 1] == L' ')) n--;
        std::string s;
        if (n) {
            s.resize((size_t)WideCharToMultiByte(CP_UTF8, 0, w, (int)n, nullptr, 0, nullptr, nullptr));
            WideCharToMultiByte(CP_UTF8, 0, w, (int)n, s.data(), (int)s.size(), nullptr, nullptr);
        }
        if (w) LocalFree(w);
        if (!s.empty()) return s;
    }
#endif
    return ec.message();
}

bool dod3::beside_exe(const char* name)
{
#ifdef _WIN32
    wchar_t path[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, path, (DWORD)(sizeof path / sizeof path[0]));
    std::error_code ec;
    return n && std::filesystem::exists(std::filesystem::path(std::wstring(path, n)).parent_path() / name, ec);
#else
    (void)name;
    return false;
#endif
}

bool dod3::nvidia_gpu()
{
#ifdef _WIN32
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&factory))) return false;
    bool found = false;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT i = 0; !found && factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; i++) {
        DXGI_ADAPTER_DESC1 d;
        found = SUCCEEDED(adapter->GetDesc1(&d)) && d.VendorId == 0x10DE && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE);
        adapter->Release();
    }
    factory->Release();
    return found;
#else
    return false;
#endif
}
