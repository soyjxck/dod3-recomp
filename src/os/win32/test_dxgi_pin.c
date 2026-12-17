/* dod3_pin_system_dxgi (src/os/win32/dxgi_pin.h): Windows' own dxgi.dll is
 * not a proxy, a file beside the game is, and pinning loads System32's
 * dxgi.dll unless a proxy is already mapped. No GPU.
 *
 *   cl /nologo /W4 /I src\os\win32 /Fe:test_dxgi_pin.exe src\os\win32\test_dxgi_pin.c
 *   cl /nologo /LD /Fe:proxy\dxgi.dll src\os\win32\foreign_dxgi_standin.c
 *   test_dxgi_pin.exe
 *   test_dxgi_pin.exe --foreign proxy\dxgi.dll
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
}

static void pin_refuses_proxy(const wchar_t* dll)
{
    HMODULE proxy = LoadLibraryW(dll);
    wchar_t path[MAX_PATH];
    DWORD pn;
    check(proxy != NULL, "the stand-in dxgi.dll loaded");
    check(dod3_foreign_dxgi() == 1, "the stand-in is not Windows' dxgi.dll");
    check(dod3_pin_system_dxgi() < 0, "pin leaves a proxy that is already mapped");
    pn = GetModuleFileNameW(GetModuleHandleW(L"dxgi.dll"), path, MAX_PATH);
    check(pn && pn < MAX_PATH && _wcsicmp(path, dll) == 0, "pin did not replace the proxy");
}

int wmain(int argc, wchar_t** argv)
{
    path_tests();
    if (argc >= 3 && wcscmp(argv[1], L"--foreign") == 0)
        pin_refuses_proxy(argv[2]);
    else
        pin_system();
    printf(g_failures ? "\n%d check(s) FAILED\n" : "\nall checks passed\n", g_failures);
    return g_failures ? 1 : 0;
}
