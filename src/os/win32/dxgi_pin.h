/* Which dxgi.dll a Windows process will call.
 *
 * ReShade's DirectX install is a dxgi.dll beside the game. Windows maps that
 * file instead of its own, and the AMD Vulkan driver calls into it (adapter
 * configuration, through DXGI into D3D12). On an AMD card that call reads a
 * bad pointer and the process closes with an access violation (issue #44;
 * the stack is amdvlk64, dxgi, D3D12Core, and often OBS's graphics-hook).
 * ReShade's Vulkan layer is not this file.
 *
 * A Vulkan run loads Windows' dxgi.dll by its full path before anything else
 * asks for "dxgi.dll", so the driver's LoadLibrary returns that module. The
 * copy beside the game stays unloaded. Direct3D 12 does not do this: ReShade
 * there is the file beside the game. If a proxy is already mapped, Vulkan
 * does not start. dxgi.dll and d3d12.dll are delay-loaded (CMakeLists.txt)
 * so the loader has not already chosen the file beside the game.
 *
 * main.cpp does this before the launcher's Direct3D 12 window. RSX_BACKEND
 * in the environment wins; when that variable is unset, dod3.ini's value is
 * the one that counts. The launcher writes the file and does not set the
 * variable, and it opens the window before the file is copied into the
 * environment.
 */
#ifndef DOD3_DXGI_PIN_H
#define DOD3_DXGI_PIN_H

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Build "<dir>\dxgi.dll" into out. A trailing slash on dir is dropped.
 * 0 when it does not fit. */
static int dod3_join_dxgi(wchar_t* out, size_t cap, const wchar_t* dir)
{
    size_t n = 0;
    const wchar_t* tail = L"\\dxgi.dll";
    size_t i;
    if (!out || cap < 2 || !dir) return 0;
    while (dir[n]) {
        if (n + 1 >= cap) return 0;
        out[n] = dir[n];
        n++;
    }
    while (n > 0 && (out[n - 1] == L'\\' || out[n - 1] == L'/')) n--;
    for (i = 0; tail[i]; i++) {
        if (n + 1 >= cap) return 0;
        out[n++] = tail[i];
    }
    out[n] = 0;
    return 1;
}

/* 1 when `loaded` is not Windows' dxgi.dll under `system_dir`. An empty
 * loaded path is not foreign: dxgi.dll is not in the process. A loaded path
 * with no system directory to compare against is foreign. */
static int dod3_dxgi_path_foreign(const wchar_t* loaded, const wchar_t* system_dir)
{
    wchar_t expect[MAX_PATH];
    if (!loaded || !loaded[0]) return 0;
    if (!system_dir || !system_dir[0]) return 1;
    if (wcslen(loaded) >= MAX_PATH) return 1;
    if (!dod3_join_dxgi(expect, MAX_PATH, system_dir)) return 1;
    return _wcsicmp(loaded, expect) != 0;
}

/* 1 when the dxgi.dll already mapped is not Windows' own. 0 when it is, or
 * when none is mapped yet. */
static int dod3_foreign_dxgi(void)
{
    HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
    wchar_t path[MAX_PATH];
    wchar_t sys[MAX_PATH];
    DWORD pn;
    UINT sn;
    if (!dxgi) return 0;
    pn = GetModuleFileNameW(dxgi, path, MAX_PATH);
    if (!pn || pn >= MAX_PATH) return 1;
    sn = GetSystemDirectoryW(sys, MAX_PATH);
    if (!sn || sn >= MAX_PATH) return 1;
    return dod3_dxgi_path_foreign(path, sys);
}

/* 1 when a dxgi.dll file sits beside this executable and is not Windows' own
 * file (the same path). */
static int dod3_dxgi_beside_exe(const wchar_t* system_full)
{
    wchar_t exe[MAX_PATH];
    wchar_t beside[MAX_PATH];
    wchar_t* slash;
    DWORD n;
    DWORD attr;
    n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!n || n >= MAX_PATH) return 0;
    slash = wcsrchr(exe, L'\\');
    if (!slash) return 0;
    *slash = 0;
    if (!dod3_join_dxgi(beside, MAX_PATH, exe)) return 0;
    if (system_full && _wcsicmp(beside, system_full) == 0) return 0;
    attr = GetFileAttributesW(beside);
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

/* Make Windows' dxgi.dll the process's dxgi.dll.
 *  0  it is mapped, and no other dxgi.dll sits beside the executable
 *  1  it is mapped, and a dxgi.dll beside the executable was left unloaded
 * -1  some other dxgi.dll is already mapped, or Windows' could not be loaded
 */
static int dod3_pin_system_dxgi(void)
{
    wchar_t sys[MAX_PATH];
    wchar_t full[MAX_PATH];
    HMODULE pinned;
    UINT sn;
    int beside;
    if (dod3_foreign_dxgi()) return -1;
    sn = GetSystemDirectoryW(sys, MAX_PATH);
    if (!sn || sn >= MAX_PATH) return -1;
    if (!dod3_join_dxgi(full, MAX_PATH, sys)) return -1;
    beside = dod3_dxgi_beside_exe(full);
    if (!GetModuleHandleW(L"dxgi.dll")) {
        pinned = LoadLibraryW(full);
        if (!pinned || dod3_foreign_dxgi()) return -1;
    }
    return beside ? 1 : 0;
}

/* 1 when this run is Vulkan. A value already in the environment wins over
 * dod3.ini, including an empty one: load_settings_file leaves a variable the
 * process already has. The comparison ignores case. */
static int dod3_vulkan_backend_selected(const char* env_backend, const char* ini_backend)
{
    const char* b = env_backend ? env_backend : ini_backend;
    return b && b[0] && _stricmp(b, "vulkan") == 0;
}

/* Copy RSX_BACKEND from a dod3.ini into out. The same lines dod3::ini_read
 * keeps: # and ; comments, trimmed ends, an inline comment ends the value,
 * an empty value is unset, and the first value stays. 1 when the key is set
 * and fits in out. */
static int dod3_ini_read_rsx_backend(FILE* f, char* out, size_t cap)
{
    char* all;
    size_t len = 0, ncap = 4096, at;
    int found = 0;
    if (!f || !out || cap < 2) return 0;
    out[0] = 0;
    all = (char*)malloc(ncap);
    if (!all) return 0;
    for (;;) {
        const size_t n = fread(all + len, 1, ncap - len - 1, f);
        len += n;
        if (n == 0) break;
        if (len + 1 >= ncap) {
            char* grown;
            ncap *= 2;
            grown = (char*)realloc(all, ncap);
            if (!grown) {
                free(all);
                return 0;
            }
            all = grown;
        }
    }
    all[len] = 0;
    for (at = 0; at < len && !found;) {
        size_t e = at, a, b, eq, ks, ke, vs, ve, cmt;
        while (e < len && all[e] != '\n') e++;
        b = e;
        if (b > at && all[b - 1] == '\r') b--;
        a = at;
        while (a < b && (all[a] == ' ' || all[a] == '\t')) a++;
        while (b > a && (all[b - 1] == ' ' || all[b - 1] == '\t')) b--;
        at = e + 1;
        if (a >= b || all[a] == '#' || all[a] == ';') continue;
        for (eq = a; eq < b && all[eq] != '='; eq++) {}
        if (eq >= b) continue;
        ks = a;
        ke = eq;
        while (ks < ke && (all[ks] == ' ' || all[ks] == '\t')) ks++;
        while (ke > ks && (all[ke - 1] == ' ' || all[ke - 1] == '\t')) ke--;
        if (ke - ks != 11 || memcmp(all + ks, "RSX_BACKEND", 11) != 0) continue;
        vs = eq + 1;
        cmt = vs;
        while (cmt < b && all[cmt] != '#' && all[cmt] != ';') cmt++;
        ve = cmt;
        while (vs < ve && (all[vs] == ' ' || all[vs] == '\t')) vs++;
        while (ve > vs && (all[ve - 1] == ' ' || all[ve - 1] == '\t')) ve--;
        if (vs >= ve) continue;
        if (ve - vs >= cap) {
            free(all);
            return 0;
        }
        memcpy(out, all + vs, ve - vs);
        out[ve - vs] = 0;
        found = 1;
    }
    free(all);
    return found;
}

#endif /* _WIN32 */
#endif /* DOD3_DXGI_PIN_H */
