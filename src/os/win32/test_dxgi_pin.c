/* dod3_pin_system_dxgi (src/os/win32/dxgi_pin.h): Windows' own dxgi.dll is
 * not a proxy, a file beside the game is, and pinning loads System32's
 * dxgi.dll unless a proxy is already mapped. No GPU.
 *
 *   cl /nologo /W4 /I src\os\win32 /Fe:test_dxgi_pin.exe src\os\win32\test_dxgi_pin.c
 *   cl /nologo /LD /Fe:proxy\dxgi.dll src\os\win32\foreign_dxgi_standin.c
 *   test_dxgi_pin.exe
 *   test_dxgi_pin.exe --foreign proxy\dxgi.dll
 *   test_dxgi_pin.exe --saved
 *
 * --saved is the default start: dod3.ini says vulkan, the environment does
 * not, and the pin runs before dxgi.dll is loaded by name (the launcher's
 * Direct3D 12 window). --foreign is a proxy that was mapped before that pin.
 */
#include "dxgi_pin.h"

#include <stdio.h>
#include <string.h>

static int g_failures;

static void check(int cond, const char* what)
{
    if (cond) printf("[PASS] %s\n", what);
    else {
        printf("[FAIL] %s\n", what);
        g_failures++;
    }
}

static void path_tests(void)
{
    check(dod3_dxgi_path_foreign(NULL, L"C:\\Windows\\System32") == 0,
          "no module is not a proxy");
    check(dod3_dxgi_path_foreign(L"", L"C:\\Windows\\System32") == 0,
          "an empty path is not a proxy");
    check(dod3_dxgi_path_foreign(L"C:\\Windows\\System32\\dxgi.dll", L"C:\\Windows\\System32") == 0,
          "System32\\dxgi.dll is Windows'");
    check(dod3_dxgi_path_foreign(L"c:\\windows\\system32\\DXGI.DLL", L"C:\\Windows\\System32") == 0,
          "the comparison ignores case");
    check(dod3_dxgi_path_foreign(L"C:\\Windows\\System32\\dxgi.dll", L"C:\\Windows\\System32\\") == 0,
          "a trailing slash on the system directory still matches");
    check(dod3_dxgi_path_foreign(L"D:\\Games\\dod3\\dxgi.dll", L"C:\\Windows\\System32") == 1,
          "dxgi.dll beside the game is a proxy");
    check(dod3_dxgi_path_foreign(L"C:\\Windows\\System32\\dxgi.dll", NULL) == 1,
          "a loaded module with no system directory is a proxy");
}

static int write_ini(const wchar_t* path, const char* text)
{
    FILE* f = NULL;
    if (_wfopen_s(&f, path, L"wb") != 0 || !f) return 0;
    fputs(text, f);
    return fclose(f) == 0;
}

static int read_backend(const wchar_t* path, char* out, size_t cap)
{
    FILE* f = NULL;
    int set;
    if (_wfopen_s(&f, path, L"rb") != 0 || !f) return 0;
    set = dod3_ini_read_rsx_backend(f, out, cap);
    fclose(f);
    return set;
}

static void backend_tests(void)
{
    char value[64];
    wchar_t dir[MAX_PATH] = L"", path[MAX_PATH] = L"";
    check(dod3_vulkan_backend_selected(NULL, "vulkan") == 1, "dod3.ini vulkan is Vulkan");
    check(dod3_vulkan_backend_selected(NULL, "Vulkan") == 1, "the ini comparison ignores case");
    check(dod3_vulkan_backend_selected("vulkan", "d3d12") == 1, "an environment vulkan wins over the file");
    check(dod3_vulkan_backend_selected("d3d12", "vulkan") == 0, "an environment d3d12 wins over the file");
    check(dod3_vulkan_backend_selected("", "vulkan") == 0, "an empty environment value wins and is not Vulkan");
    check(dod3_vulkan_backend_selected(NULL, NULL) == 0, "no backend is not Vulkan");
    check(dod3_vulkan_backend_selected(NULL, "") == 0, "an empty ini value is not Vulkan");
    check(dod3_vulkan_backend_selected(NULL, "d3d12") == 0, "dod3.ini d3d12 is not Vulkan");
    check(GetTempPathW(MAX_PATH, dir) && GetTempFileNameW(dir, L"d3i", 0, path), "a temp dod3.ini");
    check(write_ini(path,
                    "#RSX_BACKEND = d3d12\r\n"
                    "; RSX_BACKEND = d3d12\r\n"
                    "RSX_BACKEND =\r\n"
                    "  RSX_BACKEND = vulkan  # launcher\r\n"
                    "RSX_BACKEND = d3d12\r\n"),
          "the temp dod3.ini was written");
    check(read_backend(path, value, sizeof value) == 1 && strcmp(value, "vulkan") == 0,
          "comments, a blank value and a later line leave vulkan");
    check(dod3_vulkan_backend_selected(NULL, value) == 1, "that saved value is pinned");
    check(write_ini(path, "#RSX_BACKEND = vulkan\r\nDOD3_LAUNCHER = 0\r\n"), "a commented ini was written");
    check(read_backend(path, value, sizeof value) == 0, "a commented RSX_BACKEND is unset");
    check(write_ini(path, "DOD3_LAUNCHER = 1\r\nRSX_BACKEND = d3d12\r\n"), "a d3d12 ini was written");
    check(read_backend(path, value, sizeof value) == 1 && strcmp(value, "d3d12") == 0, "dod3.ini d3d12 is read");
    check(dod3_vulkan_backend_selected(NULL, value) == 0, "saved d3d12 does not pin");
    if (path[0]) DeleteFileW(path);
}

static int module_is(HMODULE mod, const wchar_t* given)
{
    wchar_t loaded[MAX_PATH], full[MAX_PATH];
    DWORD pn, n;
    if (!mod || !given) return 0;
    pn = GetModuleFileNameW(mod, loaded, MAX_PATH);
    n = GetFullPathNameW(given, MAX_PATH, full, NULL);
    if (!pn || pn >= MAX_PATH || !n || n >= MAX_PATH) return 0;
    return _wcsicmp(loaded, full) == 0;
}

static int mapped_is_system(void)
{
    wchar_t path[MAX_PATH], sys[MAX_PATH], expect[MAX_PATH];
    const HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
    DWORD pn;
    UINT sn;
    if (!dxgi) return 0;
    pn = GetModuleFileNameW(dxgi, path, MAX_PATH);
    sn = GetSystemDirectoryW(sys, MAX_PATH);
    return pn && pn < MAX_PATH && sn && sn < MAX_PATH && dod3_join_dxgi(expect, MAX_PATH, sys) &&
           _wcsicmp(path, expect) == 0;
}

static void pin_system(void)
{
    wchar_t path[MAX_PATH];
    wchar_t sys[MAX_PATH];
    wchar_t expect[MAX_PATH];
    DWORD pn;
    UINT sn;
    const int pinned = dod3_pin_system_dxgi();
    check(pinned == 0 || pinned == 1, "pin maps Windows' dxgi.dll");
    check(dod3_foreign_dxgi() == 0, "the mapped dxgi.dll is Windows'");
    pn = GetModuleFileNameW(GetModuleHandleW(L"dxgi.dll"), path, MAX_PATH);
    sn = GetSystemDirectoryW(sys, MAX_PATH);
    check(pn && pn < MAX_PATH && sn && sn < MAX_PATH && dod3_join_dxgi(expect, MAX_PATH, sys) &&
              _wcsicmp(path, expect) == 0,
          "the mapped file is System32\\dxgi.dll");
    check(LoadLibraryW(L"dxgi.dll") != NULL && mapped_is_system(),
          "a later load by name is still System32\\dxgi.dll");
}

/* dod3.ini says vulkan and the environment does not. Pin first, then load
 * dxgi.dll the way the launcher's Direct3D 12 window does. */
static void pin_saved_before_launcher(void)
{
    char value[64] = "";
    wchar_t dir[MAX_PATH] = L"", ini[MAX_PATH] = L"";
    HMODULE named;
    check(GetTempPathW(MAX_PATH, dir) && GetTempFileNameW(dir, L"d3s", 0, ini), "a saved dod3.ini");
    check(ini[0] && write_ini(ini, "DOD3_LAUNCHER = 1\r\nRSX_BACKEND = vulkan\r\n"), "dod3.ini says vulkan");
    check(read_backend(ini, value, sizeof value) == 1 && strcmp(value, "vulkan") == 0,
          "the saved backend is vulkan");
    check(dod3_vulkan_backend_selected(NULL, value) == 1, "with no environment value, the file selects Vulkan");
    check(dod3_pin_system_dxgi() >= 0, "pin runs before the launcher window");
    named = LoadLibraryW(L"dxgi.dll");
    check(named != NULL && mapped_is_system(), "the launcher's dxgi.dll load stays on Windows'");
    if (ini[0]) DeleteFileW(ini);
}

static void pin_refuses_proxy(const wchar_t* dll)
{
    HMODULE proxy = LoadLibraryW(dll);
    check(proxy != NULL, "the stand-in dxgi.dll loaded");
    check(dod3_foreign_dxgi() == 1, "the stand-in is not Windows' dxgi.dll");
    check(dod3_pin_system_dxgi() < 0, "pin leaves a proxy that is already mapped");
    check(module_is(GetModuleHandleW(L"dxgi.dll"), dll), "pin did not replace the proxy");
}

int wmain(int argc, wchar_t** argv)
{
    path_tests();
    backend_tests();
    if (argc >= 3 && wcscmp(argv[1], L"--foreign") == 0)
        pin_refuses_proxy(argv[2]);
    else if (argc >= 2 && wcscmp(argv[1], L"--saved") == 0)
        pin_saved_before_launcher();
    else
        pin_system();
    printf(g_failures ? "\n%d check(s) FAILED\n" : "\nall checks passed\n", g_failures);
    return g_failures ? 1 : 0;
}
