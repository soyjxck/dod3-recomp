/* Small helpers shared by the port's sources: see util.h. */
#include "util.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <string>
#include <thread>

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

/* ---- the machine, for the log ([system]) ----------------------------------
 * What a player's report needs and rarely says, written by the game at the
 * start (src/main.cpp): the system and its version (Wine/Proton under Linux
 * too), the processor and its thread count, AVX2 where it is an x86, and the
 * memory. The renderers write the GPU and its driver. */
#if (defined(__x86_64__) || defined(_M_X64)) && !defined(PS3RECOMP_HOST_CONSOLE)
#ifdef _WIN32
#include <intrin.h>
#else
#include <cpuid.h>
#endif
static void sys_cpuid(unsigned leaf, unsigned r[4])
{
#ifdef _WIN32
    int x[4];
    __cpuidex(x, (int)leaf, 0);
    for (int i = 0; i < 4; i++) r[i] = (unsigned)x[i];
#else
    r[0] = r[1] = r[2] = r[3] = 0;
    __get_cpuid_count(leaf, 0, &r[0], &r[1], &r[2], &r[3]);
#endif
}
static std::string sys_cpu_name(bool* avx2)
{
    unsigned r[4];
    sys_cpuid(0x80000000u, r);
    std::string name;
    if (r[0] >= 0x80000004u) {
        char b[49] = {};
        for (unsigned i = 0; i < 3; i++) {
            sys_cpuid(0x80000002u + i, r);
            memcpy(b + 16 * i, r, 16);
        }
        name = b;
        while (!name.empty() && name.front() == ' ') name.erase(0, 1);
        while (!name.empty() && name.back() == ' ') name.pop_back();
    }
    unsigned r1[4], r7[4] = {};
    sys_cpuid(0, r1);
    const unsigned top = r1[0];
    sys_cpuid(1, r1);
    if (top >= 7) sys_cpuid(7, r7);
    /* the processor's AVX2 and the system saving its registers (OSXSAVE) */
    *avx2 = (r7[1] & (1u << 5)) && (r1[2] & (1u << 27)) && (r1[2] & (1u << 12));
    return name.empty() ? "an x86-64 processor" : name;
}
#endif

#if defined(__linux__) && !defined(PS3RECOMP_HOST_CONSOLE)
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <fstream>
#ifdef __ANDROID__
#include <sys/system_properties.h>
static std::string sys_prop(const char* key)
{
    char v[PROP_VALUE_MAX] = {};
    __system_property_get(key, v);
    return v;
}
#endif
/* "key" of a /proc or /etc file's "key=value" / "key : value" lines */
static std::string sys_file_value(const char* path, const char* key)
{
    std::ifstream f(path);
    std::string line;
    const size_t kl = strlen(key);
    while (std::getline(f, line)) {
        if (line.compare(0, kl, key) != 0) continue;
        size_t at = kl;
        while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) at++;
        if (at < line.size() && (line[at] == '=' || line[at] == ':')) at++;
        while (at < line.size() && line[at] == ' ') at++;
        std::string v = line.substr(at);
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        return v;
    }
    return "";
}
#endif

#ifdef __APPLE__
#include <sys/sysctl.h>
static std::string sys_ctl(const char* name)
{
    char b[256] = {};
    size_t n = sizeof b - 1;
    if (sysctlbyname(name, b, &n, nullptr, 0) != 0) return "";
    return b;
}
#endif

void dod3::log_system(const char* build)
{
    std::string os, cpu, os_extra;
    bool x86 = false, avx2 = false;
    /* cpuid on a desktop only: a console's processor is known, and its
     * system's handling of the instruction has not been tried */
#if (defined(__x86_64__) || defined(_M_X64)) && !defined(PS3RECOMP_HOST_CONSOLE)
    x86 = true;
    cpu = sys_cpu_name(&avx2);
#endif
    double mem_gb = 0.0, free_gb = 0.0;
#ifdef _WIN32
    {
        typedef LONG(WINAPI * RtlGetVersionFn)(OSVERSIONINFOW*);
        typedef const char*(CDECL * WineVersionFn)(void);
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        OSVERSIONINFOW v = {};
        v.dwOSVersionInfoSize = sizeof v;
        if (RtlGetVersionFn f = nt ? (RtlGetVersionFn)(void*)GetProcAddress(nt, "RtlGetVersion") : nullptr) f(&v);
        char product[128] = "", display[32] = "";
        DWORD n = sizeof product, ubr = 0, ubr_n = sizeof ubr;
        RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "ProductName", RRF_RT_REG_SZ,
                     nullptr, product, &n);
        n = sizeof display;
        RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "DisplayVersion",
                     RRF_RT_REG_SZ, nullptr, display, &n);
        RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "UBR", RRF_RT_REG_DWORD,
                     nullptr, &ubr, &ubr_n);
        std::string name = product[0] ? product : "Windows";
        /* Windows 11 still names itself Windows 10 there */
        if (v.dwBuildNumber >= 22000 && name.compare(0, 10, "Windows 10") == 0) name.replace(8, 2, "11");
        char b[256];
        snprintf(b, sizeof b, "%s%s%s (%lu.%lu.%lu.%lu)", name.c_str(), display[0] ? " " : "", display,
                 (unsigned long)v.dwMajorVersion, (unsigned long)v.dwMinorVersion, (unsigned long)v.dwBuildNumber,
                 (unsigned long)ubr);
        os = b;
        /* the Windows download run by Wine or Proton (a Steam Deck, Linux) */
        if (WineVersionFn w = nt ? (WineVersionFn)(void*)GetProcAddress(nt, "wine_get_version") : nullptr)
            os += std::string(", under Wine ") + w();
        MEMORYSTATUSEX m = {};
        m.dwLength = sizeof m;
        if (GlobalMemoryStatusEx(&m)) {
            mem_gb = (double)m.ullTotalPhys / 1073741824.0;
            free_gb = (double)m.ullAvailPhys / 1073741824.0;
        }
        /* the displays: a window that opens on the wrong one, a refresh rate
         * the frame pacing does not expect (several displays, #28) */
        std::string shown;
        int count = 0;
        DISPLAY_DEVICEW dd = {};
        dd.cb = sizeof dd;
        for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); i++, dd.cb = sizeof dd) {
            if (!(dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
            DEVMODEW dm = {};
            dm.dmSize = sizeof dm;
            if (!EnumDisplaySettingsW(dd.DeviceName, ENUM_CURRENT_SETTINGS, &dm)) continue;
            char one[96];
            snprintf(one, sizeof one, "%s%lux%lu at %lu Hz%s", count ? ", " : "", (unsigned long)dm.dmPelsWidth,
                     (unsigned long)dm.dmPelsHeight, (unsigned long)dm.dmDisplayFrequency,
                     (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) ? " (main)" : "");
            shown += one;
            count++;
        }
        if (count) os_extra = "displays: " + shown;
    }
#elif defined(__APPLE__)
    os = "macOS " + sys_ctl("kern.osproductversion") + " (" + sys_ctl("hw.model") + ")";
    cpu = sys_ctl("machdep.cpu.brand_string");
    {
        uint64_t bytes = 0;
        size_t n = sizeof bytes;
        if (sysctlbyname("hw.memsize", &bytes, &n, nullptr, 0) == 0) mem_gb = (double)bytes / 1073741824.0;
    }
#elif defined(__SWITCH__)
    os = "Nintendo Switch";
#elif defined(__PROSPERO__)
    os = "PlayStation 5";
    cpu = "AMD Zen 2 (the console's)";
#elif defined(__ORBIS__)
    os = "PlayStation 4";
#elif defined(PS3RECOMP_HOST_CONSOLE)
    os = "a console build";
#elif defined(__linux__)
    {
        struct utsname u = {};
        uname(&u);
#ifdef __ANDROID__
        os = "Android " + sys_prop("ro.build.version.release") + " (API " + sys_prop("ro.build.version.sdk") + "), " +
             sys_prop("ro.product.manufacturer") + " " + sys_prop("ro.product.model");
        const std::string soc = sys_prop("ro.soc.model");
        if (!soc.empty()) cpu = soc;
#else
        os = sys_file_value("/etc/os-release", "PRETTY_NAME");
        if (os.empty()) os = "Linux";
        os += std::string(", kernel ") + u.release;
        if (const char* deck = getenv("SteamDeck"))
            if (deck[0] == '1') os += ", Steam Deck";
#endif
        if (cpu.empty()) cpu = sys_file_value("/proc/cpuinfo", "model name");
        if (cpu.empty()) cpu = sys_file_value("/proc/cpuinfo", "Hardware");
        if (cpu.empty()) cpu = u.machine;
        const std::string total = sys_file_value("/proc/meminfo", "MemTotal"),
                          avail = sys_file_value("/proc/meminfo", "MemAvailable");
        mem_gb = atof(total.c_str()) / 1048576.0;   /* kB */
        free_gb = atof(avail.c_str()) / 1048576.0;
    }
#endif
    if (os.empty()) os = "an unknown system";
    if (cpu.empty()) cpu = "an unknown processor";
    const unsigned threads = std::thread::hardware_concurrency();
    fprintf(stderr, "[system] %s\n", os.c_str());
    if (!os_extra.empty()) fprintf(stderr, "[system] %s\n", os_extra.c_str());
    fprintf(stderr, "[system] CPU: %s, %u threads%s%s%s\n", cpu.c_str(), threads,
            x86 ? (avx2 ? ", AVX2" : ", no AVX2") : "", build && *build ? "; " : "", build ? build : "");
    if (mem_gb > 0.0) {
        if (free_gb > 0.0)
            fprintf(stderr, "[system] memory: %.1f GB, %.1f GB free\n", mem_gb, free_gb);
        else
            fprintf(stderr, "[system] memory: %.1f GB\n", mem_gb);
    }
}
