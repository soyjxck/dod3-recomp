/*
 * Drakengard 3 Recompiled: the runner.
 *
 * Boots the lifted title on ps3recomp's PPU scaffold: allocate the flat guest
 * VM, load the EBOOT's ELF, register the lifted function table and the HLE
 * handlers, start the frame clock and dispatch the entry OPD. The scaffold
 * itself (ppu_load_elf, ppu_recomp_register, ppu_hle_init,
 * ppu_sysprx_register, ppu_fs_register, lv2_init_syscalls, ppu_run) is the
 * toolkit's; what is here is the port's own part:
 *   - the frame clock: vblanks, flips and FIFO drains, presented through
 *     D3D12 (Windows), Metal (macOS), the draw engine over Vulkan (Linux) or
 *     the null backend;
 *   - the frame-rate lock (DOD3_FPS) and what happens out of focus
 *     (DOD3_UNFOCUSED);
 *   - the title-specific runtime defaults, in main();
 *   - the release layout: with no arguments the installer runs when the
 *     game is not installed yet, then the installed game boots
 *     (src/install/install.h); --install, --check and --setup;
 *   - dod3.ini, the player's settings;
 *   - diagnostics: DOD3_AB, DOD3_FRAME_CPU, DOD3_TRACE_HITCH, DOD3_PROF,
 *     DOD3_STALL_SAMPLE, DOD3_STUTTER_MS.
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#ifdef __APPLE__
extern "C" void dod3_mac_graphics_error(const char*);
#endif
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "ps3emu/vm_watch.h"
#include "ppu_recomp.h"                  /* the lifter's: ppu_context and the function table */
#include "ppu_vm_page.h"                 /* g_ppu_vm_page, PPU_VM_PAGE_RD */
#include "cpu/eboot.h"              /* the EBOOT version's addresses */
#include "apu/mp3_standin.h"        /* our flashMP3.pic (tools/make_spu_overlays.py standin) */
#include "input/freecam.h"              /* the free camera (F5) */
#include "photomode/photomode.h"        /* the photo mode (F6) */
#include "input/kbm.h"                  /* the keyboard and mouse as the pad */
#include "patches/prompts.h"            /* the button prompts in the pad's own glyphs */
#include "patches/sysset.h"             /* the engine's graphics switches */
#include "util.h"
#include "lang.h"                      /* the launcher's and the setup's language */
#include "app_version.h"              /* generated: the port's version label */
#include "install/crypto.h"
#include "install/install.h"           /* the release layout (the installer) */
#include "install/scan.h"              /* --scan */
#include "ui/ini.h"                    /* dod3.ini */
#include "ui/overlay.h"                /* the in-game layer: the trophy pop-ups */
#include "rsx_warmup.h"                /* ps3recomp: the renderer's warm-up (DOD3_SHADER_WAIT) */
extern "C" void rsx_draw_engine_present_blank(void);
#include "kernel/achievements.h"       /* RecompLauncher's achievements */
#ifdef __ANDROID__
#include "os/android/adpf.h"         /* Android Performance Hint API (DOD3_ADPF) */
#include "os/android/gpu_drivers.h"  /* Adreno Turbo Mode (DOD3_ADRENO_TURBO) */
#endif

/* The Win32 names -- Sleep, GetTickCount64, CreateThread, InterlockedIncrement,
 * VirtualAlloc, the scalar typedefs -- from one place. On Windows this is a
 * passthrough to <windows.h>; off Windows the toolkit's shim supplies the same
 * names over pthreads and mmap, so the call sites below are written once. */
#include "win32_compat.h"

#ifdef _WIN32
#include "src/os/win32/dxgi_pin.h"   /* Vulkan: Windows' dxgi.dll, not a proxy beside the game */
#include <intrin.h>
#include <immintrin.h>
#include <io.h>
#include <fcntl.h>
#include <shellapi.h>                    /* CommandLineToArgvW */
#include <tlhelp32.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winmm.lib")
#else
#include <pthread.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/prctl.h>                   /* PR_SET_TIMERSLACK */
#ifdef __ANDROID__
#include <sys/syscall.h>                 /* SYS_gettid */
#include <sys/system_properties.h>       /* __system_property_get */
#endif
#endif
#ifdef __APPLE__
#include <mach/mach.h>
#include <pthread/qos.h>                 /* pthread_set_qos_class_self_np */
#include <spawn.h>
extern char** environ;
extern "C" {   /* src/os/macos/setup_mac.mm */
const char* dod3_mac_data_dir(void);
const char* dod3_mac_resources_dir(void);
void dod3_mac_log_to_file(void);
int dod3_setup_mac(const char* base_dir, int force);
int dod3_mac_seed_settings(const char* base_dir);
}
#endif
/* The Linux desktop port: SDL3, the setup's window, a data folder found at
 * start. A console build on Linux's kernel (the runtime's stand-in for a
 * console, PS3RECOMP_CONSOLE=hosttest) is not it. */
#if defined(__linux__) && !defined(PS3RECOMP_HOST_CONSOLE)
#define DOD3_LINUX_DESKTOP 1
#endif
#ifdef DOD3_LINUX_DESKTOP
#include <SDL3/SDL.h>                     /* the message box when the game cannot load */
#ifdef __ANDROID__
/* An app's main is SDL_main, which SDL's activity calls: SDL 3's SDL.h no
 * longer renames it, this header does, in the one file that has main(). The
 * desktop's main() stays main(). */
#include <SDL3/SDL_main.h>
#endif
extern "C" {   /* src/os/linux/setup_linux.cpp */
const char* dod3_linux_data_dir(void);
const char* dod3_linux_exe_dir(void);
void dod3_linux_log_to_file(void);
int dod3_setup_linux(const char* base_dir, int force);
#ifdef __ANDROID__
void dod3_android_env(void);
#endif
}
#endif
#ifdef PS3RECOMP_HOST_CONSOLE
/* A games console (ps3recomp's runtime/platform/host_console.h): the title's
 * folder instead of a current one, no window, no arguments, and an end that
 * is asked of the system. */
#include "host_console.h"
#include "console_prof.h"
extern "C" {   /* src/os/console/setup_console.cpp */
const char* dod3_console_content_dir(void);
const char* dod3_console_data_dir(void);
const char* dod3_console_game_dir(void);
void dod3_console_settings(void);
void dod3_console_writetest(void);
int dod3_console_launcher(void);
int dod3_console_setup(void);
}
#endif
#ifdef __linux__
/* the host thread's name for debuggers and profilers (15 characters at most) */
#define dod3_name_thread(n) pthread_setname_np(pthread_self(), n)
#elif defined(__APPLE__)
#define dod3_name_thread(n) pthread_setname_np(n)
#elif defined(PS3RECOMP_HOST_CONSOLE)
#define dod3_name_thread(n) ((void)(n))
#endif

/* A path of the release layout that the port writes ("cache/spirv",
 * "gamedata/dev_flash"). On a desktop the setup has made the data folder the
 * current one, and the path is used as it is; a console has no current
 * folder, and it is put under the title's data folder. */
static std::string data_path(const char* rel)
{
#ifdef PS3RECOMP_HOST_CONSOLE
    return std::string(dod3_console_data_dir()) + "/" + rel;
#else
    return rel;
#endif
}

/* A path of the release layout that is only read: the port's shader. A
 * console keeps it in the title's content folder, which may be read-only and
 * another folder than its data (src/os/console/setup_console.cpp). */
static std::string content_path(const char* rel)
{
#ifdef PS3RECOMP_HOST_CONSOLE
    return std::string(dod3_console_content_dir()) + "/" + rel;
#else
    return rel;
#endif
}

/* A path in the installed game: its executable. On a console that is the
 * content folder too, unless the game is in the data folder instead (a
 * PlayStation 4's port-only package: setup_console.cpp). */
static std::string game_path(const char* rel)
{
#ifdef PS3RECOMP_HOST_CONSOLE
    return std::string(dod3_console_game_dir()) + "/" + rel;
#else
    return rel;
#endif
}

#ifdef _WIN32
/* A path handed to the runtime (an environment variable it reads), whose file
 * calls take narrow names in the ANSI code page, where the port keeps paths
 * as UTF-8: relative to the current folder when it is in there (the release
 * layout's current folder is the executable's), else as the code page spells
 * it, else its short (8.3) name; as it is when none of them can be spelled. */
static std::string runtime_path(const std::string& utf8)
{
    namespace fs = std::filesystem;
    const fs::path p = fs::u8path(utf8);
    std::error_code ec;
    std::vector<std::wstring> ways;
    const fs::path rel = fs::proximate(p, ec);
    if (!ec && !rel.empty() && *rel.begin() != "..") ways.push_back(rel.native());
    ways.push_back(p.native());
    wchar_t s[MAX_PATH];
    const DWORD n = GetShortPathNameW(p.c_str(), s, MAX_PATH);
    if (n > 0 && n < MAX_PATH) ways.emplace_back(s, n);
    for (const std::wstring& w : ways) {
        BOOL lossy = FALSE;
        const int k =
            WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w.data(), (int)w.size(), nullptr, 0, nullptr, &lossy);
        if (k <= 0 || lossy) continue;   /* (a UTF-8 code page takes no such flag: the path as it is) */
        std::string out((size_t)k, '\0');
        WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w.data(), (int)w.size(), out.data(), k, nullptr, nullptr);
        return out;
    }
    return utf8;
}
#endif

void dod3_settings_menu_install();  /* src/ui/settings_menu.cpp: the Graphics Settings page */
void dod3_hud_aspect_install();     /* src/patches/hud_aspect.cpp */
extern "C" void rsx_view_constants_set(int first, int translation);   /* ps3recomp rsx_draw_engine.h */
void dod3_song_autoplay_install();  /* src/patches/song_autoplay.cpp */
void dod3_cheats_install();         /* src/patches/cheats.cpp */
void dod3_dragon_cursor_install();  /* src/patches/dragon_cursor.cpp */
void dod3_pawn_step_install();      /* src/patches/pawn_step.cpp */
void dod3_projectile_expiry_install(); /* src/patches/projectile_expiry.cpp */
void dod3_gauge_drain_install();    /* src/patches/gauge_drain.cpp */
void dod3_camera_push_install();    /* src/patches/camera_push.cpp */
void dod3_text_reveal_install();    /* src/patches/text_reveal.cpp */
void dod3_archive_native_install(); /* src/patches/archive_native.cpp */
void dod3_dlc_prepare();            /* src/kernel/dlc.cpp: the installed DLC's file lists */
void dod3_mods_prepare();           /* src/kernel/mods.cpp: the mods' files, the DLC chapters' voices */
bool dod3_menu_patch_prepare();     /* src/patches/menu_patch.cpp: the script patch that adds it */

#ifdef _WIN32
/* timeBeginPeriod: <windows.h> arrives with WIN32_LEAN_AND_MEAN set, which
 * excludes the multimedia timer API, so it is asked for by name -- and after
 * windows.h, since timeapi.h uses UINT. No shim exists off Windows because
 * there is nothing to shim: the 15.6 ms default timer granularity this works
 * around is a Windows problem. */
#include <timeapi.h>
#include <direct.h>
/* main() makes its folders with POSIX mkdir; the CRT has it as _mkdir. */
#define mkdir(path, mode) _mkdir(path)
/* src/os/win32/prof.cpp: DOD3_PROF sampling profiler and DOD3_STALL_MS stack dumps. */
extern "C" void win_prof_start(void);
extern "C" void win_crash_start(void);
extern "C" void win_prof_slow_frame(uint64_t start_us, uint64_t end_us, double frame_ms);
extern "C" void win_prof_slow_frame_async(uint64_t start_us, uint64_t end_us, double frame_ms);
#endif

/* ---------------------------------------------------------------------------
 * What the scaffold gives this file
 * -----------------------------------------------------------------------*/
extern "C" {
uint32_t ppu_load_elf(const char* path);      /* ELF -> guest RAM, returns entry OPD */
void ppu_recomp_register(void);           /* generated: lifted table -> address map */
void ppu_hle_init(void);                  /* firmware import NID -> HLE handler */
void ppu_sysprx_register(void);           /* boot-critical CRT (sys_initialize_tls, ...) */
void ppu_fs_register(void);               /* cellFs over the real game directory */
void lv2_init_syscalls(void);             /* the lv2 syscall table */
int ppu_run(uint32_t entry_opd, uint32_t stack_top);

/* The port's own HLE handlers (src/kernel/hle.cpp). */
void ps3_load_prx_modules(void);

extern const char* ppu_vfs_root;              /* host dir the PS3 mount points map into */

/* The status the guest handed to sys_process_exit. A title that exits that way
 * never returns through ppu_run, so this is only read on the path where the
 * entry function unwound instead. */
extern int g_sys_process_exit_called;
extern int32_t g_sys_process_exit_code;

/* Host-provided symbols the runtime and the HLE libraries link against. */
uint8_t* vm_base = nullptr;
extern uint32_t ppu_vm_size;                  /* ppu_loader.cpp: the OOB guard */

/* Guest-callback dispatch. g_ps3_guest_caller is the hook the HLE runtime
 * calls back into recompiled code through -- cellSysutil events and the GCM
 * vblank/flip handlers. ppu_guest_call does the OPD -> dispatch. */
typedef void (*ps3_guest_caller_fn)(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t);
extern ps3_guest_caller_fn g_ps3_guest_caller;
uint64_t ppu_guest_call(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

/* The GCM half of the frame clock. */
void cellGcmTickVBlank(void);
void cellGcmTickFlip(void);
int cellGcm_take_flip_pending(void);
void cellGcm_rsx_process_fifo(void);      /* drain get -> put */
unsigned cellGcm_flip_request_count(void);
}

/* ---------------------------------------------------------------------------
 * RSX present backend
 * -----------------------------------------------------------------------*/
/* D3D12 on Windows, Metal on Apple, and the null backend's headless software
 * path anywhere else -- the same selection runtime/host/host_posix.c and the
 * toolkit's boot harness make. All three expose the same three entry points,
 * so the frame clock below is backend-agnostic. */
#if defined(_WIN32)
extern "C" int rsx_d3d12_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_d3d12_backend_present(void);
extern "C" int rsx_d3d12_backend_pump_messages(void);
#define rsx_backend_init    rsx_d3d12_backend_init
#define rsx_backend_present rsx_d3d12_backend_present
#define rsx_backend_pump    rsx_d3d12_backend_pump_messages
#define RSX_BACKEND_NAME    "D3D12"
#elif defined(__APPLE__)
extern "C" int rsx_metal_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_metal_backend_present(void);
extern "C" int rsx_metal_backend_pump_messages(void);
#define rsx_backend_init    rsx_metal_backend_init
#define rsx_backend_present rsx_metal_backend_present
#define rsx_backend_pump    rsx_metal_backend_pump_messages
#define RSX_BACKEND_NAME    "Metal"
#elif defined(PS3RECOMP_VULKAN_ENGINE_SDL) || defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)
/* Linux: the register-file draw engine over Vulkan 1.3 in an SDL3 window
 * (ps3recomp/libs/video/rsx_vulkan_engine.c), the renderer the Windows build
 * runs with RSX_BACKEND=vulkan. A present shows the buffer cellGcmSys says
 * the guest flipped to, as rsx_d3d12_backend_present does under an engine.
 * A console: the same engine on the console's display, with no window. */
#include "rsx_vulkan_engine.h"
extern "C" void rsx_draw_engine_present_buffer(uint32_t buffer_id);
extern "C" uint32_t cellGcmGetCurrentDisplayBufferId(void);
#ifdef __ANDROID__
#include "os/android/touchpad/touchpad_bridge.h"
extern "C" void rsx_draw_engine_present_last(void);
#endif
static void rsx_vulkan_present(void) { rsx_draw_engine_present_buffer(cellGcmGetCurrentDisplayBufferId()); }
#define rsx_backend_init    rsx_vulkan_engine_init
#define rsx_backend_present rsx_vulkan_present
#define rsx_backend_pump    rsx_vulkan_engine_pump_messages
#define RSX_BACKEND_NAME    "Vulkan"
#else
extern "C" int rsx_null_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_null_backend_present(void);
extern "C" int rsx_null_backend_pump_messages(void);
#define rsx_backend_init    rsx_null_backend_init
#define rsx_backend_present rsx_null_backend_present
#define rsx_backend_pump    rsx_null_backend_pump_messages
#define RSX_BACKEND_NAME    "null (headless software)"
#endif

/* ---------------------------------------------------------------------------
 * Configuration
 * -----------------------------------------------------------------------*/
/* The flat VM must span every region the PS3 memory map uses, not just the
 * game image: sys_ppu_thread_create puts thread stacks at 0xD0000000, so a
 * smaller arena makes every spawned thread's stack access out of bounds. */
#define VM_SIZE       0x100010000ull   /* the full 32-bit guest space + a 64K guard */
#define STACK_TOP     0x0FF00000u      /* main-thread stack, below the 0x10000000 segment */
#define WINDOW_WIDTH  1280
#define WINDOW_HEIGHT 720

/* ---------------------------------------------------------------------------
 * Frame clock
 * -----------------------------------------------------------------------*/
/* On real hardware the RSX raises a vblank interrupt about 60 times a second
 * and that is what drives the game's frame loop. With no RSX it is synthesized
 * here: a host thread calls cellGcmTickVBlank/TickFlip, which invoke the
 * handlers the guest registered, and drains the GCM FIFO. Without this the
 * title initialises, registers its handlers and then waits forever.
 *
 * The ticks are driven off real elapsed time rather than off how long present()
 * took. A hidden or occluded window makes present block hard, and pacing the
 * ticks behind it paces the whole game behind it. */
extern "C" uint32_t ppu_hle_inject_base;   /* cellGcmSys.c: the GCM window's home */
static volatile LONG g_frames_presented = 0;

/* Frames handed to the backend at a guest FLIP boundary -- one per frame the
 * guest actually finished. The presents made before the guest's first flip, so
 * a fresh window is not left blank through a long boot, carry no guest frame
 * and are deliberately not counted. */
extern "C" unsigned ppu_boot_frames_presented(void) { return (unsigned)g_frames_presented; }

static void frame_cpu_tick(void);
static void trace(uint32_t type, uint32_t a, uint32_t b);
#ifdef __ANDROID__
static void adpf_on_present(void);
#endif

/* Dynamic resolution (rsx_dynres.h): how far apart the presents are, which is
 * the frame time the controller steps the internal scale on, measured on the
 * thread that makes them. RSX_DYNRES is off unless set, and off this is one
 * call and a return a frame: no clock read. */
extern "C" void rsx_dynres_frame(double frame_ms);
extern "C" int rsx_dynres_active(void);
static void dynres_tick(void)
{
    static uint64_t last_us;
    if (!rsx_dynres_active()) return;
    const uint64_t now = dod3_now_us();
    if (last_us && now > last_us) rsx_dynres_frame((double)(now - last_us) * 1e-3);
    last_us = now;
}

static void present_guest_frame(void)
{
    trace(4, 0, 0);
    dynres_tick();
    rsx_backend_present();
#ifdef __ANDROID__
    adpf_on_present();
#endif
    frame_cpu_tick();
    /* This thread increments and guest threads read, so interlocked rather
     * than a volatile ++, which on arm64 is neither atomic nor a fence. */
    InterlockedIncrement(&g_frames_presented);
}

/* The FIFO walker sleeps between drains. A guest thread polling with usleep
 * is usually waiting on something only a drain writes -- the render thread's
 * GPU fence wait (func_008B0C70) re-reads a label every 200 us -- so every
 * guest usleep wakes the walker (sys_timer.c, g_lv2_usleep_hook). It cost the
 * render thread up to the whole 4 ms sleep, several times a frame. */
static std::mutex s_kick_mu;
static std::condition_variable s_kick_cv;
static std::atomic<bool> s_kicked{ false };
extern "C" int (*g_lv2_usleep_hook)(uint32_t lr, uint64_t usec);
#ifdef _WIN32
/* Windows: the walker's wait between drains is an event and a
 * high-resolution timer. std::condition_variable::wait_for rounds a timeout
 * up to whole milliseconds there (SleepConditionVariableSRW), so the 0.5 ms
 * to the next vblank tick of an uncapped run took 1-2 ms. g_dod3_kick_hr = 0
 * (DOD3_AB=kickhr) waits on the condition variable as before. */
static HANDLE s_kick_event, s_kick_timer;
static int g_dod3_kick_hr = 1;
#endif
static void fifo_kick(void)
{
    if (!s_kicked.exchange(true, std::memory_order_acq_rel)) {
#ifdef _WIN32
        if (s_kick_event) SetEvent(s_kick_event);
#endif
        std::lock_guard<std::mutex> lk(s_kick_mu);
        s_kick_cv.notify_one();
    }
}

/* The render thread's GPU fence wait (func_008B0C70) polls a label with
 * usleep(200), about 20 times a frame. That one poll sleeps instead until
 * the walker writes a label (g_gcm_label_write_hook) or a drain pass
 * completes, never longer than it asked: the label it waits for lands in the
 * middle of a long drain pass, and a usleep that runs its course costs the
 * scheduler's millisecond or two on Windows, not 200 us -- several ms of
 * every frame on the busiest thread, with the game thread waiting behind it
 * (Unreal's end-of-frame sync). DOD3_FAST_POLL_LR=<hex guest return
 * address>, 0 for none; DOD3_AB=labelwake switches the label wake in a run. */
extern "C" void (*g_gcm_label_write_hook)(void);
extern "C" void (*g_gcm_fifo_kick_hook)(void);   /* cellGcmSys.c: the ring-full recycle */
static std::atomic<uint64_t> s_drain_gen{ 0 };
static std::atomic<uint64_t> s_label_gen{ 0 };
static std::atomic<int> s_drain_waiters{ 0 };
static std::atomic<int> s_label_wake{ 1 };
static std::mutex s_drain_mu;
static std::condition_variable s_drain_cv;
static uint32_t s_fast_poll_lr = DOD3_A_FAST_POLL_LR;
static void drain_wake(void)
{
    if (s_drain_waiters.load()) {
        { std::lock_guard<std::mutex> lk(s_drain_mu); }   /* a waiter between its look and its sleep */
        s_drain_cv.notify_all();   /* with the lock free: the woken thread takes it first */
    }
}
/* DOD3_TRACE_HITCH=1 (with RSX_HITCH_LOG): a ring of what the guest threads
 * and the walker did -- every guest usleep (caller, length, thread), every
 * FIFO drain (get/put after it), label write and present -- and, for each
 * logged hitch, the events of the frame before it as [trace] lines. */
struct TraceEv {
    uint64_t t;
    uint32_t type, tid, a, b;
};
static const uint32_t TRACE_N = 1u << 16;
static TraceEv* s_trace;
static std::atomic<uint32_t> s_trace_i{ 0 };
static void trace(uint32_t type, uint32_t a, uint32_t b)
{
    if (!s_trace) return;
    TraceEv& e = s_trace[s_trace_i.fetch_add(1) & (TRACE_N - 1)];
#ifdef _WIN32
    e.tid = (uint32_t)GetCurrentThreadId();
#else
    e.tid = 0;
#endif
    e.t = dod3_now_us();
    e.type = type;
    e.a = a;
    e.b = b;
}
static void trace_dump(double ms)
{
    if (!s_trace) return;
    const uint64_t now = dod3_now_us(), from = now - (uint64_t)(ms * 1000.0) - 16000;
    const uint32_t end = s_trace_i.load();
    static const char* names[] = { "?",       "usleep",   "drain",     "label",        "present",  "usleep-done",
                                   "recycle", "recycled", "fifo-flip", "pos-flip-set", "pos-flip", "gcm-pump" };
    for (uint32_t k = end > TRACE_N ? end - TRACE_N : 0; k < end; k++) {
        const TraceEv e = s_trace[k & (TRACE_N - 1)];
        if (e.t < from || e.t > now) continue;
        fprintf(stderr, "[trace] %8.2f ms %-11s tid %5u %08X %u\n", (double)(int64_t)(e.t - now) / 1000.0,
                e.type < 12 ? names[e.type] : "?", e.tid, e.a, e.b);
    }
}
extern "C" void (*g_gcm_trace_hook)(uint32_t type, uint32_t a, uint32_t b);   /* cellGcmSys.c */
static void drain_done(void)
{
    if (s_trace) trace(2, vm_read32(ppu_hle_inject_base + 0x2004u), vm_read32(ppu_hle_inject_base + 0x2000u));
    s_drain_gen.fetch_add(1);
    drain_wake();
}
static void label_written(void)
{
    if (s_trace) trace(3, 0, 0);
    if (!s_label_wake.load(std::memory_order_relaxed)) return;
    s_label_gen.fetch_add(1);
    drain_wake();
}
static std::atomic<uint64_t> s_fp_calls{ 0 }, s_fp_early{ 0 }, s_fp_us{ 0 };
/* Kick only when the FIFO holds commands the walker has not read (put !=
 * get). Kicking on every usleep meant a lock, a notify and a walker pass with
 * nothing to do for each of the render thread's command-ring polls
 * (usleep(30) at 0x000B4464, ~10k a second): ~11% of its busy time on the
 * Mac. The fence poll below keeps its own drain/label wake. DOD3_AB=kickbusy
 * switches it in a run. */
static std::atomic<int> s_kick_busy{ 1 };
static void ab_kickbusy(int on) { s_kick_busy = on; }
/* The render thread's command-ring poll: with nothing queued it sleeps the
 * guest's shortest usleep, 30 us, and looks again (DOD3_A_RT_IDLE_POLL_LR),
 * ~13k times a second while the main thread builds the next frame -- each a
 * wake-up and a trip through the kernel. Once it has come straight back
 * RT_IDLE_AFTER times in a row (nothing ran between two polls: the ring was
 * empty all along), each further poll sleeps DOD3_RT_IDLE_US (default 250;
 * 0: off) instead. A ring that fills while it sleeps waits at most that long
 * more. On the Deck in the chapter 5 fight, 2 runs each: the render thread
 * 28% -> 20% of a core at 60 fps, the process 2220 -> 2020 ticks per 20 s;
 * uncapped 163/165 -> 168/170 fps. DOD3_AB=rtidle switches it in a run. */
enum { RT_IDLE_AFTER = 16, RT_IDLE_GAP_US = 20 };
static uint32_t s_rt_idle_cfg = 250;
static std::atomic<uint32_t> s_rt_idle_us{ 0 };
static void ab_rtidle(int on) { s_rt_idle_us = on ? (s_rt_idle_cfg ? s_rt_idle_cfg : 250) : 0; }
static int rt_idle_poll(uint64_t usec)
{
    static thread_local uint64_t last_end = 0;
    static thread_local uint32_t streak = 0;
    const uint32_t idle_us = s_rt_idle_us.load(std::memory_order_relaxed);
    const uint64_t t = dod3_now_us();
    streak = t - last_end < RT_IDLE_GAP_US ? streak + 1 : 0;
    if (!idle_us || streak < RT_IDLE_AFTER || usec >= idle_us) {
        last_end = t + usec;                    /* about when the sleep the guest asked for ends */
        return 0;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(idle_us));
    last_end = dod3_now_us();
    return 1;
}
/* Linux: timer slack. The kernel adds up to 50 us to every timed sleep and
 * wait of a thread (its default timer slack, to batch wake-ups), and the
 * frame is a hand-off chain of short waits -- the guest's usleeps, its
 * fence polls, the walker's waits between drains. 1 ns for every thread, set
 * in main() before any starts (threads inherit it): on a Steam Deck in the
 * chapter 1 battle, +2.29 +/- 1.27 fps over 24 pairs and half the frames over
 * 25 ms (17.6 against 38.3 per 1000). DOD3_TIMERSLACK_NS=<n> another value,
 * 0 the kernel's. DOD3_AB=slack switches 1 ns against 50 us in a run; prctl
 * sets only the calling thread's, so each thread applies the switch at its
 * next guest sleep or walker pass. */
#ifdef __linux__
static std::atomic<int> s_slack_ns{ 0 };   /* 0: no switch asked for */
static void slack_apply(void)
{
    static thread_local int have = 0;
    const int want = s_slack_ns.load(std::memory_order_relaxed);
    if (!want || want == have) return;
    prctl(PR_SET_TIMERSLACK, (unsigned long)want);
    have = want;
}
static void ab_slack(int on) { s_slack_ns = on ? 1 : 50000; }
#else
static void slack_apply(void) {}
#endif

/* macOS: timer coalescing, the same thing larger. A timed sleep may end late
 * by a share of its length that the thread's QoS sets (sysctl
 * kern.timer_coalesce_tier*): at the default QoS (latency tier 1) a quarter
 * of it, up to 5 ms; at user-interactive (tier 0) an eighth, up to 1 ms. The
 * title's frame limiter (008EDBE8) sleeps for its wait less 2 ms and spins
 * out the rest, so a sleep more than 2 ms late is a late frame: at the 60 cap
 * the limiter's ~9.6 ms sleeps came back 3.2 ms late at the median (5.1 at
 * the 90th percentile; PS3_FTRACE, Ch.5 "One"), and every level ran at
 * 52-54 fps. The guest's main thread and its RenderingThreads run at
 * user-interactive QoS. A thread takes it at its next guest sleep: QoS is
 * the calling thread's to set, as prctl's slack is on Linux. DOD3_AB=qos
 * switches it against the QoS the thread started with: on an M1 Pro in
 * "One", 59.8 against 53.6 fps (+6.20 +/- 0.22 over 56 pairs), frames over
 * 25 ms 0.6 against 13.3 per 1000. */
#ifdef __APPLE__
static std::atomic<int> s_qos_ui{ 1 };
static void qos_apply(void)
{
    static thread_local int have = -1;           /* -1: not looked at; 0: not one of ours */
    static thread_local qos_class_t was = QOS_CLASS_DEFAULT;
    if (have == 0) return;
    if (have < 0) {
        char name[64] = "";
        pthread_getname_np(pthread_self(), name, sizeof name);
        if (strcmp(name, "main") != 0 && strncmp(name, "RenderingThread", 15) != 0) {
            have = 0;
            return;
        }
        was = qos_class_self();
        if (was == QOS_CLASS_UNSPECIFIED) was = QOS_CLASS_DEFAULT;
        have = 2;                                /* 2: as it started; 1: user-interactive */
    }
    const int want = s_qos_ui.load(std::memory_order_relaxed) ? 1 : 2;
    if (want == have) return;
    pthread_set_qos_class_self_np(want == 1 ? QOS_CLASS_USER_INTERACTIVE : was, 0);
    have = want;
}
static void ab_qos(int on) { s_qos_ui = on; }
#else
static void qos_apply(void) {}
#endif
#if defined(__linux__) || defined(__APPLE__)
/* ps3recomp's sys_lwmutex on the lock word (the queue after 1 ms) against the queue alone (LWM_KERNEL=1). */
extern "C" void ppu_lwm_set_kernel(int on);
static void ab_lwmword(int on) { ppu_lwm_set_kernel(!on); }
#endif

/* DOD3_USLEEP_SITES=1: guest sleeps counted by caller (the guest lr at the
 * usleep, so the return address into whoever called appSleep and friends)
 * and host thread, the top ones printed every 5 s with PPU_WAITPROF's report.
 * Which loop a sleeping thread polls in, when PPU_WAITPROF only names the
 * function that makes the syscall. */
static int s_usleep_sites = -1;
struct UsleepSite {
    std::atomic<uint64_t> key{ 0 };   /* lr << 32 | tid, 0 = free */
    std::atomic<uint64_t> n{ 0 }, us{ 0 };
};
static UsleepSite s_us_site[512];
static void usleep_site_note(uint32_t lr, uint64_t usec)
{
    const uint64_t key = ((uint64_t)lr << 32) | (uint32_t)GetCurrentThreadId();
    for (uint32_t i = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 55), k = 0; k < 512; k++, i = (i + 1) & 511) {
        uint64_t have = s_us_site[i].key.load(std::memory_order_relaxed);
        if (have == 0 && s_us_site[i].key.compare_exchange_strong(have, key)) have = key;
        if (have == key) {
            s_us_site[i].n.fetch_add(1, std::memory_order_relaxed);
            s_us_site[i].us.fetch_add(usec, std::memory_order_relaxed);
            return;
        }
    }
}
static void usleep_site_report(double secs)
{
    struct Row { uint32_t lr, tid; uint64_t n, us; };
    std::vector<Row> rows;
    for (auto& e : s_us_site) {
        const uint64_t k = e.key.load(), n = e.n.exchange(0), us = e.us.exchange(0);
        if (k && n) rows.push_back({ (uint32_t)(k >> 32), (uint32_t)k, n, us });
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.n > b.n; });
    for (size_t i = 0; i < rows.size() && i < 8; i++) {
        char name[32] = "?";
#ifdef __linux__
        char path[64];
        snprintf(path, sizeof path, "/proc/self/task/%u/comm", rows[i].tid);
        if (FILE* f = fopen(path, "r")) { if (fgets(name, sizeof name, f)) name[strcspn(name, "\n")] = 0; fclose(f); }
#endif
        fprintf(stderr, "[usleep-site] lr %08X  %-16s %7.0f/s  asked %6.1f us avg\n", rows[i].lr, name,
                rows[i].n / secs, (double)rows[i].us / (double)rows[i].n);
    }
}

static int guest_usleep_hook(uint32_t lr, uint64_t usec)
{
    slack_apply();
    qos_apply();
#ifdef __ANDROID__
    {
        static thread_local bool adpf_checked = false;
        if (!adpf_checked) {
            adpf_checked = true;
            char name[32] = "";
            if (pthread_getname_np(pthread_self(), name, sizeof name) == 0 &&
                strncmp(name, "RenderingThread", 15) == 0) {
                dod3_adpf_register_thread((int32_t)syscall(SYS_gettid));
            }
        }
    }
#endif
    if (s_usleep_sites < 0) s_usleep_sites = getenv("DOD3_USLEEP_SITES") ? 1 : 0;
    if (s_usleep_sites) usleep_site_note(lr, usec);
    if (s_trace) trace(1, lr, (uint32_t)usec);
    if (!s_kick_busy.load(std::memory_order_relaxed) ||
        vm_read32(ppu_hle_inject_base + 0x2000u) != vm_read32(ppu_hle_inject_base + 0x2004u))
        fifo_kick();
    if (DOD3_A_RT_IDLE_POLL_LR && lr == DOD3_A_RT_IDLE_POLL_LR) return rt_idle_poll(usec);
    if (!s_fast_poll_lr || lr != s_fast_poll_lr || usec > 100000) return 0;
    /* A label written since this thread last looked: let it look again now.
     * (It reads the label, then calls here; one written in between would
     * otherwise be noticed a timeout later.) */
    static thread_local uint64_t labels_seen = 0;
    const uint64_t gl = s_label_gen.load();
    if (gl != labels_seen) {
        labels_seen = gl;
        s_fp_calls++;
        s_fp_early++;
        return 1;
    }
    const uint64_t g = s_drain_gen.load();
    const auto t0 = std::chrono::steady_clock::now();
    s_drain_waiters.fetch_add(1);
    bool early;
    {
        std::unique_lock<std::mutex> lk(s_drain_mu);
        early = s_drain_cv.wait_for(lk, std::chrono::microseconds(usec),
                                    [g, gl] { return s_drain_gen.load() != g || s_label_gen.load() != gl; });
    }
    s_drain_waiters.fetch_sub(1);
    labels_seen = s_label_gen.load();
    s_fp_calls++;
    if (early) s_fp_early++;
    s_fp_us +=
        (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
    return 1;
}
extern "C" void dod3_load_log_start(void);
extern "C" void dod3_boot_mark(const char* what);
#ifdef __APPLE__
extern "C" void mac_prof_start(void);
#endif
extern "C" int ppu_waitprof_on(void);
extern "C" void ppu_waitprof_report(double window_s);

/* The draw engine's RSX_HITCH_LOG hook (see the frame clock below). */
extern "C" void (*g_rsx_hitch_hook)(double frame_ms);
static void hitch_to_profiler(double ms)
{
    trace_dump(ms);
    if (!getenv("DOD3_PROF")) return;
#ifdef _WIN32
    /* Handed to the profiler thread: symbolising here, on the walker, could
     * deadlock against the profiler's thread suspension. */
    const uint64_t now = dod3_now_us();
    win_prof_slow_frame_async(now - (uint64_t)(ms * 1000.0), now, ms);
#else
    (void)ms;
#endif
}

/* DOD3_FPS=<n> locks the frame rate at n (30, 60, 120, 240, or any other);
 * DOD3_FPS=uncapped (or 0) removes the cap. Unset, the title keeps its own
 * 30 fps scheme.
 *
 * The title caps itself in UE3's appUpdateTimeAndHandleMaxTickRate
 * (func_008EDC78): every frame it sleeps until 1/GetMaxTickRate() s have
 * passed. GetMaxTickRate is UEngine's frame-rate smoothing (bSmoothFrameRate,
 * MinSmoothedFrameRate 22, MaxSmoothedFrameRate 30 in Coalesced_INT): a
 * running average of the frame rate over ~300 frames, clamped to [22, 30].
 * GetMaxTickRate itself is replaced (fps_install_override): it returns n, or
 * 0 for no cap, so there is no smoothing at all. (Scaling the limiter's
 * numerator instead left the cap following the average: after a heavy scene
 * the title held itself at 44 fps on frames that could have run at 60.) The
 * numerator (DOD3_A_FPS_NUMERATOR, 1.0) is only checked, as a sign that this
 * is the right build.
 *
 * The title's vblank handler flips on every second vblank, so the vblank
 * runs at DOD3_VBLANK_MULT * n Hz (default 8: 480 Hz at 60; 2000 Hz when
 * uncapped) and a late frame waits at most a fraction of a ms for it. The
 * title moves its pawns in 1/60 s steps with a part step for what is left
 * of a frame; gravity in a part step is weighted here
 * (src/patches/pawn_step.cpp), without which jumps lost height at every
 * rate above 60, and a projectile past its range is let run out
 * (src/patches/projectile_expiry.cpp), without which the dragon's homing
 * volley did not fire above 100, and the part of the Intoner gauge's drain
 * that the title cuts off each frame is carried over
 * (src/patches/gauge_drain.cpp), without which the gauge ran down more
 * slowly at every rate above 30 and not at all above 150. Two things the
 * title does once a frame, whatever the frame's time, go by that time
 * here: the wave that uncovers a text a letter at a time
 * (src/patches/text_reveal.cpp) and the push that keeps the player's pawn
 * clear of a boxed-in camera (src/patches/camera_push.cpp); both ran twice
 * as fast at 60 as on the console, four times at 120. Above 120 fps the
 * rest of its timing is untested.
 *
 * DOD3_FPS=adaptive is a cap that follows the scene (fps_adaptive_rate
 * below): as fast as the frames can be made evenly, and never over 120.
 *
 * With any cap the renderer shows the frames at even intervals too
 * (rsx_present_pace.h: the cap evens out when frames start, not when they
 * are finished). With none there is no slack to do it in. */
extern "C" void rsx_present_pace_enable(int on);
extern "C" void rsx_present_pace_period(double seconds);
extern "C" double rsx_present_pace_spacing(void);
static unsigned s_fps_target;        /* for the vblank rate; 0 = the title's own */
static unsigned s_vblank_mult = 2;
static int s_fps_lock = -1;     /* -1 the title's own cap, 0 none, n locked */
static int s_fps_adaptive;      /* with s_fps_lock 0: the cap follows the scene */
/* Bumped by every change of the above, so the frame clock re-derives its
 * vblank period: the Graphics Settings page changes DOD3_FPS while running. */
static std::atomic<unsigned> s_fps_gen{ 0 };
static void apply_fps_unlock(void)
{
    const char* e = getenv("DOD3_FPS");
    if (!e || !*e) {
        if (s_fps_lock >= 0) fprintf(stderr, "[fps] the title's own frame rate\n");
        s_fps_lock = -1;
        s_fps_target = 0;
        s_vblank_mult = 2;
        s_fps_gen++;
        rsx_present_pace_enable(1);
        rsx_present_pace_period(0.0);
        return;
    }
    const bool adaptive = !strcmp(e, "adaptive");
    const bool unlimited = adaptive || !strcmp(e, "uncapped") || !strcmp(e, "0");
    char* tail = nullptr;
    const long parsed = unlimited ? 0 : strtol(e, &tail, 10);
    if (!unlimited && (*tail || parsed < 10 || parsed >= INT32_MAX)) {
        fprintf(stderr, "[fps] DOD3_FPS=%s ignored\n", e);
        return;
    }
    const int fps = (int)parsed;
    const uint32_t addr = DOD3_A_FPS_NUMERATOR;
    const uint32_t word = vm_read32(addr);
    if (word != 0x3F800000u) {           /* 1.0f: anything else is another build */
        fprintf(stderr, "[fps] DOD3_FPS=%s ignored: 0x%08X holds 0x%08X, not 1.0 -- not BLUS31197 %s?\n", e, addr, word,
                DOD3_EBOOT_NAME);
        return;
    }
    s_fps_lock = fps;
    s_fps_adaptive = adaptive;
    rsx_present_pace_enable(fps != 0 || adaptive);
    rsx_present_pace_period(fps ? 1.0 / fps : 0.0);
    s_fps_target = fps ? (unsigned)fps : 250u;
    s_vblank_mult = 8;
    if (const char* m = getenv("DOD3_VBLANK_MULT"))
        if (atoi(m) >= 2) s_vblank_mult = (unsigned)atoi(m);
    s_fps_gen++;
    if (fps)
        fprintf(stderr, "[fps] frame rate locked at %d (smoothing off, vblank %u Hz)\n", fps,
                s_vblank_mult * s_fps_target);
    else
        fprintf(stderr, "[fps] frame rate %s (smoothing off, vblank %u Hz)\n", adaptive ? "adaptive" : "uncapped",
                s_vblank_mult * s_fps_target);
}

/* The rendering thread's idle tick. With no render commands to run -- a
 * movie playing, a loading screen up while the game thread loads -- Unreal's
 * rendering thread ticks its tickables (the Bink player, the loading screen)
 * itself, at most GRenderingThreadMaxIdleTickFrequency times a second: 40 in
 * this title. A 29.97 fps movie's frames, each shown at the first tick after
 * it is due, therefore came out on a 25 ms grid: 25, 25, 50 ms, over and
 * over (measured: 1% of them within 3 ms of 33.4). The console's flip waited
 * for a 60 Hz vblank on top of that; here a frame is shown as it is made, so
 * the grid was the pacing.
 *
 * While a movie plays (the renderer sees its planes uploaded) the tick runs
 * at 1000 Hz: the player only decodes and shows a frame when one is due, so
 * nothing more is drawn, and the frames come 33.4 ms apart within a
 * millisecond or two (96% within 3 ms). The thread's load is the same 35% of
 * a core: its idle loop spins either way. Otherwise a tick draws a frame of
 * the loading screen, so the tick is the frame-rate cap (DOD3_FPS; 120 when
 * uncapped, the title's 40 with its own 30 fps scheme).
 * DOD3_RENDER_TICK_HZ=<hz> fixes it at one value; 40 is the title's own. */
extern "C" volatile unsigned g_rsx_video_plane_uploads;   /* rsx_draw_engine.c */
extern "C" void rsx_draw_engine_known_pipelines(const unsigned long long* keys, unsigned n);
extern "C" void rsx_draw_engine_session_report(void);
extern "C" double rsx_draw_engine_run_seconds(void);
extern "C" void (*ps3_fs_open_hook)(const char* guest_path);   /* ps3recomp runtime/ppu/ppu_fs.cpp */
/* "[level] <map> at <n> s": a map package (<name>_MAP.XXX) opened. A level
 * streams in a few of them (its parts and its event map); each is named once
 * a run, so the log says where a slowdown or a crash happened. */
static void level_open_hook(const char* gpath)
{
    const char* name = strrchr(gpath, '/');
    name = name ? name + 1 : gpath;
    const size_t n = strlen(name);
    if (n <= 8 || strcmp(name + n - 8, "_MAP.XXX") != 0) return;
    static std::mutex mu;
    static std::set<std::string> seen;
    std::lock_guard<std::mutex> lock(mu);
    if (!seen.insert(std::string(name, n - 4)).second) return;
    fprintf(stderr, "[level] %.*s at %.0f s\n", (int)(n - 4), name, rsx_draw_engine_run_seconds());
}
static void render_tick_poll(uint64_t now)
{
    static uint64_t next, last_video;
    static unsigned seen;
    static float fixed = -1.0f, current = 40.0f;
    static bool ok = true;
    if (now < next || !ok) return;
    next = now + 50000;
    if (fixed < 0.0f) {
        const char* e = getenv("DOD3_RENDER_TICK_HZ");
        fixed = e && *e ? (float)atof(e) : 0.0f;
        if (fixed != 0.0f && !(fixed >= 10.0f && fixed <= 2000.0f)) fixed = 0.0f;
    }
    const unsigned v = g_rsx_video_plane_uploads;
    if (v != seen) {
        seen = v;
        last_video = now;
    }
    const bool movie = last_video && now - last_video < 500000;
    float hz = fixed;
    if (hz == 0.0f) {
        if (movie)
            hz = 1000.0f;
        else if (s_fps_lock < 0)
            hz = 40.0f;                                   /* the title's own scheme */
        else
            hz = s_fps_lock == 0 ? 120.0f : (float)(s_fps_lock < 40 ? 40 : s_fps_lock);
    }
    if (hz == current) return;
    const uint32_t addr = DOD3_A_RENDER_IDLE_TICK_HZ;
    uint32_t was, bits;
    memcpy(&was, &current, 4);
    if (vm_read32(addr) != was) {   /* 40.0f at first: anything else is another build */
        fprintf(stderr, "[movie] the rendering thread's idle tick is not where it should be (0x%08X holds 0x%08X)\n",
                addr, vm_read32(addr));
        ok = false;
        return;
    }
    memcpy(&bits, &hz, 4);
    vm_write32(addr, bits);
    current = hz;
}

/* src/ui/settings_menu.cpp, after it sets DOD3_FPS. */
void dod3_fps_reload() { apply_fps_unlock(); }

/* DOD3_UNFOCUSED: what the game does while its window is in the background.
 * Unset, it keeps running. "mute": the audio plays as silence. "pause": the
 * frame clock below stops -- no vblanks, flips or FIFO drains, so the title
 * stops at its next frame -- the mixer stops reading the audio ports, and the
 * guest clocks stand still (sys_timer.c), so music, movies and timers pick up
 * where they were. The System Settings page sets it while running. */
static std::atomic<int> s_unfocused{ 0 };   /* 0 run, 1 mute, 2 pause */
static void apply_unfocused(void)
{
    const char* e = getenv("DOD3_UNFOCUSED");
    s_unfocused = (!e || !*e) ? 0 : !strcmp(e, "mute") ? 1 : !strcmp(e, "pause") ? 2 : 0;
}
void dod3_unfocused_reload() { apply_unfocused(); }
extern "C" volatile int g_audio_hold;                 /* cellAudio.c: 1 mute, 2 pause */
extern "C" void ps3_guest_clock_pause(int paused);   /* sys_timer.c */
extern "C" uint64_t ppu_timebase_now(void);           /* sys_timer.c: mftb */

#ifdef __APPLE__
extern "C" int rsx_metal_backend_window_focused(void);   /* the app active and the window key */
#endif
/* Linux: rsx_vulkan_engine_window_focused (rsx_vulkan_engine.h): the SDL window has the keyboard. */
static bool s_window_up;   /* the backend opened its window */

/* The title waits for its shaders (wait_for_shaders). DOD3_SHADER_WAIT
 * (dod3.ini; default 1): the title starts only once the renderer has built
 * the shipped list of pipelines (the warm-up, ps3recomp rsx_warmup.h) and
 * saved what it built where the next start finds it, as Dolphin's "Compile
 * Shaders Before Starting" and RPCS3's shader-cache load at boot do, while
 * the window shows the "Preparing shaders" bar; a pipeline the title needs
 * is then never built in play. 0: the warm-up runs beside the title, under
 * its threads, and what it has not built yet is built when first drawn. */
static bool shader_wait_on()
{
    static const bool on = [] {
        const char* e = getenv("DOD3_SHADER_WAIT");
        return !(e && e[0] == '0');
    }();
    return on;
}
static std::atomic<int> s_rsx_started{ 0 };       /* the renderer's start: 0 going on, 1 up, -1 failed */
static std::atomic<bool> s_guest_held{ false };   /* the title held at its start: the frame clock shows a black frame */

#ifdef __ANDROID__
static std::atomic<uint64_t> s_adpf_last_present_ns{ 0 };

static int64_t adpf_target_ns(void)
{
    if (s_fps_lock > 0) return 1000000000LL / s_fps_lock;
    if (s_fps_lock < 0) return 33333333LL;
    if (s_fps_adaptive) {
        int64_t ns = (int64_t)(rsx_present_pace_spacing() * 1e9);
        if (ns < 8333333LL) ns = 8333333LL;
        else if (ns > 33333333LL) ns = 33333333LL;
        return ns;
    }
    return 4166667LL;   /* uncapped: 240 Hz (4.17 ms) target so PowerHAL boosts even at ~158 fps */
}

static void adpf_reset_baseline(void)
{
    s_adpf_last_present_ns.store(0, std::memory_order_release);
    dod3_adpf_reset_clock();
}

static void adpf_on_present(void)
{
    if (s_guest_held.load(std::memory_order_acquire)) {
        adpf_reset_baseline();
        return;
    }
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const uint64_t now_ns = (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    const uint64_t prev_ns = s_adpf_last_present_ns.exchange(now_ns, std::memory_order_acq_rel);
    if (prev_ns != 0 && now_ns > prev_ns)
        dod3_adpf_frame(adpf_target_ns(), (int64_t)(now_ns - prev_ns));
}

extern "C" void dod3_android_on_background(void)
{
    dod3drivers::suspend_adreno_turbo();
    adpf_reset_baseline();
}

extern "C" void dod3_android_on_foreground(void)
{
    dod3drivers::apply_adreno_turbo();
    adpf_reset_baseline();
}

extern "C" void dod3_android_on_focus_gained(void)
{
    dod3drivers::boost_adreno_turbo_reapply();
    adpf_reset_baseline();
}
#endif

/* Is the game's window the one in front? DOD3_FOCUS_FILE=<path> (testing):
 * out of focus while that file exists. */
static bool window_focused(void)
{
    static const char* test = getenv("DOD3_FOCUS_FILE");
    if (test) {
        FILE* f = fopen(test, "rb");
        if (f) fclose(f);
        return !f;
    }
#ifdef _WIN32
    DWORD pid = 0;
    if (HWND w = GetForegroundWindow()) GetWindowThreadProcessId(w, &pid);
    return pid == GetCurrentProcessId();
#elif defined(__APPLE__)
    return !s_window_up || rsx_metal_backend_window_focused();   /* no window: nothing to leave */
#elif defined(PS3RECOMP_VULKAN_ENGINE_SDL)
    return !s_window_up || rsx_vulkan_engine_window_focused();
#else
    return true;
#endif
}

/* The frame clock asks every pass; the window is looked at 20 times a
 * second. 0 running, 1 muted, 2 paused. */
static int unfocused_hold(uint64_t now_us)
{
    static uint64_t last;
    static int hold;
#ifdef __ANDROID__
    static int last_tp;
    const int tp_paused = tp_is_paused();
    if (tp_paused == last_tp && now_us - last < 50000) return hold;
    last_tp = tp_paused;
#else
    if (now_us - last < 50000) return hold;
#endif
    last = now_us;
#ifdef __ANDROID__
    const int want = tp_paused ? 2 : (window_focused() ? 0 : s_unfocused.load());
#else
    const int want = window_focused() ? 0 : s_unfocused.load();
#endif
    if (want != hold) {
        static uint64_t paused_at, guest_at;
        if (want == 2) {
            ps3_guest_clock_pause(1);
            paused_at = now_us;
            guest_at = ppu_timebase_now();
#ifdef __ANDROID__
            adpf_reset_baseline();
#endif
        }
        g_audio_hold = want;
        if (hold == 2) {
            ps3_guest_clock_pause(0);
#ifdef __ANDROID__
            adpf_reset_baseline();
#endif
            /* what the title saw of the pause: the guest clock's step across it */
            fprintf(stderr, "[focus] resumed after %.1f s paused; the guest clock moved %.1f ms\n",
                    (now_us - paused_at) / 1e6, (ppu_timebase_now() - guest_at) * 1000.0 / 79800000.0);
        }
        fprintf(stderr, "[focus] %s\n",
                want == 2   ? "out of focus: paused"
                : want == 1 ? "out of focus: muted"
                            : "running");
        hold = want;
    }
    return hold;
}

/* The window was closed: end the process. Stopping only the rendering left
 * the guest running headless -- a dod3.exe nobody could see, holding the GPU
 * and the audio device until Task Manager found it. The guest threads cannot
 * be joined (they run lifted code with no exit path), so this is a hard exit
 * after the logs are flushed. */
#ifdef DOD3_PGO_GENERATE
/* DOD3_PGO=generate (CMakeLists.txt): the lifted code carries profile
 * counters. They are written to LLVM_PROFILE_FILE every 30 s and before the
 * hard exit below, because the bench kills the game rather than closing it
 * and a kill writes nothing. */
extern "C" int __llvm_profile_write_file(void);
static void pgo_writer_start(void)
{
    std::thread([] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(30));
            __llvm_profile_write_file();
        }
    }).detach();
}
static void pgo_write(void) { __llvm_profile_write_file(); }
#else
static void pgo_writer_start(void) {}
static void pgo_write(void) {}
#endif

/* Quit Game on the title and Select menus (src/ui/settings_menu.cpp): the exit the
 * window's close button takes, from the frame loop, once no save is being
 * written. */
extern "C" int ps3_savedata_busy(void);   /* libs/system/cellSaveData.c */
static std::atomic<bool> s_quit_asked;
static std::atomic<bool> s_quit_to_menu;
void dod3_quit()
{
    fprintf(stderr, "[menu] Quit Game\n");
    s_quit_asked = true;
}

/* EXIT TO MENU on the Android drawer: the game ends and the app opens the
 * launcher again. The guest cannot be unloaded, so the launcher runs in a
 * process of its own (LauncherActivity, :launcher): device_android.cpp
 * starts its activity, this process ends, and the launcher begins as at the
 * app's own start. */
extern "C" void dod3_quit_to_menu()
{
    fprintf(stderr, "[menu] Exit to Menu\n");
    s_quit_to_menu = true;
}
#ifdef __ANDROID__
extern "C" int dod3_android_restart_to_launcher(void);   /* src/os/android/device_android.cpp */
#endif

[[noreturn]] static void window_closed_exit(void)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (ps3_savedata_busy() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    fprintf(stderr, "[rsx] window closed -- exiting\n");
    rsx_draw_engine_session_report();
    fflush(stdout);
    fflush(stderr);
    pgo_write();
#ifdef _WIN32
    TerminateProcess(GetCurrentProcess(), 0);
#elif defined(PS3RECOMP_HOST_CONSOLE)
    ps3_console_exit(0);   /* the console is asked to close the title */
#else
#ifdef __ANDROID__
    /* _exit skips atexit: let the GPU's turbo go here, or the phone stays
     * at its highest clocks after the game (src/os/android/gpu_drivers.cpp) */
    dod3_adpf_shutdown();
    dod3drivers::release_adreno_turbo();
    /* Process exit reclaims the overlay. Waiting for device idle can hang on a lost surface. */
#endif
    _exit(0);
#endif
}

/* The engine checks the script packages (and the startup packages and INIs)
 * against a SHA-1 table compiled into the EBOOT -- "name\0" + 20 bytes, at
 * 0x019AD200 -- once they are loaded, and a mismatch is an "IO Failure" and
 * then the BROKEN_EXIT_GAMEDATA dialog. A package patched for the settings
 * menu (served through PS3_VFS_OVERLAY), or a mod's in the player's own
 * files, carries its own hash, written over the entry before the title runs
 * (patches/menu_patch.cpp). The hash is of the uncompressed package; of a
 * file that is not a package (COALESCED_INT.BIN), as it is.
 * DOD3_SHA_OVERRIDE=<name>=<40 hex digits>[,<name>=<hex>...] */
bool dod3_sha_override(const char* name, const uint8_t sha[20])
{
    const uint32_t lo = DOD3_A_SHA_TABLE_LO, hi = DOD3_A_SHA_TABLE_HI;
    const size_t n = strlen(name);
    for (uint32_t a = lo; a + n + 1 + 20 <= hi; a++)
        if (!memcmp(vm_base + a, name, n + 1)) {
            memcpy(vm_base + a + n + 1, sha, 20);
            return true;
        }
    return false;
}

static void apply_sha_overrides(void)
{
    const char* e = getenv("DOD3_SHA_OVERRIDE");
    if (!e || !*e) return;
    std::string all(e);
    size_t p = 0;
    while (p < all.size()) {
        size_t q = all.find(',', p);
        if (q == std::string::npos) q = all.size();
        const std::string item = all.substr(p, q - p);
        p = q + 1;
        const size_t eq = item.find('=');
        std::vector<uint8_t> sha;
        const bool ok = eq != std::string::npos && dod3setup::from_hex(item.substr(eq + 1), &sha) && sha.size() == 20;
        const std::string name = ok ? item.substr(0, eq) : item;
        if (!ok || !dod3_sha_override(name.c_str(), sha.data()))
            fprintf(stderr, "[sha] DOD3_SHA_OVERRIDE: '%s' not applied\n", item.c_str());
        else
            fprintf(stderr, "[sha] %s: hash replaced\n", name.c_str());
    }
}

/* DOD3_FPS=adaptive: the cap for this frame, from the time the last frames
 * took to make.
 *
 * With no cap a frame is shown as soon as it is made, and the frames of one
 * scene take from 5 to 20 ms: half of them differ from the one before by
 * more than 15%. The title moves everything by the time the last frame took,
 * and that frame is on screen for the time the next one takes, so a turn of
 * the camera at a steady stick comes out at 60 to 210 degrees a second from
 * one frame to the next (115 on average): the picture judders although the
 * frame rate is high. A cap makes it even -- every frame that is made in
 * time lasts exactly as long as the one before -- and this one is the
 * highest of a ladder of rates that the scene holds: the rate at which 95 in
 * 100 of the frames of the last second and a half were made in time, with
 * 4% to spare. It steps down as soon as that is no longer so, and up to the
 * rate within reach (with 10% to spare) when one has been for two seconds
 * on end, so it stays put for long stretches, which is what lets the
 * renderer space the presents evenly as well (rsx_present_pace.h: it is
 * told the cap). 120 is the top: the title's physics
 * hold to it. (The cutscenes run at 30 by the title's own doing, so the cap
 * is 30 as one ends, and is back up a second or two into play.)
 *
 * The limiter hands GetMaxTickRate the time since it last returned: the time
 * the frame took to make, without the wait.
 *   DOD3_FPS_ADAPT=<quantile>,<margin>,<seconds>   0.95,1.04,1.5
 *   DOD3_FPS_ADAPT_LOG=1   the cap, every 2 s */
static double fps_adaptive_rate(double work)
{
    enum { MAXN = 480 };
    static const double kRates[] = { 120, 110, 100, 90, 80, 72, 66, 60, 55, 50, 45, 40, 36, 33, 30 };
    const int nrates = (int)(sizeof kRates / sizeof kRates[0]);
    static double ring[MAXN];   /* the last frames' times, newest at `at` - 1 */
    static int n, at, cur = 0, up_run;
    static double q = -1.0, margin = 1.04, span = 1.5;
    static int log = 0;
    if (q < 0.0) {
        q = 0.95;
        if (const char* e = getenv("DOD3_FPS_ADAPT")) {
            double a = 0, b = 0, c = 0;
            const int got = sscanf(e, "%lf,%lf,%lf", &a, &b, &c);
            if (got >= 1 && a >= 0.3 && a <= 1.0) q = a;
            if (got >= 2 && b >= 1.0 && b <= 1.5) margin = b;
            if (got >= 3 && c >= 0.25 && c <= 4.0) span = c;
        }
        log = getenv("DOD3_FPS_ADAPT_LOG") != nullptr;
    }
    static bool named = false;
    if (!named) {
        named = true;
        rsx_present_pace_period(1.0 / kRates[cur]);
    }
    /* A load, a pause, the first frame: not a frame of play. */
    if (!(work > 0.0) || work > 0.1) return kRates[cur];
    ring[at] = work;
    at = (at + 1) % MAXN;
    if (n < MAXN) n++;
    /* The frames of the last `span` seconds at the present rate. */
    int win = (int)(span * kRates[cur] + 0.5);
    if (win < 16) win = 16;
    if (win > n) win = n;
    if (win < 16) return kRates[cur];
    double tmp[MAXN];
    for (int i = 0; i < win; i++) tmp[i] = ring[(at - 1 - i + MAXN) % MAXN];
    const int k = (int)(q * (double)(win - 1) + 0.5);
    std::nth_element(tmp, tmp + k, tmp + win);
    const double need = tmp[k] * margin;
    /* The highest rate whose frame is long enough. */
    int fit = nrates - 1;
    for (int i = 0; i < nrates; i++)
        if (1.0 / kRates[i] >= need) {
            fit = i;
            break;
        }
    const int was = cur;
    if (fit > cur) {   /* too fast for the scene: down at once */
        cur = fit;
        up_run = 0;
    } else if (fit < cur) {
        /* A faster rate is within reach: with more to spare than it takes
         * to stay, and for two seconds without a break (from 30, where the
         * cutscenes leave it, in half a second). */
        int reach = cur;
        for (int i = 0; i < cur; i++)
            if (1.0 / kRates[i] >= need * 1.06) {
                reach = i;
                break;
            }
        if (reach < cur) {
            if (++up_run >= (int)(kRates[cur] * (cur == nrates - 1 ? 0.5 : 2.0))) {
                cur = reach;
                up_run = 0;
            }
        } else
            up_run = 0;
    } else
        up_run = 0;
    if (cur != was) rsx_present_pace_period(1.0 / kRates[cur]);
    if (log) {
        static uint64_t next;
        static unsigned frames, late;
        frames++;
        if (work > 1.0 / kRates[cur]) late++;
        const uint64_t t = dod3_now_us();
        if (t >= next) {
            fprintf(stderr, "[fps] adaptive: cap %.0f (frames made in %.2f ms at the quantile; %u of %u late)\n",
                    kRates[cur], tmp[k] * 1000.0, late, frames);
            next = t + 2000000;
            frames = late = 0;
        }
    }
    return kRates[cur];
}

#ifdef __ANDROID__
static inline bool vm_page_readable(uint32_t addr, uint32_t len)
{
    if (!addr || addr + len < addr) return false;
    for (uint32_t p = addr >> 16; p <= (addr + len - 1u) >> 16; p++)
        if (!(__atomic_load_n(&g_ppu_vm_page[p], __ATOMIC_RELAXED) & PPU_VM_PAGE_RD)) return false;
    return true;
}

/* Weak-SoC CPU/skinning clamp (Android): caps AWorldInfo.MaxPhysicsSubsteps
 * (wi + 0x574) and ASqex03GameInfo dynamic NPC LOD distances (gi + 0x2B9C..0x2BAC)
 * when DOD3_PHYSICS_SUBSTEPS / DOD3_NPC_LOD (or DOD3_LOW_RAM=1) request it. */
static void dod3_clamp_physics_substeps(void)
{
    const char* lr = getenv("DOD3_LOW_RAM");
    const bool low_ram = lr && strcmp(lr, "1") == 0;

    int substeps_cap = 0;
    if (const char* v = getenv("DOD3_PHYSICS_SUBSTEPS"); v && *v) {
        const int n = atoi(v);
        if (n >= 1 && n <= 5) substeps_cap = n;
    } else if (low_ram) {
        substeps_cap = 2;
    }

    int npc_lod = 0;
    if (const char* v = getenv("DOD3_NPC_LOD"); v && *v) {
        if (!strcmp(v, "med") || !strcmp(v, "1")) npc_lod = 1;
        else if (!strcmp(v, "low") || !strcmp(v, "2")) npc_lod = 2;
    } else if (low_ram) {
        npc_lod = 2;
    }

    if (!substeps_cap && !npc_lod) return;

    if (!vm_page_readable(DOD3_A_GWORLD, 4)) return;
    const uint32_t world = vm_read32(DOD3_A_GWORLD);
    if (!world || !vm_page_readable(world + 0x50u, 4)) return;
    const uint32_t level = vm_read32(world + 0x50u);
    if (!level || !vm_page_readable(level + 0x3Cu, 4)) return;
    const uint32_t actors = vm_read32(level + 0x3Cu);
    if (!actors || !vm_page_readable(actors, 4)) return;
    const uint32_t wi = vm_read32(actors);
    if (!wi) return;

    if (substeps_cap > 0 && vm_page_readable(wi + 0x574u, 4)) {
        const uint32_t cur = vm_read32(wi + 0x574u);
        if (cur > (uint32_t)substeps_cap && cur <= 16u)
            vm_write32(wi + 0x574u, (uint32_t)substeps_cap);
    }

    if (npc_lod > 0 && vm_page_readable(wi + 0x434u, 4)) {
        const uint32_t gi = vm_read32(wi + 0x434u);
        if (gi && vm_page_readable(gi + 0x2B9Cu, 0x14u)) {
            const float d1 = npc_lod == 1 ? 1500.0f : 800.0f;
            const float d2 = npc_lod == 1 ? 3000.0f : 1600.0f;
            const float c1 = npc_lod == 1 ? 1000.0f : 500.0f;
            const float c2 = npc_lod == 1 ? 2000.0f : 1000.0f;
            const int32_t thr = npc_lod == 1 ? 8 : 4;
            const struct {
                uint32_t off;
                float cap;
            } dists[] = {
                { 0x2B9Cu, d1 },
                { 0x2BA0u, d2 },
                { 0x2BA4u, c1 },
                { 0x2BA8u, c2 },
            };
            for (const auto& d : dists) {
                const uint32_t raw = vm_read32(gi + d.off);
                float cur;
                memcpy(&cur, &raw, 4);
                if (cur > d.cap && cur <= 100000.0f) {
                    uint32_t bits;
                    memcpy(&bits, &d.cap, 4);
                    vm_write32(gi + d.off, bits);
                }
            }
            const int32_t cur_thr = (int32_t)vm_read32(gi + 0x2BACu);
            if (cur_thr > thr && cur_thr <= 256)
                vm_write32(gi + 0x2BACu, (uint32_t)thr);
        }
    }
}
#endif

/* The replacement GetMaxTickRate: f1 = the lock, 0 for none; the title's
 * own (0x00424460, a leaf) when there is no lock. */
static void fps_get_max_tick_rate(ppu_context* ctx)
{
#ifdef __ANDROID__
    static uint32_t s_clamp_tick = 0;
    if ((s_clamp_tick++ % 30u) == 0u) dod3_clamp_physics_substeps();
#endif
    if (s_fps_lock < 0) {
        DOD3_FN_GET_MAX_TICK_RATE(ctx);
        return;
    }
    if (s_fps_lock == 0 && s_fps_adaptive) {
        ctx->fpr[1] = (double)(float)fps_adaptive_rate(ctx->fpr[1]);
        return;
    }
    ctx->fpr[1] = (double)(float)(s_fps_lock > 0 ? s_fps_lock : 0);
}
extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));

/* GetMaxTickRate is a virtual (GEngine's vtable + 0x138, GEngine at
 * 0x01999164), so it is replaced in the function registry the virtual call
 * resolves through, once the engine object exists. */
static void fps_install_override(void)
{
    static int done = 0;
    if (done) return;
    const uint32_t engine = vm_read32(DOD3_A_GENGINE);
    if (!engine) return;
    const uint32_t vtable = vm_read32(engine);
    if (!vtable) return;
    const uint32_t opd = vm_read32(vtable + 0x138u);
    const uint32_t code = opd ? vm_read32(opd) : 0;
    if (!code) return;
    done = 1;
    ppu_register_function(code, fps_get_max_tick_rate);
    fprintf(stderr, "[fps] GetMaxTickRate (0x%08X, engine 0x%08X) replaced: %s\n", code, engine,
            s_fps_lock < 0 ? "the title's own"
            : s_fps_lock   ? "fixed cap"
                           : "no cap");
}

#ifdef __APPLE__
extern "C" uint32_t g_rsx_engine_frame;
/* DOD3_STALL_SAMPLE=<dir>: a watchdog for hitches. When no frame has been
 * presented for 300 ms it runs `sample` on this process for a second, so
 * the stacks of every thread are taken while the stall is happening, and it
 * logs how long each stall lasted. At most 12 samples a run, 2 s apart. */
static void* stall_watch(void* arg)
{
    const char* dir = (const char*)arg;
    /* DOD3_STALL_MS / DOD3_STALL_MAX: the threshold (default 300) and how many
     * samples a run may take (default 12). */
    const uint64_t thr_us = (getenv("DOD3_STALL_MS") ? (uint64_t)atoi(getenv("DOD3_STALL_MS")) : 300u) * 1000u;
    const int max_n = getenv("DOD3_STALL_MAX") ? atoi(getenv("DOD3_STALL_MAX")) : 12;
    uint32_t last = g_rsx_engine_frame;
    uint64_t last_t = dod3_now_us(), last_sample = 0, stall_from = 0;
    int n = 0;
    for (;;) {
        usleep(20000);
        const uint32_t f = g_rsx_engine_frame;
        const uint64_t t = dod3_now_us();
        if (f != last) {
            if (stall_from) fprintf(stderr, "[stall] frame %u came after %.0f ms\n", f, (t - last_t) / 1000.0);
            last = f;
            last_t = t;
            stall_from = 0;
            continue;
        }
        if (!f || t - last_t < thr_us) continue;
        if (!stall_from) stall_from = t;
        if (n < max_n && t - last_sample > 2000000 && stall_from == t) {
            char path[512], pid[16];
            snprintf(path, sizeof path, "%s/stall_%02d_f%u.txt", dir, n, f);
            snprintf(pid, sizeof pid, "%d", (int)getpid());
            char* const argv[] = { (char*)"/usr/bin/sample", pid, (char*)"1", (char*)"-file", path, NULL };
            pid_t child;
            if (posix_spawn(&child, "/usr/bin/sample", NULL, NULL, argv, environ) == 0) {
                fprintf(stderr, "[stall] no present for %llu ms after frame %u -> %s\n",
                        (unsigned long long)(thr_us / 1000), f, path);
                n++;
                last_sample = t;
            }
        }
    }
    return NULL;
}
#endif

#ifdef __APPLE__
/* DOD3_STUTTER_MS=<n> also starts this: at every present it reads each host
 * thread's CPU time, and for a frame slower than n ms prints the threads that
 * used the CPU during it ([stutter-cpu]). The guest-side [stutter] report
 * sees syscalls; this sees the host -- which thread actually burned the
 * frame, the RSX walker (this process's main thread) included. */
static void* cpu_watch(void*)
{
    pthread_setname_np("stutter cpu watch");
    const uint64_t thr_us = (uint64_t)atoi(getenv("DOD3_STUTTER_MS")) * 1000u;
    struct Snap {
        std::string name;
        uint64_t cpu_us;
    };
    std::map<uint64_t, Snap> prev;
    uint32_t last = 0;
    uint64_t last_t = 0;
    for (;;) {
        usleep(1000);
        const uint32_t f = g_rsx_engine_frame;
        if (f == last) continue;
        const uint64_t t = dod3_now_us();
        std::map<uint64_t, Snap> cur;
        thread_act_array_t th;
        mach_msg_type_number_t n = 0;
        if (task_threads(mach_task_self(), &th, &n) == KERN_SUCCESS) {
            for (mach_msg_type_number_t i = 0; i < n; i++) {
                thread_identifier_info_data_t idi;
                mach_msg_type_number_t c1 = THREAD_IDENTIFIER_INFO_COUNT;
                thread_extended_info_data_t ext;
                mach_msg_type_number_t c2 = THREAD_EXTENDED_INFO_COUNT;
                if (thread_info(th[i], THREAD_IDENTIFIER_INFO, (thread_info_t)&idi, &c1) == KERN_SUCCESS &&
                    thread_info(th[i], THREAD_EXTENDED_INFO, (thread_info_t)&ext, &c2) == KERN_SUCCESS)
                    cur[idi.thread_id] = { ext.pth_name[0] ? ext.pth_name : "?",
                                           (ext.pth_user_time + ext.pth_system_time) / 1000u };
                mach_port_deallocate(mach_task_self(), th[i]);
            }
            vm_deallocate(mach_task_self(), (vm_address_t)th, n * sizeof(thread_act_t));
        }
        if (last && t - last_t >= thr_us) {
            std::vector<std::pair<uint64_t, std::string>> used;
            for (auto& [id, sn] : cur) {
                auto it = prev.find(id);
                const uint64_t d = sn.cpu_us - (it != prev.end() ? it->second.cpu_us : 0);
                if (d >= 3000) used.push_back({ d, sn.name });
            }
            std::sort(used.rbegin(), used.rend());
            std::string line;
            char buf[96];
            for (size_t i = 0; i < used.size() && i < 10; i++) {
                snprintf(buf, sizeof buf, "%s%s %.0f", i ? ", " : "", used[i].second.c_str(), used[i].first / 1000.0);
                line += buf;
            }
            fprintf(stderr, "[stutter-cpu] frames %u-%u took %.0f ms; CPU ms by host thread: %s\n", last, f,
                    (t - last_t) / 1000.0, line.c_str());
        }
        prev.swap(cur);
        last = f;
        last_t = t;
    }
    return NULL;
}
#endif

/* DOD3_AB=<switch>[,<seconds>]: an A/B test inside one run. Two runs of the
 * same battle differ by 3 fps for no reason at all (the scene is not
 * deterministic), which hides any change worth less than that; so this flips
 * one run-time switch every <seconds> (default 4), counts the flips the title
 * requested in each window, and reports the paired difference between
 * neighbouring windows, where the scene is the same. Windows before
 * DOD3_AB_FROM seconds (default 70: boot and menus) are not counted.
 *   stores   the lifted code's inline store path on / every store a call
 *   icall    ps3_indirect_call's fast path on / the full path always
 *   labelwake  the fence poll woken by the walker's label writes / by the
 *            end of a drain pass only
 *   querysync  the GPU round trip for occlusion counts before their fence
 *            lands / the fence at once (RSX_QUERY_NOSYNC: objects flicker)
 *   queryasync  the query fence's label held back until the GPU is past the
 *            queries while the walker goes on / the walker waits there
 *            (RSX_QUERY_ASYNC)
 *   jcpar    SPURS job chains: jobs on 4 pool workers / one after another
 *            on the calling thread (SPURS_JC_PAR)
 *   mstwin   MSAA: snapshots read the multisampled twin and passes without
 *            a depth target draw into it / the twin resolved first and those
 *            passes single-sampled (RSX_MS_TWIN)
 *   fifofast the RSX walker's fast paths (constant and program uploads in
 *            runs, the old method processor only where it is still read) /
 *            every word through both, as before
 *   engslow  the draw engine's per-draw paths as before its caches and
 *            indexes / as now (RSX_ENGINE_SLOW; note the inverted sense)
 *   usleepspin  (Windows) guest sleeps of 0.5-1 ms on a timer with a short
 *            spin at the end / spun for their whole length
 *   pumpsleep  GCM callbacks delivered at guest sleeps too / at HLE calls
 *            only
 *   hleindex HLE calls find their handler through an index / by scanning
 *   texreads only the texture units the fragment program samples are bound
 *            / every unit that is switched on (RSX_BIND_UNREAD)
 *   kickhr   (Windows) the walker's wait between drains on an event and a
 *            high-resolution timer / on the condition variable
 *   slack    (Linux) every thread's timer slack 1 ns (the default) / the
 *            kernel's 50 us, applied at each guest sleep and walker pass
 *   earlysubmit  (Windows, and Linux's Vulkan engine) the recorded draws handed to the GPU every
 *            RSX_SUBMIT_EVERY records (default 256) / at fences and the
 *            present only
 *   none     nothing: the control, which has to report no difference
 * On Windows each report also gives the CPU time per frame of the busiest
 * threads in either state (thread cycle counters, so exact): a switch that
 * changes the frame rate without changing anyone's work per frame changed
 * how long somebody waits. */
extern "C" int g_ppu_vm_slow_stores;
extern "C" void ppu_vm_slow_any_update(void);
static void ab_stores(int on)
{
    g_ppu_vm_slow_stores = on ? 0 : 1;
    ppu_vm_slow_any_update();
}
extern "C" int g_ppu_icall_full;
static void ab_icall(int on) { g_ppu_icall_full = on ? 0 : 1; }
static void ab_labelwake(int on) { s_label_wake.store(on); }
extern "C" int g_rsx_query_nosync;
static void ab_querysync(int on) { g_rsx_query_nosync = on ? 0 : 1; }
#ifdef _WIN32   /* rsx_d3d12_engine.c */
extern "C" int g_eng_submit_every;
/* earlysubmit: RSX_SUBMIT_EVERY when set, else 256 records (the default). */
static void ab_earlysubmit(int on)
{
    static int n = -1;
    if (n < 0) { const char* e = getenv("RSX_SUBMIT_EVERY"); n = e && atoi(e) > 0 ? atoi(e) : 256; }
    g_eng_submit_every = on ? n : 0;
}
#elif defined(PS3RECOMP_VULKAN_ENGINE_SDL) || defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)   /* rsx_vulkan_engine.c: off by default there */
extern "C" int g_vk_submit_every;
static void ab_earlysubmit(int on)
{
    static int n = -1;
    if (n < 0) { const char* e = getenv("RSX_VK_SUBMIT_EVERY"); n = e && atoi(e) > 0 ? atoi(e) : 256; }
    g_vk_submit_every = on ? n : 0;
}
#endif
extern "C" int g_spurs_jc_par;
static void ab_jcpar(int on) { g_spurs_jc_par = on ? 4 : 0; }
#ifdef _WIN32   /* the D3D12 engine's buffer pool (rsx_d3d12_engine.c is Windows-only) */
extern "C" int g_eng_buf_pool;
static void ab_bufpool(int on) { g_eng_buf_pool = on; }
#endif
extern "C" int g_eng_tex_watch;
static void ab_texwatch(int on) { g_eng_tex_watch = on; }
extern "C" int g_dod3_spu_patch_hook;   /* src/patches/spu_hooks.c */
static void ab_patchhook(int on) { g_dod3_spu_patch_hook = on; }
extern "C" int g_dod3_msdsp_hook;       /* src/apu/msdsp_hooks.c: MultiStream DSP biquads */
static void ab_msdsp(int on) { g_dod3_msdsp_hook = on; }
extern "C" int g_dod3_lzf_memo;
static void ab_lzfmemo(int on) { g_dod3_lzf_memo = on; }
extern "C" int g_spu_regions;          /* spu_region.h: the SPU functions compiled whole (spu/<image>/spu_regions.c) */
static void ab_regions(int on) { g_spu_regions = on; }
extern "C" int g_eng_vc_watch;   /* rsx_draw_engine.c */
static void ab_vcwatch(int on) { g_eng_vc_watch = on; }
#ifdef _WIN32
extern "C" int g_rsx_snap_incr;   /* rsx_d3d12_engine.c: own-target snapshots by copy draws */
static void ab_snapincr(int on) { g_rsx_snap_incr = on; }
extern "C" int g_rsx_ms_twin;     /* rsx_d3d12_engine.c: MSAA twins read by snapshots, drawn by passes without depth */
static void ab_mstwin(int on) { g_rsx_ms_twin = on; }
#endif
#if defined(_WIN32) || defined(__APPLE__)
extern "C" int g_eng_aniso_on;    /* rsx_d3d12_engine.c, rsx_metal_backend.m: RSX_ANISO on game textures */
static void ab_aniso(int on) { g_eng_aniso_on = on; }
#endif
extern "C" uint32_t g_rsx_engine_hitches;   /* rsx_draw_engine.c: presents over 25 ms apart */
extern "C" int g_dod3_collision_native;     /* src/cpu/hot.cpp: the collision test native (1) or lifted (0) */
static void ab_collnative(int on) { g_dod3_collision_native = on; }
extern "C" int g_gcm_fifo_fast;             /* cellGcmSys.c */
static void ab_fifofast(int on) { g_gcm_fifo_fast = on; }
extern "C" int g_rsx_eng_slow;              /* rsx_draw_engine.c */
static void ab_engslow(int on) { g_rsx_eng_slow = on; }
extern "C" int g_ppu_pump_at_sleep;         /* ppu_loader.cpp */
static void ab_pumpsleep(int on) { g_ppu_pump_at_sleep = on; }
extern "C" int g_ppu_hle_index;             /* ppu_hle.cpp */
static void ab_hleindex(int on) { g_ppu_hle_index = on; }
extern "C" int g_rsx_bind_unread;           /* rsx_draw_engine.c */
static void ab_texreads(int on) { g_rsx_bind_unread = on ? 0 : 1; }
#ifdef _WIN32
static void ab_kickhr(int on) { g_dod3_kick_hr = on; }
#endif
#ifdef _WIN32
extern "C" int g_usleep_spin_below;         /* sys_timer.c */
static void ab_usleepspin(int on) { g_usleep_spin_below = on ? 500 : 1000; }
#endif
#ifdef DOD3_DECOMP   /* DOD3_DECOMP_DIR: native bodies for hooked lifted functions (src/cpu/decomp.h) */
void dod3_decomp_init();
void dod3_decomp_ab(int on);
static void ab_decomp(int on) { dod3_decomp_ab(on); }
#endif
extern "C" int g_gcm_fifo_packets;          /* cellGcmSys.c: GCM_FIFO_PACKETS */
static void ab_fifopackets(int on) { g_gcm_fifo_packets = on; }
#ifdef _WIN32
extern "C" int g_rsx_encode_thread;         /* rsx_d3d12_engine.c: RSX_ENCODE_THREAD */
static void ab_encthread(int on) { g_rsx_encode_thread = on; }
extern "C" int g_rsx_reshade_depth;         /* rsx_d3d12_engine.c: the depth target ReShade is given (RSX_RESHADE) */
static void ab_rsdepth(int on) { g_rsx_reshade_depth = on; }
/* The C runtime's fma()/fmaf() take the processor's FMA3 instruction when it
 * has one, else a software routine. In a build below x86-64-v3 every lifted
 * fmadd is such a call: off here is what a processor without FMA3 runs
 * (DOD3_CRT_FMA3=0 does the same from the start). */
static void ab_crtfma3(int on) { _set_FMA3_enable(on); }
#endif
extern "C" int g_rsx_query_async;            /* rsx_draw_engine.c: RSX_QUERY_ASYNC */
static void ab_queryasync(int on) { g_rsx_query_async = on; }
#ifdef __APPLE__
extern "C" int g_rsx_metal_state_filter;     /* rsx_metal_backend.m: RSX_METAL_STATE_FILTER */
static void ab_encfilter(int on) { g_rsx_metal_state_filter = on; }
extern "C" int g_rsx_vs_cb_trim;             /* rsx_draw_engine.c: RSX_VS_CB_TRIM (Metal and Vulkan stage the rows named) */
static void ab_vstrim(int on) { g_rsx_vs_cb_trim = on; }
#endif
static void ab_none(int) {}
static const struct {
    const char* name;
    void (*set)(int on);
} s_ab_switches[] = {
    { "stores", ab_stores },       { "icall", ab_icall },     { "labelwake", ab_labelwake },
    { "querysync", ab_querysync }, { "jcpar", ab_jcpar },
#ifdef _WIN32
    { "bufpool", ab_bufpool },
#endif
    { "kickbusy", ab_kickbusy },   { "rtidle", ab_rtidle },   { "msdsp", ab_msdsp },     { "texwatch", ab_texwatch },
    { "patchhook", ab_patchhook }, { "lzfmemo", ab_lzfmemo }, { "vcwatch", ab_vcwatch }, { "regions", ab_regions },
    { "collnative", ab_collnative }, { "fifofast", ab_fifofast }, { "engslow", ab_engslow },
    { "pumpsleep", ab_pumpsleep }, { "hleindex", ab_hleindex },
    { "fifopackets", ab_fifopackets },
    { "texreads", ab_texreads },
#ifdef _WIN32
    { "snapincr", ab_snapincr }, { "mstwin", ab_mstwin }, { "usleepspin", ab_usleepspin },
    { "kickhr", ab_kickhr },
    { "encthread", ab_encthread }, { "crtfma3", ab_crtfma3 }, { "rsdepth", ab_rsdepth },
#endif
#if defined(_WIN32) || defined(PS3RECOMP_VULKAN_ENGINE_SDL) || defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)
    { "earlysubmit", ab_earlysubmit },
#endif
#ifdef __linux__
    { "slack", ab_slack },
#endif
#if defined(__linux__) || defined(__APPLE__)
    { "lwmword", ab_lwmword },
#endif
#ifdef __APPLE__
    { "qos", ab_qos },             { "encfilter", ab_encfilter }, { "vstrim", ab_vstrim },
#endif
#if defined(_WIN32) || defined(__APPLE__)
    { "aniso", ab_aniso },
#endif
    { "queryasync", ab_queryasync },
#ifdef DOD3_DECOMP
    { "decomp", ab_decomp },
#endif
    { "none", ab_none },
};
#ifdef _WIN32
struct AbThread {
    HANDLE h = NULL;
    uint64_t last = 0;
    bool seen = false;
    double cyc[2] = { 0, 0 };
    double off = -1, sum_d = 0, sum_d2 = 0;   /* cycles a frame: the off window's, and on minus off over the pairs */
    int pairs = 0;
    std::string name;
};
static std::map<DWORD, AbThread> s_ab_threads;
static double s_ab_frames[2];
/* Charge each thread's cycles since the last call to `state`. */
static void ab_cpu_sample(int state, unsigned frames, bool count)
{
    /* The snapshot lists every thread in the system and takes tens of
     * milliseconds -- on the thread that walks the RSX FIFO, so each one is a
     * long frame. Take it on every 17th window (an odd number: off and on
     * windows in turn); in between, the handles. */
    static unsigned calls = 0;
    if (calls++ % 17 == 0) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            const DWORD pid = GetCurrentProcessId();
            THREADENTRY32 te;
            te.dwSize = sizeof te;
            for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
                if (te.th32OwnerProcessID != pid) continue;
                AbThread& t = s_ab_threads[te.th32ThreadID];
                if (!t.h) t.h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
            }
            CloseHandle(snap);
        }
    }
    for (auto& kv : s_ab_threads) {
        AbThread& t = kv.second;
        ULONG64 c = 0;
        if (!t.h || !QueryThreadCycleTime(t.h, &c)) continue;
        if (t.seen && count) {
            t.cyc[state] += (double)(c - t.last);
            const double a_frame = frames ? (double)(c - t.last) / frames : -1;
            if (state == 0) t.off = a_frame;
            else if (t.off >= 0 && a_frame >= 0) {
                const double d = a_frame - t.off;
                t.sum_d += d;
                t.sum_d2 += d * d;
                t.pairs++;
            }
        }
        t.last = c;
        t.seen = true;
        if (t.name.empty() || t.name.compare(0, 4, "tid ") == 0) {
            PWSTR w = NULL;
            t.name.clear();
            if (SUCCEEDED(GetThreadDescription(t.h, &w)) && w) {
                for (PWSTR q = w; *q; q++) t.name += (char)(*q < 128 ? *q : '?');
                LocalFree(w);
            }
            if (t.name.empty()) t.name = "tid " + std::to_string(kv.first);
        }
    }
    if (count) s_ab_frames[state] += frames;
}
static void ab_cpu_report(const char* name)
{
    static uint64_t tsc0 = 0;
    static LARGE_INTEGER q0, qf;
    if (!tsc0) {
        tsc0 = __rdtsc();
        QueryPerformanceCounter(&q0);
        QueryPerformanceFrequency(&qf);
        return;
    }
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    const double hz = (double)(__rdtsc() - tsc0) * (double)qf.QuadPart / (double)(q.QuadPart - q0.QuadPart);
    if (s_ab_frames[0] < 1 || s_ab_frames[1] < 1 || hz < 1e8) return;
    std::vector<const AbThread*> v;
    for (auto& kv : s_ab_threads) v.push_back(&kv.second);
    std::sort(v.begin(), v.end(),
              [](const AbThread* a, const AbThread* b) { return a->cyc[0] + a->cyc[1] > b->cyc[0] + b->cyc[1]; });
    std::string line;
    char buf[200];
    for (size_t i = 0; i < v.size() && i < 9; i++) {
        const AbThread& t = *v[i];
        const double n = t.pairs, mean = n ? t.sum_d / n : 0;
        const double var = n > 1 ? (t.sum_d2 - n * mean * mean) / (n - 1) : 0;
        snprintf(buf, sizeof buf, "%s%s %.3f / %.3f (%+.3f +/- %.3f)", i ? "; " : "", t.name.c_str(),
                 t.cyc[1] / hz * 1e3 / s_ab_frames[1], t.cyc[0] / hz * 1e3 / s_ab_frames[0], mean / hz * 1e3,
                 n > 1 ? sqrt(var > 0 ? var / n : 0) / hz * 1e3 : 0.0);
        line += buf;
    }
    fprintf(stderr, "[ab] %s: CPU ms per frame, on / off (the pairs' difference): %s\n", name, line.c_str());
}
/* DOD3_FRAME_CPU=<ms>: at every present, each thread's CPU time since the
 * present before; a frame longer than <ms> prints the threads that used the
 * most of it. "Who burned this 40 ms frame" -- or nobody, which is a wait.
 * Thread cycle counters, read on the thread that presents; the thread list
 * is refreshed every DOD3_FRAME_CPU_REFRESH presents (600; the snapshot is
 * slow). */
static void frame_cpu_tick(void)
{
    static long thr = -1;
    if (thr < 0) {
        const char* e = getenv("DOD3_FRAME_CPU");
        thr = e ? atol(e) : 0;
    }
    if (thr <= 0) return;
    static std::map<DWORD, AbThread> th;
    static uint64_t last_us = 0, tsc0 = 0;
    static LARGE_INTEGER q0, qf;
    static unsigned calls = 0;
    const uint64_t now = dod3_now_us();
    if (!tsc0) {
        tsc0 = __rdtsc();
        QueryPerformanceCounter(&q0);
        QueryPerformanceFrequency(&qf);
    }
    /* The snapshot is itself a 20-30 ms stall of this (the presenting)
     * thread, so it is rare, and the frame it lands in says so. */
    /* DOD3_FRAME_CPU_REFRESH=<n>: refresh every n presents (default 600);
     * a large n keeps the refresh's own stall out of a long run. */
    static unsigned every = 0;
    if (!every) {
        const char* e = getenv("DOD3_FRAME_CPU_REFRESH");
        every = e && atoi(e) > 0 ? (unsigned)atoi(e) : 600u;
    }
    const bool refreshed = (calls++ % every) == 0;
    if (refreshed) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            const DWORD pid = GetCurrentProcessId();
            THREADENTRY32 te;
            te.dwSize = sizeof te;
            for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
                if (te.th32OwnerProcessID != pid) continue;
                AbThread& t = th[te.th32ThreadID];
                if (!t.h) t.h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
            }
            CloseHandle(snap);
        }
    }
    const double frame_ms = last_us ? (double)(now - last_us) / 1000.0 : 0.0;
    const bool slow = last_us && frame_ms > (double)thr;
    std::vector<std::pair<double, std::string>> used;
    for (auto& kv : th) {
        AbThread& t = kv.second;
        ULONG64 c = 0;
        if (!t.h || !QueryThreadCycleTime(t.h, &c)) continue;
        const double d = t.seen ? (double)(c - t.last) : 0.0;
        t.last = c;
        t.seen = true;
        if (!slow || d <= 0) continue;
        if (t.name.empty() || t.name.compare(0, 4, "tid ") == 0) {
            PWSTR w = NULL;
            t.name.clear();
            if (SUCCEEDED(GetThreadDescription(t.h, &w)) && w) {
                for (PWSTR q = w; *q; q++) t.name += (char)(*q < 128 ? *q : '?');
                LocalFree(w);
            }
            if (t.name.empty()) t.name = "tid " + std::to_string(kv.first);
        }
        used.push_back({ d, t.name });
    }
    if (slow) {
        LARGE_INTEGER q;
        QueryPerformanceCounter(&q);
        const double hz = (double)(__rdtsc() - tsc0) * (double)qf.QuadPart / (double)(q.QuadPart - q0.QuadPart);
        std::sort(used.rbegin(), used.rend());
        std::string line;
        char buf[128];
        double total = 0;
        for (size_t i = 0; i < used.size(); i++) total += used[i].first;
        for (size_t i = 0; i < used.size() && i < 8; i++) {
            snprintf(buf, sizeof buf, "%s%s %.1f", i ? ", " : "", used[i].second.c_str(), used[i].first / hz * 1e3);
            line += buf;
        }
        fprintf(stderr, "[frame-cpu] frame %lu took %.1f ms%s; CPU ms: %s; all threads %.1f\n",
                (unsigned long)g_frames_presented, frame_ms, refreshed ? " (thread list refreshed in it)" : "",
                line.c_str(), total / hz * 1e3);
        if (!refreshed) win_prof_slow_frame_async(last_us, now, frame_ms);
    }
    last_us = now;
}
#else
static void ab_cpu_sample(int, unsigned, bool) {}
static void ab_cpu_report(const char*) {}
static void frame_cpu_tick(void) {}
#endif
static void ab_step(uint64_t now_us)
{
    static int which = -2, state = 0, pairs = 0;
    static uint64_t win_us = 4000000, from_us = 70000000, t0 = 0, start = 0;
    static unsigned f0 = 0;
    static double fps_prev = 0, sum_d = 0, sum_d2 = 0, sum_on = 0, sum_off = 0;
    static uint32_t h0 = 0, hit[2] = { 0, 0 }, frames_in[2] = { 0, 0 };
    if (which == -2) {
        which = -1;
        if (const char* e = getenv("DOD3_AB")) {
            for (size_t i = 0; i < sizeof s_ab_switches / sizeof s_ab_switches[0]; i++) {
                const size_t n = strlen(s_ab_switches[i].name);
                if (!strncmp(e, s_ab_switches[i].name, n) && (e[n] == 0 || e[n] == ',')) {
                    which = (int)i;
                    if (e[n] == ',' && atof(e + n + 1) > 0) win_us = (uint64_t)(atof(e + n + 1) * 1e6);
                }
            }
            if (which < 0) fprintf(stderr, "[ab] DOD3_AB=%s: no such switch\n", e);
        }
        if (const char* e = getenv("DOD3_AB_FROM")) from_us = (uint64_t)atoi(e) * 1000000ull;
        if (which >= 0) {
            s_ab_switches[which].set(state);
            start = t0 = now_us;
            f0 = cellGcm_flip_request_count();
            ab_cpu_report("");
        }
    }
    if (which < 0 || now_us - t0 < win_us) return;
    const unsigned f = cellGcm_flip_request_count();
    const double fps = (double)(f - f0) * 1e6 / (double)(now_us - t0);
    ab_cpu_sample(state, f - f0, t0 - start >= from_us);
    {
        const uint32_t h = g_rsx_engine_hitches;
        if (t0 - start >= from_us) {
            hit[state] += h - h0;
            frames_in[state] += f - f0;
        }
        h0 = h;
    }
    /* A pair is an off window and the on window after it. */
    if (state == 1 && fps_prev > 0 && t0 - start >= from_us + win_us) {
        const double d = fps - fps_prev;
        pairs++;
        sum_d += d;
        sum_d2 += d * d;
        sum_on += fps;
        sum_off += fps_prev;
        const double mean = sum_d / pairs;
        const double var = pairs > 1 ? (sum_d2 - pairs * mean * mean) / (pairs - 1) : 0;
        fprintf(stderr, "[ab] %s: on %.1f fps, off %.1f fps, on-off %+.2f +/- %.2f over %d pairs\n",
                s_ab_switches[which].name, sum_on / pairs, sum_off / pairs, mean, pairs > 1 ? sqrt(var / pairs) : 0.0,
                pairs);
        fprintf(stderr, "[ab] %s: frames over 25 ms per 1000, on %.1f / off %.1f\n", s_ab_switches[which].name,
                frames_in[1] ? 1000.0 * hit[1] / frames_in[1] : 0.0,
                frames_in[0] ? 1000.0 * hit[0] / frames_in[0] : 0.0);
        if (pairs % 4 == 0) ab_cpu_report(s_ab_switches[which].name);
    }
    fps_prev = fps;
    state = !state;
    s_ab_switches[which].set(state);
    t0 = now_us;
    f0 = f;
}

static DWORD WINAPI frame_clock(LPVOID)
{
#ifdef __ANDROID__
    dod3_adpf_register_thread((int32_t)syscall(SYS_gettid));
#endif
#if defined(__APPLE__)
    dod3_name_thread("rsx walker");
    /* Linux: not renamed. The frame clock runs on the main thread there, and
     * the main thread's name is the process's (ps, top, Steam's list): it
     * stays "dod3". */
#elif defined(_WIN32) || defined(PS3RECOMP_HOST_CONSOLE)
    /* names it for the profilers, and on a console for its thread report */
    SetThreadDescription(GetCurrentThread(), L"rsx walker");
#endif
    const char* title = getenv("PS3_TITLE");
    if (!title || !*title) title = "ps3recomp";

    dod3_boot_mark("the renderer's start");
    rsx_warmup_set_blocking(shader_wait_on() ? 1 : 0);   /* the backend's warm-up: on more threads, then saved */
    int rsx_ok = (rsx_backend_init(WINDOW_WIDTH, WINDOW_HEIGHT, title) == 0);
    dod3_boot_mark("the renderer up");
    s_window_up = rsx_ok != 0;
    s_rsx_started.store(rsx_ok ? 1 : -1, std::memory_order_release);
    const char* backend_name = RSX_BACKEND_NAME;
#ifdef _WIN32
    if (const char* b = getenv("RSX_BACKEND"))
        if (!_strnicmp(b, "vulkan", 6)) backend_name = "Vulkan";
#endif
    fprintf(stderr, "[rsx] %s renderer %s\n", backend_name, rsx_ok ? "up -- window open" : "FAILED to start");
#if !defined(__ANDROID__) && !defined(PS3RECOMP_HOST_CONSOLE)
    if (!rsx_ok) {
        const char* message = "Graphics initialization failed. See dod3.log for the renderer error.";
        fflush(stderr);
#ifdef _WIN32
        MessageBoxA(NULL, message, "Drakengard 3 Recompiled", MB_OK | MB_ICONERROR);
#elif defined(DOD3_LINUX_DESKTOP)
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Drakengard 3 Recompiled", message, NULL);
#elif defined(__APPLE__)
        dod3_mac_graphics_error(message);
#endif
        window_closed_exit();
    }
#endif
#ifdef __ANDROID__
    /* A device whose Vulkan the engine cannot use: the game would go on with
     * no window, a black screen that says nothing. */
    if (!rsx_ok) {
        fflush(stderr);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Drakengard 3 Recompiled",
                                 "The game could not start its graphics on this device (it needs Vulkan 1.3). "
                                 "dod3.log, in Android/data/io.github.soyjxck.dod3recomp/files, says why.",
                                 NULL);
        _exit(1);
    }
    /* DOD3_ADRENO_TURBO=1: hold the GPU at its highest clocks once VkDevice
     * and the swapchain exist (src/os/android/gpu_drivers.cpp). */
    dod3drivers::apply_adreno_turbo();
#endif

    unsigned last_flip = 0;
    /* The vblank period: 16 ms (62.5 Hz) by default, 1/(DOD3_VBLANK_MULT * n)
     * s for DOD3_FPS=n, or DOD3_VBLANK_HZ=<hz> outright. The title flips on every
     * second vblank. DOD3_FIFO_SLEEP_MS=<n>: the walker's sleep between drains. */
    auto vblank_period = []() -> uint64_t {
        uint64_t us = 16000;
        if (s_fps_target) us = 1000000ull / ((uint64_t)s_vblank_mult * s_fps_target);
        if (const char* e = getenv("DOD3_VBLANK_HZ"))
            if (atoi(e) > 0) us = 1000000ull / (uint64_t)atoi(e);
        return us;
    };
    uint64_t vblank_us = vblank_period();
    unsigned vblank_gen = s_fps_gen.load();
    DWORD fifo_sleep_ms = 4;
    if (const char* e = getenv("DOD3_FIFO_SLEEP_MS")) fifo_sleep_ms = (DWORD)atoi(e);
    if (const char* e = getenv("DOD3_FAST_POLL_LR")) s_fast_poll_lr = (uint32_t)strtoul(e, 0, 16);
    if (const char* e = getenv("DOD3_RT_IDLE_US")) s_rt_idle_cfg = (uint32_t)strtoul(e, 0, 10);
    s_rt_idle_us = s_rt_idle_cfg;
    g_lv2_usleep_hook = guest_usleep_hook;
    g_gcm_label_write_hook = label_written;
    g_gcm_fifo_kick_hook = fifo_kick;
#ifdef _WIN32
    s_kick_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    s_kick_timer = CreateWaitableTimerExW(NULL, NULL, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */,
                                          TIMER_ALL_ACCESS);
#endif
    /* RSX_HITCH_LOG with DOD3_PROF: each logged hitch also prints the
     * profiler's samples of the frame it ends ([slow-frame]). */
    if (getenv("DOD3_TRACE_HITCH")) {
        s_trace = (TraceEv*)calloc(TRACE_N, sizeof(TraceEv));
        g_gcm_trace_hook = trace;
    }
    if (getenv("DOD3_PROF") || s_trace) g_rsx_hitch_hook = hitch_to_profiler;
    uint64_t next_tick = dod3_now_us();
    uint64_t last_pump = 0, last_boot_present = 0;

    for (;;) {
        /* DOD3_UNFOCUSED=pause, out of focus (or Android touch menu open): only the window is served. */
        if (unfocused_hold(dod3_now_us()) == 2) {
#ifdef __ANDROID__
            adpf_reset_baseline();
#endif
            if (rsx_ok && rsx_backend_pump() != 0) window_closed_exit();
#ifdef __ANDROID__
            if (rsx_ok && tp_is_paused()) {
                rsx_draw_engine_present_last();
                Sleep(16);
                next_tick = dod3_now_us();   /* no burst of vblanks on the way back */
                continue;
            }
#endif
            Sleep(10);
            next_tick = dod3_now_us();   /* no burst of vblanks on the way back */
            continue;
        }
        {
            /* Until a guest poll kicks it, the next vblank, or the usual sleep
             * -- whichever comes first. */
            const uint64_t t = dod3_now_us();
            uint64_t wait_us = (uint64_t)fifo_sleep_ms * 1000ull;
            if ((long long)(next_tick - t) < (long long)wait_us)
                wait_us = (long long)(next_tick - t) > 0 ? next_tick - t : 0;
#ifdef _WIN32
            if (g_dod3_kick_hr && s_kick_event && s_kick_timer) {
                if (!s_kicked.load(std::memory_order_acquire) && wait_us) {
                    LARGE_INTEGER due;
                    due.QuadPart = -(LONGLONG)(wait_us * 10u);
                    SetWaitableTimer(s_kick_timer, &due, 0, NULL, NULL, FALSE);
                    const HANDLE hs[2] = { s_kick_event, s_kick_timer };
                    WaitForMultipleObjects(2, hs, FALSE, INFINITE);
                }
                ResetEvent(s_kick_event);
                s_kicked.store(false, std::memory_order_release);
            } else
#endif
            {
            std::unique_lock<std::mutex> lk(s_kick_mu);
            s_kick_cv.wait_for(lk, std::chrono::microseconds(wait_us),
                               [] { return s_kicked.load(std::memory_order_acquire); });
            s_kicked.store(false, std::memory_order_release);
            }
        }
        uint64_t now = dod3_now_us();
#ifdef __ANDROID__
        dod3drivers::tick_adreno_turbo(now);
#endif
        slack_apply();
        fps_install_override();
        dod3_sysset_poll();
        dod3_prompts_poll();
        render_tick_poll(now);
        if (s_fps_gen.load() != vblank_gen) {
            vblank_gen = s_fps_gen.load();
            vblank_us = vblank_period();
        }
        /* PPU_WAITPROF=1: where the guest threads waited, every 5 s. */
        {
            static uint64_t wp_last = 0;
            if (!wp_last) wp_last = now;
            if (now - wp_last >= 5000000ull && ppu_waitprof_on()) {
                ppu_waitprof_report((double)(now - wp_last) / 1e6);
                if (s_usleep_sites > 0) usleep_site_report((double)(now - wp_last) / 1e6);
                const uint64_t c = s_fp_calls.exchange(0), e = s_fp_early.exchange(0), u = s_fp_us.exchange(0);
                fprintf(stderr, "[fast-poll] %llu fence polls, %llu woken by a drain, %.1f us avg; drains %llu\n",
                        (unsigned long long)c, (unsigned long long)e, c ? (double)u / (double)c : 0.0,
                        (unsigned long long)s_drain_gen.load());
                wp_last = now;
            }
        }

        ab_step(now);
#ifdef PS3RECOMP_HOST_CONSOLE
        /* A console: what the guest's memory costs it, twice a minute (memory
         * that is committed there is real memory, not address space). */
        {
            static uint64_t mem_last = 0;
            if (now - mem_last >= 30000000ull) {
                mem_last = now;
                size_t heap_left = 0, heap = 0;
                ps3_console_heap_budget(&heap_left, &heap);
                fprintf(stderr, "[console] guest memory committed: %zu MiB; heap: %zu of %zu MiB left\n",
                        ps3_console_vm_committed() >> 20, heap_left >> 20, heap >> 20);
            }
        }
#endif

        int fired = 0;
        while ((long long)(now - next_tick) >= 0 && fired < 240) {
            cellGcmTickVBlank();
            cellGcmTickFlip();
            /* Present a pending flip BEFORE draining any further. The flip
             * fires at a get==put frame boundary on the guest thread, so the
             * batch held right now is exactly the completed frame; presenting
             * after the drain races the guest's next-frame writes and shows a
             * mixed one. */
            if (rsx_ok && cellGcm_take_flip_pending()) {
                present_guest_frame();
                last_flip = cellGcm_flip_request_count();
            }
            /* Drain the FIFO every tick. This is what writes the RSX sync-fence
             * labels the game's per-frame logic blocks on, so it has to keep
             * advancing at 60 Hz even while present() throttles. */
            if (rsx_ok) {
                cellGcm_rsx_process_fifo();
                drain_done();
            }
            next_tick += vblank_us;
            fired++;
        }
        if (fired >= 240) next_tick = now;   /* fell too far behind -- resync */

        /* Drain at the outer cadence too, not only on the 16 ms tick: titles
         * fence every render pass on a label the drain writes, and one wave of
         * those at 16 ms apiece paces the guest into single-figure frame rates.
         * The real RSX writes them in microseconds. */
        if (rsx_ok) {
            if (cellGcm_take_flip_pending()) {
                present_guest_frame();
                last_flip = cellGcm_flip_request_count();
            }
            cellGcm_rsx_process_fifo();
            drain_done();

            /* Window events need no more than a few hundred polls a second,
             * however often a kick wakes this loop. */
            const uint64_t pump_now = dod3_now_us();
            if (pump_now - last_pump >= 2000) {
                last_pump = pump_now;
                if (rsx_backend_pump() != 0) window_closed_exit();
                if ((s_quit_asked.load(std::memory_order_relaxed) ||
                     s_quit_to_menu.load(std::memory_order_relaxed)) &&
                    !ps3_savedata_busy()) {
                    bool should_exit = s_quit_asked.load(std::memory_order_relaxed);
#ifdef __ANDROID__
                    if (s_quit_to_menu.load(std::memory_order_relaxed)) {
                        if (dod3_android_restart_to_launcher() == 0)
                            should_exit = true;
                        else
                            s_quit_to_menu = false;
                    }
#else
                    should_exit = true;
#endif
                    if (should_exit) window_closed_exit();
                }
            }
            /* Present on a guest flip. A present on a fixed clock can catch the
             * drain mid-frame and flash a partial one. Before the first flip
             * present freely, so the window is not blank during boot. */
            unsigned fc = cellGcm_flip_request_count();
            if (fc != last_flip) {
                present_guest_frame();
                last_flip = fc;
            } else if (fc == 0 && pump_now - last_boot_present >= 16000) {
                last_boot_present = pump_now;
                /* the title held for its shaders has made no display buffer
                 * yet: a black frame, for the bar drawn over it */
                if (s_guest_held.load(std::memory_order_acquire)) rsx_draw_engine_present_blank();
                else rsx_backend_present();
            }
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * VFS root
 * -----------------------------------------------------------------------*/
/* Derive the directory holding PS3_GAME from the EBOOT path
 * <root>/PS3_GAME/USRDIR/EBOOT.elf -> <root>. $PS3_VFS_ROOT overrides. */
static char s_vfs_root[1024];

static void derive_vfs_root(const char* eboot)
{
    const char* env = getenv("PS3_VFS_ROOT");
    if (env && *env) {
        ppu_vfs_root = env;
        return;
    }

    strncpy(s_vfs_root, eboot, sizeof s_vfs_root - 1);
    for (char* p = s_vfs_root; *p; p++)
        if (*p == '\\') *p = '/';
    /* strip EBOOT.elf, USRDIR and PS3_GAME */
    for (int i = 0; i < 3; i++) {
        char* s = strrchr(s_vfs_root, '/');
        if (s) *s = 0;
    }
    if (!s_vfs_root[0]) strcpy(s_vfs_root, ".");
    ppu_vfs_root = s_vfs_root;
}

/* ---------------------------------------------------------------------------
 * Guest VM
 * -----------------------------------------------------------------------*/
/* Windows, and a games console: a console's memory is not backed as it is
 * touched either, and the runtime's shim makes VirtualAlloc and VirtualQuery
 * the real reserve and commit there (ps3recomp's runtime/platform/
 * console_vm.c), so the guest's memory is the same arena, committed on first
 * touch by the same handler. A fault arrives there as a signal, on the
 * thread that faulted, through the shim's vectored handlers. */
#if defined(_WIN32) || defined(PS3RECOMP_HOST_CONSOLE)
#define DOD3_VM_COMMIT_ON_FAULT 1
#endif

#ifdef DOD3_VM_COMMIT_ON_FAULT
/* What the arena is committed in, and a page of it. A console's are its own
 * (64 KiB and 16 KiB on the PlayStation 5). */
#ifdef _WIN32
static inline uintptr_t vm_commit_block(void) { return 0x10000; }
static inline uintptr_t vm_host_page(void) { return 0x1000; }
#else
static inline uintptr_t vm_commit_block(void) { return (uintptr_t)ps3_console_commit_unit(); }
static inline uintptr_t vm_host_page(void) { return (uintptr_t)ps3_console_page_size(); }
#endif

/* Demand-paging for the flat VM: reserve the whole 4 GB guest space, which
 * costs no commit, and commit each 64 KB page on first access. Every 32-bit
 * guest offset is then valid, so a garbage guest pointer reads zero instead of
 * killing the process. Faults outside the arena fall through untouched. */
static LONG WINAPI vm_commit_veh(EXCEPTION_POINTERS* ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        ULONG_PTR fault = ep->ExceptionRecord->ExceptionInformation[1];
        uintptr_t base = (uintptr_t)vm_base;
        /* A write to a page the texture write-watch protected: it is noted
         * and the page opened (ps3emu/vm_watch.h). */
        if (vm_watch_fault(fault, ep->ExceptionRecord->ExceptionInformation[0] == 1))
            return EXCEPTION_CONTINUE_EXECUTION;
        if (vm_base && fault >= base && fault < base + VM_SIZE) {
            /* Only the reserved part of the 64 KB block: re-committing a
             * page the texture write-watch protected would re-open it. */
            const uintptr_t block = vm_commit_block(), host_page = vm_host_page();
            void* page = (void*)(fault & ~(block - 1));
            MEMORY_BASIC_INFORMATION mi;
            if (!VirtualQuery((void*)fault, &mi, sizeof mi)) return EXCEPTION_CONTINUE_SEARCH;
            if (mi.State == MEM_RESERVE)
                return vm_commit_reserved(page, block) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
            /* Committed already: another thread got here first (retry), or
             * a read-only page the watch does not track, opened as before. */
            if (mi.State == MEM_COMMIT) {
                if (mi.Protect & PAGE_READWRITE) return EXCEPTION_CONTINUE_EXECUTION;
                DWORD old;
                if (VirtualProtect((void*)(fault & ~(host_page - 1)), host_page, PAGE_READWRITE, &old))
                    return EXCEPTION_CONTINUE_EXECUTION;
            }
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

#ifndef DOD3_VM_COMMIT_ON_FAULT
/* The texture write-watch's faults (ps3emu/vm_watch.h): a store to a page it
 * protected is noted, the page opened, and the store re-runs. */
static LONG WINAPI vm_watch_veh(EXCEPTION_POINTERS* ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
        vm_watch_fault((uintptr_t)ep->ExceptionRecord->ExceptionInformation[1],
                       ep->ExceptionRecord->ExceptionInformation[0] == 1))
        return EXCEPTION_CONTINUE_EXECUTION;
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

static bool alloc_guest_vm(void)
{
#ifdef DOD3_VM_COMMIT_ON_FAULT
    AddVectoredExceptionHandler(1, vm_commit_veh);
    vm_base = (uint8_t*)VirtualAlloc(NULL, VM_SIZE, MEM_RESERVE, PAGE_READWRITE);
    ppu_vm_size = 0;              /* the whole space is backed; no OOB guard needed */
    if (vm_base) vm_watch_init(vm_base, VM_SIZE);
#else
    /* The arena is mapped up front and lazily backed by the OS: only pages the
     * title touches cost anything. It stops below the 0xE0000000 mark, so
     * ppu_vm_size arms the loader's bounds check for what is left. An mmap
     * rather than the calloc it was: the texture write-watch mprotects pages
     * of it, which wants a page-aligned mapping of its own. */
#ifdef MAP_NORESERVE
    /* Linux: not counted against memory up front (the overcommit heuristic
     * could refuse 3.5 GB at once); only the pages touched are ever backed. */
    void* m = mmap(nullptr, 0xE0000000u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
#else
    void* m = mmap(nullptr, 0xE0000000u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
#endif
    vm_base = (m == MAP_FAILED) ? nullptr : (uint8_t*)m;
    ppu_vm_size = 0xE0000000u;
    if (vm_base) {
        /* A write to a page the watch protected arrives as SIGBUS/SIGSEGV
         * through win32_compat's vectored-handler shim, as on Windows. */
        AddVectoredExceptionHandler(1, vm_watch_veh);
        vm_watch_init(vm_base, 0xE0000000u);
    }
#endif
    return vm_base != nullptr;
}

/* ---------------------------------------------------------------------------
 * Main
 * -----------------------------------------------------------------------*/
static void harness_guest_caller(uint32_t opd, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                                 uint64_t a5, uint64_t a6, uint64_t a7)
{
    ppu_guest_call(opd, a0, a1, a2, a3, a4, a5, a6, a7);
}

/* The title's start held until the renderer's warm-up is over -- the shipped
 * pipelines built and saved (shader_wait_on) -- while the frame clock keeps
 * the window served and shows the bar over a black frame. Nothing to wait
 * for: no renderer, a backend without a list, or a warm-up already over (a
 * warm driver cache takes about half a second). From the guest's main
 * thread, before the entry function. */
static void wait_for_shaders(void)
{
    if (!shader_wait_on()) return;
    while (s_rsx_started.load(std::memory_order_acquire) == 0) Sleep(5);
    if (s_rsx_started.load(std::memory_order_acquire) < 0) return;
    rsx_warmup_state st;
    if (!rsx_warmup_progress(&st) || !st.running) return;
    const uint64_t t0 = dod3_now_us();
    s_guest_held.store(true, std::memory_order_release);
    /* (Metal registers its warm-up before it has read the list: its count
     * comes a moment later) */
    while (rsx_warmup_progress(&st) && st.running && !st.total && dod3_now_us() - t0 < 2000000) Sleep(5);
    fprintf(stderr, "[shaders] the game waits for its shaders: %u listed, %u ready (DOD3_SHADER_WAIT)\n", st.total,
            st.built + st.failed);
    while (rsx_warmup_progress(&st) && st.running) Sleep(10);
    s_guest_held.store(false, std::memory_order_release);
    fprintf(stderr, "[shaders] ready after %.1f s: %u of %u built (%u not); the game starts\n",
            (double)(dod3_now_us() - t0) / 1e6, st.built, st.total, st.failed);
    dod3_boot_mark("the shaders ready");
}

#if defined(__APPLE__) || defined(__linux__) || defined(PS3RECOMP_HOST_CONSOLE)
static uint32_t s_boot_entry;

/* The guest's half of the Apple split in main(): run the entry OPD, then end
 * the process the way the non-Apple path's return from main() would. Linux
 * splits the same way: the guest's main thread wants the 256 MB stack the
 * other guest threads get, where the process's own has the 8 MB of
 * `ulimit -s` (Windows links dod3.exe with a large one). A console too: its
 * first thread's stack is small (2 MiB on the PlayStation 5). */
static void* guest_main(void*)
{
    dod3_name_thread("main");
#ifdef __ANDROID__
    dod3_adpf_register_thread((int32_t)syscall(SYS_gettid));
#endif
    wait_for_shaders();
    int rc = ppu_run(s_boot_entry, STACK_TOP);
    printf("\n[boot] ppu_run returned %d (entry function unwound)\n", rc);
    fflush(stdout);
#ifdef PS3RECOMP_HOST_CONSOLE
    ps3_console_exit(g_sys_process_exit_called ? (int)g_sys_process_exit_code : 0);
#else
    exit(g_sys_process_exit_called ? (int)g_sys_process_exit_code : 0);
#endif
}
#endif
#ifdef PS3RECOMP_HOST_CONSOLE
/* A console: the frame clock on a thread of its own as well, with a stack
 * that is asked for (16 MB: twice what the Linux build's has on its process's
 * first thread), where the console's first thread has too little for the
 * renderer and the shader translator. */
static void* frame_clock_thread(void*)
{
    dod3_name_thread("rsx walker");
    frame_clock(NULL);
    return NULL;
}
#endif

/* The processor check. The lifted code is built for one x86 level (CMake
 * DOD3_X86_LEVEL): x86-64-v3 for the normal download, x86-64-v2 for the
 * NoAVX2 one. On a processor without that level the program would die of an
 * illegal instruction somewhere in the title's start-up; instead it says
 * which download this PC needs and stops.
 *
 * The check runs before any of the program's own initialisers (Windows: a C
 * initialiser in .CRT$XIB, ahead of every C++ one; Linux: a constructor of
 * priority 101, ahead of every default one), in this file, which is built
 * for the baseline. Only the C runtime's start-up runs before it, and that
 * asks the processor itself before it uses anything newer. */
#if (defined(DOD3_X86_V3) || defined(DOD3_X86_V2)) && (defined(_WIN32) || defined(__linux__))
#ifdef __linux__
#include <cpuid.h>
#include <unistd.h>
#endif
static void x86_cpuid(unsigned leaf, unsigned r[4])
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
#if defined(DOD3_X86_V3)
/* AVX2, FMA, BMI1/2 and MOVBE, and the system saving the AVX registers
 * (XGETBV). */
__attribute__((target("xsave"))) static bool x86_level_ok(void)
{
    unsigned r1[4], r7[4];
    x86_cpuid(0, r1);
    if (r1[0] < 7) return false;
    x86_cpuid(1, r1);
    x86_cpuid(7, r7);
    const bool os_avx = (r1[2] & (1u << 27)) && ((__builtin_ia32_xgetbv(0) & 6) == 6);
    return os_avx && (r1[2] & (1u << 12)) /* FMA */ && (r1[2] & (1u << 22)) /* MOVBE */ &&
           (r7[1] & (1u << 5)) /* AVX2 */ && (r7[1] & (1u << 3)) && (r7[1] & (1u << 8)) /* BMI1, BMI2 */;
}
#ifdef _WIN32
static const char kCpuMsg[] =
    "This PC's processor (CPU) cannot run this version of Drakengard 3 Recompiled: it needs AVX2, FMA and "
    "BMI2 (Intel Haswell, AMD Excavator or Zen, or newer).\n\n"
    "Download the NoAVX2 version instead. On the releases page it is the file whose name ends in "
    "-win64-NoAVX2.zip; it runs on older processors.\n\n"
    "Open the releases page now?";
#else
static const char kCpuMsg[] =
    "This PC's processor (CPU) cannot run this version of Drakengard 3 Recompiled: it needs AVX2, FMA and "
    "BMI2 (Intel Haswell, AMD Excavator or Zen, or newer).\n\n"
    "Download the NoAVX2 version instead. On the releases page it is the file whose name ends in "
    "-linux-x86_64-NoAVX2.tar.gz; it runs on older processors:\n"
    "https://github.com/soyjxck/dod3-recomp/releases";
#endif
#else
/* SSSE3, SSE4.1, SSE4.2, POPCNT and CMPXCHG16B. */
static bool x86_level_ok(void)
{
    unsigned r1[4];
    x86_cpuid(1, r1);
    const unsigned c1 = r1[2];
    return (c1 & (1u << 9)) /* SSSE3 */ && (c1 & (1u << 19)) /* SSE4.1 */ && (c1 & (1u << 20)) /* SSE4.2 */ &&
           (c1 & (1u << 23)) /* POPCNT */ && (c1 & (1u << 13)) /* CMPXCHG16B */;
}
static const char kCpuMsg[] =
    "This PC's processor (CPU) is too old for Drakengard 3 Recompiled: even the NoAVX2 version needs SSE4.2 "
    "and POPCNT (Intel Core i3/i5/i7 from 2008 on, AMD FX/Bulldozer or newer).";
#endif
/* The message, into dod3.log beside the executable as well, for a bug report. */
static void x86_level_log(void)
{
#ifdef _WIN32
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (n >= MAX_PATH) return;
    while (n > 0 && path[n - 1] != L'\\' && path[n - 1] != L'/') n--;
    if (n == 0 || n + 9 > MAX_PATH) return;
    memcpy(path + n, L"dod3.log", 9 * sizeof(wchar_t));
    HANDLE h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD w;
    WriteFile(h, kCpuMsg, (DWORD)strlen(kCpuMsg), &w, NULL);
    WriteFile(h, "\r\n", 2, &w, NULL);
    CloseHandle(h);
#else
    char path[4096];
    ssize_t n = readlink("/proc/self/exe", path, sizeof path - 16);
    if (n <= 0) return;
    while (n > 0 && path[n - 1] != '/') n--;
    memcpy(path + n, "dod3.log", 9);
    if (FILE* f = fopen(path, "a")) {
        fprintf(f, "%s\n", kCpuMsg);
        fclose(f);
    }
#endif
}
static void x86_level_gate(void)
{
    if (x86_level_ok()) return;
    x86_level_log();
#ifdef _WIN32
#if defined(DOD3_X86_V3)
    if (MessageBoxA(NULL, kCpuMsg, "Drakengard 3 Recompiled", MB_YESNO | MB_ICONERROR) == IDYES)
        ShellExecuteA(NULL, "open", "https://github.com/soyjxck/dod3-recomp/releases", NULL, NULL, SW_SHOWNORMAL);
#else
    MessageBoxA(NULL, kCpuMsg, "Drakengard 3 Recompiled", MB_OK | MB_ICONERROR);
#endif
    ExitProcess(1);
#else
    fprintf(stderr, "%s\n", kCpuMsg);
#if defined(DOD3_LINUX_DESKTOP)
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Drakengard 3 Recompiled", kCpuMsg, NULL);
#endif
    _exit(1);
#endif
}
#ifdef _WIN32
static int __cdecl x86_level_gate_xi(void)
{
    x86_level_gate();
    return 0;
}
#pragma section(".CRT$XIB", long, read)
extern "C" __declspec(allocate(".CRT$XIB")) int(__cdecl* const dod3_x86_level_gate)(void) = x86_level_gate_xi;
#pragma comment(linker, "/include:dod3_x86_level_gate")
#else
__attribute__((constructor(101))) static void x86_level_gate_ctor(void) { x86_level_gate(); }
#endif
#endif

/* dod3.ini: the player's settings, as KEY = VALUE lines (# and ; start a
 * comment). Every key is one of the environment switches the runtime already
 * reads -- RSX_SCALE, RSX_WINDOW, RSX_FULLSCREEN, RSX_VSYNC, DOD3_FPS, ... --
 * so the file is the friendly spelling of the same thing, and a variable set
 * in the environment wins over the file (the benchmark and test scripts set
 * theirs that way). Looked for beside the executable, then in the current
 * directory. Both paths are UTF-8, on Windows too (std::filesystem::u8path
 * reads them). */
static std::string s_settings_path = "dod3.ini";
/* The file read at boot, else the one beside the executable: where the
 * Graphics Settings page (src/ui/settings_menu.cpp) saves. */
const char* dod3_settings_path() { return s_settings_path.c_str(); }
static std::string s_exe_path;   /* the executable (Windows: its own path; else argv[0]), set in main */

/* A file the release brings, only read (the photo mode's placeholder logo,
 * src/photomode/photomode.cpp): in the app's Resources on a Mac, the release's
 * folder on Linux (which is not the data folder when that is ~/.local/share),
 * a console's content folder, else beside the executable. An Android app's
 * are assets, copied beside dod3.ini instead (src/os/linux/setup_linux.cpp). */
std::string dod3_release_file(const char* rel)
{
#if defined(__APPLE__)
    if (const char* res = dod3_mac_resources_dir()) return std::string(res) + "/" + rel;
#elif defined(DOD3_LINUX_DESKTOP) && !defined(__ANDROID__)
    if (const char* exe = dod3_linux_exe_dir(); exe && *exe) return std::string(exe) + "/" + rel;
#endif
#ifdef PS3RECOMP_HOST_CONSOLE
    return content_path(rel);
#else
    const size_t slash = s_exe_path.find_last_of("/\\");
    return slash == std::string::npos ? std::string(rel) : s_exe_path.substr(0, slash + 1) + rel;
#endif
}

/* Which file that is, found now: beside the executable, else in the current
 * directory; with neither, the one beside the executable. */
static void find_settings_file()
{
    const size_t slash = s_exe_path.find_last_of("/\\");
    const std::string beside = slash == std::string::npos ? "" : s_exe_path.substr(0, slash + 1) + "dod3.ini";
#ifdef PS3RECOMP_HOST_CONSOLE
    const std::string elsewhere;   /* no current folder to look in */
#else
    const std::string elsewhere = "dod3.ini";
#endif
    for (const std::string& p : { beside, elsewhere })
        if (!p.empty())
            if (FILE* f = dod3::open_file(std::filesystem::u8path(p), "r")) {
                fclose(f);
                s_settings_path = p;
                return;
            }
    s_settings_path = beside.empty() ? "dod3.ini" : beside;
}

/* A release ships its default settings as dod3.default.ini, not dod3.ini: an
 * update unpacked over the folder (a launcher's, or the player's) then never
 * replaces the player's settings. With no dod3.ini beside the executable,
 * the defaults are copied to it. True when it was made now. */
static bool settings_from_defaults()
{
    namespace fs = std::filesystem;
#ifdef _WIN32
    wchar_t exe[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    const fs::path dir = fs::path(exe).parent_path();
#else
    const size_t slash = s_exe_path.find_last_of("/\\");
    if (slash == std::string::npos) return false;
    const fs::path dir = fs::u8path(s_exe_path.substr(0, slash + 1));
#endif
    std::error_code ec;
    if (fs::exists(dir / "dod3.ini", ec) || !fs::exists(dir / "dod3.default.ini", ec)) return false;
    fs::copy_file(dir / "dod3.default.ini", dir / "dod3.ini", ec);
    if (ec) fprintf(stderr, "[settings] could not make dod3.ini from dod3.default.ini: %s\n", ec.message().c_str());
    return !ec;
}

/* The launcher's (src/ui/launcher.cpp), before the game has read the file:
 * the one the game will read. */
const char* dod3_settings_path_now()
{
    find_settings_file();
    return s_settings_path.c_str();
}

static void load_settings_file()
{
    find_settings_file();
    int applied = 0;
    std::string listed;
    for (const auto& [key, value] : dod3::ini_read(std::filesystem::u8path(s_settings_path))) {
        if (const char* env = getenv(key.c_str())) {   /* the environment wins */
            listed += "[settings]   " + key + " = " + env + " (from the environment; the file says " + value + ")\n";
            continue;
        }
        dod3_setenv(key.c_str(), value.c_str(), 1);
        listed += "[settings]   " + key + " = " + value + "\n";
        applied++;
    }
    if (applied) fprintf(stderr, "[settings] %d from %s\n", applied, s_settings_path.c_str());
    /* each of them: a player's log then says what a report's settings are */
    fputs(listed.c_str(), stderr);
}

#ifdef _WIN32
/* Map Windows' dxgi.dll before anything else loads one, when this run is
 * Vulkan. The environment's RSX_BACKEND wins. When it is unset, dod3.ini's
 * does: the launcher writes the choice there and does not put it in the
 * environment, then run_launcher's ui_init calls D3D12CreateDevice before
 * load_settings_file copies the file into the environment. That load maps
 * a dxgi.dll from beside the game, which is the module the AMD driver then
 * calls (issue #44). A proxy already mapped keeps this run on Direct3D 12.
 * Once per process, and only once Vulkan was asked for. A later call still
 * runs when the first one saw Direct3D 12 and the launcher then switched. */
static void pin_vulkan_dxgi(void)
{
    static int done = 0;
    const char* env = getenv("RSX_BACKEND");
    char from_ini[64];
    const char* ini = NULL;
    int dxgi;
    if (done) return;
    if (!env) {
        find_settings_file();
        if (FILE* f = dod3::open_file(std::filesystem::u8path(s_settings_path), "rb")) {
            if (dod3_ini_read_rsx_backend(f, from_ini, sizeof from_ini)) ini = from_ini;
            fclose(f);
        }
    }
    if (!dod3_vulkan_backend_selected(env, ini)) return;
    done = 1;
    dxgi = dod3_pin_system_dxgi();
    if (dxgi < 0) {
        fprintf(stderr, "[RSX vulkan] the dxgi.dll already loaded is not Windows' own "
                        "(ReShade installed for DirectX, or another proxy). The AMD driver calls it and the "
                        "process closes with an access violation, so this run uses D3D12. For Vulkan, install "
                        "ReShade's Vulkan layer and remove the dxgi.dll beside the game.\n");
        dod3_setenv("RSX_BACKEND", "d3d12", 1);
    } else if (dxgi > 0) {
        fprintf(stderr, "[RSX vulkan] a dxgi.dll beside the game was left unloaded; Windows' own is used. "
                        "ReShade's DirectX install crashes Vulkan on an AMD card. Its Vulkan layer does not use that file.\n");
    }
}
#endif

#ifdef _WIN32
extern "C" int dod3_setup_win(const wchar_t* base_dir, int force);   /* src/os/win32/setup_win.cpp */

/* dod3.exe is linked as a windowed program (CMakeLists.txt, DOD3_CONSOLE), so
 * it has a console only if one is lent to it. Output goes where the parent
 * redirected it (the scripts' logs: unchanged); with no redirection, to the
 * console of a terminal that started it; and from a double-click, to dod3.log
 * beside the executable (the previous run's kept as dod3.prev.log). */
/* Make `h` the process's standard output and error, as a parent's redirection
 * would: the Win32 handles and the C runtime's descriptors 1 and 2, which the
 * stdout/stderr streams already use. (Not freopen: it moves the streams onto
 * new descriptors and leaves 1 and 2 without a handle.) */
static void win_stdio_to(HANDLE h)
{
    SetStdHandle(STD_OUTPUT_HANDLE, h);
    SetStdHandle(STD_ERROR_HANDLE, h);
    /* Started with no standard handles at all (a double-click), the streams
     * have no descriptor yet: give them one first. */
    FILE* f;
    if (_fileno(stdout) < 0) freopen_s(&f, "NUL", "w", stdout);
    if (_fileno(stderr) < 0) freopen_s(&f, "NUL", "w", stderr);
    const int fd = _open_osfhandle((intptr_t)h, _O_TEXT | _O_APPEND);
    if (fd < 0) return;
    _dup2(fd, 1);
    _dup2(fd, 2);
    if (_fileno(stdout) > 2) _dup2(fd, _fileno(stdout));
    if (_fileno(stderr) > 2) _dup2(fd, _fileno(stderr));
    if (fd > 2 && fd != _fileno(stdout) && fd != _fileno(stderr)) _close(fd);
    setvbuf(stderr, NULL, _IONBF, 0);
}

/* A log on disk or in a pipe is buffered, a megabyte per stream, and flushed
 * by a thread of its own every 200 ms. Unbuffered -- the default for stderr,
 * and what win_stdio_to set -- every line was a WriteFile on the thread that
 * printed it, and the RSX walker sat in one for 173 ms and 385 ms in a play
 * session, dod3.log open under the antivirus's real-time scan. A console
 * keeps its line-by-line output. On a kill, up to 200 ms of lines are lost;
 * the crash handler flushes. */
static DWORD WINAPI win_stdio_flusher(LPVOID)
{
    SetThreadDescription(GetCurrentThread(), L"log flush");
    for (;;) {
        Sleep(200);
        fflush(stderr);
        fflush(stdout);
    }
}
static void win_stdio_buffer(void)
{
    const HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (!h || h == INVALID_HANDLE_VALUE) return;
    const DWORD t = GetFileType(h);
    if (t != FILE_TYPE_DISK && t != FILE_TYPE_PIPE) return;
    setvbuf(stderr, NULL, _IOFBF, 1u << 20);
    setvbuf(stdout, NULL, _IOFBF, 1u << 20);
    HANDLE th = CreateThread(NULL, 0, win_stdio_flusher, NULL, 0, NULL);
    if (th) CloseHandle(th);
}

static void win_stdio_init(void)
{
    const HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    const bool force_log = getenv("DOD3_LOG_FILE") != NULL;   /* the double-click path, from anywhere */
    if (!force_log && h && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN) return;
    if (!force_log && AttachConsole(ATTACH_PARENT_PROCESS)) {
        const HANDLE con = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       NULL, OPEN_EXISTING, 0, NULL);
        if (con != INVALID_HANDLE_VALUE) win_stdio_to(con);
        return;
    }
    wchar_t log[MAX_PATH] = L"", prev[MAX_PATH];
    GetModuleFileNameW(NULL, log, MAX_PATH);
    wchar_t* sl = wcsrchr(log, L'\\');
    if (!sl || (size_t)(sl - log) + 16 >= MAX_PATH) return;
    wcscpy_s(sl + 1, MAX_PATH - (sl + 1 - log), L"dod3.prev.log");
    wcscpy_s(prev, MAX_PATH, log);
    wcscpy_s(sl + 1, MAX_PATH - (sl + 1 - log), L"dod3.log");
    MoveFileExW(log, prev, MOVEFILE_REPLACE_EXISTING);
    /* Append-only, so the two descriptors never overwrite each other. */
    const HANDLE f =
        CreateFileW(log, FILE_APPEND_DATA | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) win_stdio_to(f);
    /* How the run before ended, from the end of its log: a run of this
     * release or later ends with a [session] line (Quit Game, the window's
     * close) or [crash] lines; neither means it was killed or hung, which a
     * report should say. */
    const HANDLE p = CreateFileW(prev, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (p == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size = {};
    GetFileSizeEx(p, &size);
    static char tail[1 << 16];
    DWORD got = 0;
    LARGE_INTEGER at;
    at.QuadPart = size.QuadPart > (LONGLONG)sizeof tail - 1 ? size.QuadPart - (LONGLONG)(sizeof tail - 1) : 0;
    SetFilePointerEx(p, at, NULL, FILE_BEGIN);
    ReadFile(p, tail, sizeof tail - 1, &got, NULL);
    tail[got] = 0;
    static char head[1 << 14];
    head[0] = 0;
    DWORD hgot = 0;
    at.QuadPart = 0;
    SetFilePointerEx(p, at, NULL, FILE_BEGIN);
    ReadFile(p, head, sizeof head - 1, &hgot, NULL);
    head[hgot] = 0;
    CloseHandle(p);
    if (!strstr(head, "[system]")) return;   /* a release before these lines */
    if (strstr(tail, "[crash]"))
        fprintf(stderr, "[system] the run before crashed (its log is dod3.prev.log)\n");
    else if (!strstr(tail, "[session]") && !strstr(tail, "window closed"))
        fprintf(stderr, "[system] the run before ended without quitting: killed, hung or crashed without a report "
                        "(its log is dod3.prev.log)\n");
}
#endif

/* Our stand-in flashMP3.pic (see the PS3_DEV_FLASH default in main()):
 * wanted unless Sony's decoder is asked for; written out only when the copy
 * there differs. */
static bool dod3_mp3_standin_wanted()
{
    const char* e = getenv("DOD3_MP3_NATIVE");
    if (e && e[0] == '0') return false;
    return !getenv("DOD3_MP3_CHECK") && !getenv("DOD3_MP3_TRACE") && !getenv("DOD3_MP3_DUMP");
}
static bool dod3_mp3_standin_install(const char* dev_flash)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path p = fs::path(dev_flash) / "sys" / "external" / "flashMP3.pic";
    if (fs::file_size(p, ec) == sizeof k_dod3_mp3_standin && !ec) {
        std::ifstream in(p, std::ios::binary);
        std::string have((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (have.size() == sizeof k_dod3_mp3_standin && !memcmp(have.data(), k_dod3_mp3_standin, have.size()))
            return true;
    }
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(k_dod3_mp3_standin), sizeof k_dod3_mp3_standin);
    out.close();
    if (!out) fprintf(stderr, "[mp3] cannot write %s\n", dod3::utf8(p).c_str());
    return static_cast<bool>(out);
}

/* File arguments from `from` on, as paths. On Windows from the wide command
 * line: argv is in the ANSI code page, which cannot hold every name
 * ("Kainé's Garb.pkg" is not valid UTF-8 there). */
static std::vector<std::filesystem::path> cli_paths(int argc, char** argv, int from)
{
    std::vector<std::filesystem::path> out;
#ifdef _WIN32
    (void)argv;
    int n = 0;
    if (LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n)) {
        for (int i = from; i < n && i < argc; i++) out.emplace_back(w[i]);
        LocalFree(w);
    }
#else
    for (int i = from; i < argc; i++) out.push_back(std::filesystem::u8path(argv[i]));
#endif
    return out;
}

/* On Android SDL_main.h (included at the top) makes this SDL_main, which SDL's
 * activity calls on a thread of its own once libmain.so is loaded. */
int main(int argc, char** argv)
{
#ifdef PS3RECOMP_HOST_CONSOLE
    /* First thing on a console: its log, this thread's floating-point state.
     * The port's own lines are on standard error: they go with the rest. A
     * console starts a title with no arguments worth reading. (A console's
     * rules on a computer keep theirs: --scan, --selftest and --check are
     * how the device setup's console side is tried there.) */
    ps3_console_init("dod3");
    ps3_console_log_stderr();
#ifndef PS3RECOMP_CONSOLE_HOSTTEST
    static char s_console_arg0[] = "dod3";
    static char* s_console_argv[] = { s_console_arg0, NULL };
    argc = 1;
    argv = s_console_argv;
#endif
#endif
#ifdef __ANDROID__
    dod3_android_env();   /* the environment an app is not given (src/os/linux/setup_linux.cpp) */
#endif
    dod3_boot_mark("main");
#ifdef _WIN32
    win_stdio_init();
#endif
    /* The processor was checked before main (x86_level_gate). */
#ifdef _WIN32
    /* DOD3_CRT_FMA3=0: the C runtime's fma() without the FMA3 instruction, as
     * on a processor that lacks it (see ab_crtfma3). */
    if (const char* e = getenv("DOD3_CRT_FMA3")) {
        if (e[0] == '0' && !e[1]) _set_FMA3_enable(0);
    }
#endif
    /* No arguments -- a double-click, a shortcut -- or --setup: the release
     * layout. Everything is relative to the executable's directory (the
     * player's files, dod3.ini, saves, shader cache), the title and disc root
     * default accordingly, and missing files are asked for first
     * (the installer, src/install/install.h lists them). With an ELF argument
     * the developer layout is unchanged. */
    static char s_release_elf[1024];
    snprintf(s_release_elf, sizeof s_release_elf, "%s", game_path(dod3setup::eboot_path()).c_str());   /* per version */
    static char* s_release_argv[3];
    /* --check <file>...: what the installer makes of each file (the disc,
     * the update, DLC), installing nothing (support, and tests). */
    if (argc >= 3 && (!strcmp(argv[1], "--check") || !strcmp(argv[1], "--check-disc"))) {
        int bad = 0;
        for (const std::filesystem::path& f : cli_paths(argc, argv, 2)) {
            dod3setup::Source s;
            std::string err;
            const bool ok = dod3setup::identify(f, &s, &err);
            printf("%s: %s", dod3::utf8(f).c_str(), ok ? s.name.c_str() : err.c_str());
            if (ok) printf(" (%.2f GB to install)", (double)s.bytes / (1u << 30));
            printf("\n");
            bad |= !ok;
        }
        return bad;
    }
    /* --scan <folder>...: what the device setup would find in those folders
     * (src/install/scan.h), installing nothing (support, and tests). */
    if (argc >= 3 && !strcmp(argv[1], "--scan")) return dod3setup::scan_cli(cli_paths(argc, argv, 2));
    /* --selftest: the same as --scan --selftest */
    if (argc == 2 && !strcmp(argv[1], "--selftest")) return dod3setup::scan_cli({ std::filesystem::path("--selftest") });
    /* --install <file>...: the installer without a UI, into the release
     * layout (any mix of the disc, the update and DLC packages). */
    if (argc >= 3 && !strcmp(argv[1], "--install")) {
#ifdef _WIN32
        wchar_t dir[MAX_PATH] = L"";
        GetModuleFileNameW(NULL, dir, MAX_PATH);
        if (wchar_t* sl = wcsrchr(dir, L'\\')) *sl = 0;
        const std::filesystem::path base(dir);
#elif defined(__APPLE__)
        const char* data = dod3_mac_data_dir();
        if (!data) return 1;
        const std::filesystem::path base(data);
#elif defined(DOD3_LINUX_DESKTOP)
        const char* data = dod3_linux_data_dir();
        if (!data) return 1;
        const std::filesystem::path base(data);
#else
        const std::filesystem::path base = std::filesystem::path(argv[0]).parent_path();
#endif
        /* --keys <file>: the keys for the executable (install/keys.h) */
        std::vector<std::filesystem::path> files = cli_paths(argc, argv, 2), install_files;
        std::filesystem::path keys;
        for (size_t i = 0; i < files.size(); i++) {
            if (files[i] == "--keys" && i + 1 < files.size())
                keys = files[++i];
            else
                install_files.push_back(files[i]);
        }
        /* DOD3_INSTALL_BASE: somewhere else (tests) */
        const std::filesystem::path tb = dod3::env_path("DOD3_INSTALL_BASE");
        return dod3setup::install_files_cli(tb.empty() ? base : tb, install_files, keys);
    }
    const bool force_setup = argc >= 2 && !strcmp(argv[1], "--setup");
    /* dod3.ini is found beside the executable, the launcher's before the
     * game's. On Windows by its own path as UTF-8, not argv[0]: that is in the
     * ANSI code page, whose bytes for a folder named in Cyrillic on a system
     * set to Cyrillic std::filesystem::u8path refused with an exception that
     * nothing caught (the game ended, 0xC0000409), and which has '?', or a
     * look-alike, for a character the code page lacks. */
#ifdef _WIN32
    s_exe_path = dod3::utf8(dod3::exe_path());
#else
    if (argv[0]) s_exe_path = argv[0];
#endif
    /* The launcher's and the setup's language (lang.h): DOD3_UI_LANGUAGE, else
     * the system's; a translation is looked for beside the executable too. */
    static bool ui_language_set = false;
    auto init_ui_language = [] {
        ui_language_set = true;
        const size_t slash = s_exe_path.find_last_of("/\\");
        dod3::lang_init(
            std::filesystem::u8path(slash == std::string::npos ? std::string() : s_exe_path.substr(0, slash)),
            std::filesystem::u8path(dod3_settings_path_now()));
    };
    /* --prepare --game=<file> --update=<file> [--dlc<N>=<file>]...: the setup
     * with no window, for a launcher (src/install/install.h, prepare_cli;
     * recomplauncher.json). Into the release layout, as --install. */
#if defined(_WIN32) || defined(DOD3_LINUX_DESKTOP) || defined(__APPLE__)
    if (argc >= 2 && !strcmp(argv[1], "--prepare")) {
#ifdef __APPLE__
        /* The launcher's folder for the game, the one holding the app
         * (src/os/macos/setup_mac.mm). A new install's settings are the
         * app's default (Contents/Resources), with Play going straight to
         * the game, as below. */
        const char* data = dod3_mac_data_dir();
        if (const char* tb = getenv("DOD3_INSTALL_BASE"); tb && *tb) data = tb;
        if (!data || chdir(data) != 0) {
            fprintf(stderr, "cannot open the data folder %s\n", data ? data : "(none)");
            return 1;
        }
        const std::filesystem::path base(data);
        if (dod3_mac_seed_settings(data))
            dod3::ini_write(base / "dod3.ini", { { "DOD3_LAUNCHER", "0" } });
        init_ui_language();
        return dod3setup::prepare_cli(base, cli_paths(argc, argv, 2));
#else
#ifdef _WIN32
        wchar_t dir[MAX_PATH] = L"";
        GetModuleFileNameW(NULL, dir, MAX_PATH);
        if (wchar_t* sl = wcsrchr(dir, L'\\')) *sl = 0;
        std::filesystem::path base(dir);   /* (s_exe_path is the real folder's already, whatever argv[0] says) */
#else
        const char* data = dod3_linux_data_dir();
        if (!data) return 1;
        std::filesystem::path base(data);
#endif
        /* DOD3_INSTALL_BASE: somewhere else (tests) */
        if (std::filesystem::path tb = dod3::env_path("DOD3_INSTALL_BASE"); !tb.empty()) base = tb;
        /* A new install's settings: the defaults, and Play goes straight to the
         * game, the launcher that ran this being the one the player uses
         * (Settings > System > Launcher at Start turns ours back on). */
        if (settings_from_defaults()) {
            const char* ini = dod3_settings_path_now();
            dod3::ini_write(std::filesystem::u8path(ini), { { "DOD3_LAUNCHER", "0" } });
        }
        init_ui_language();
        return dod3setup::prepare_cli(base, cli_paths(argc, argv, 2));
#endif
    }
#endif
    if (argc < 2 || force_setup) {
#ifdef _WIN32
        wchar_t dir[MAX_PATH] = L"";
        GetModuleFileNameW(NULL, dir, MAX_PATH);
        if (wchar_t* sl = wcsrchr(dir, L'\\')) *sl = 0;
        /* DOD3_INSTALL_BASE: somewhere else (tests). (Not _wgetenv: in a
         * program with a narrow main, the C runtime makes its wide copy of the
         * environment from the ANSI code page's: '?', or a look-alike, for what
         * that lacks.) */
        if (const std::filesystem::path tb = dod3::env_path("DOD3_INSTALL_BASE"); !tb.empty())
            wcsncpy_s(dir, tb.c_str(), _TRUNCATE);
        SetCurrentDirectoryW(dir);
        settings_from_defaults();
        init_ui_language();
        pin_vulkan_dxgi();   /* dod3.ini's vulkan too, before the launcher's Direct3D 12 window */
        if (dod3_setup_win(dir, force_setup ? 1 : 0) != 0) return 1;
#elif defined(__APPLE__)
        /* Not the app's folder -- a signed .app is read-only, and a
         * downloaded one may run from a translocated copy -- but
         * ~/Library/Application Support/Drakengard 3 Recompiled
         * (src/os/macos/setup_mac.mm). Option held at launch opens the launcher. */
        const char* data = dod3_mac_data_dir();
        /* DOD3_INSTALL_BASE: somewhere else (tests) */
        if (const char* tb = getenv("DOD3_INSTALL_BASE"))
            if (*tb) data = tb;
        if (!data || chdir(data) != 0) {
            fprintf(stderr, "cannot open the data folder %s\n", data ? data : "(Application Support)");
            return 1;
        }
        dod3_mac_log_to_file();
        init_ui_language();
        if (dod3_setup_mac(data, force_setup ? 1 : 0) != 0) return 1;
#elif defined(PS3RECOMP_HOST_CONSOLE)
        /* The folder the console gives the title, with the game copied into
         * it; no current folder is relied on, every path is a whole one
         * (src/os/console/setup_console.cpp, which also says how the settings
         * get there with no launcher to write them). */
        s_exe_path = data_path("dod3");   /* dod3.ini is the title's folder's */
        dod3_console_settings();          /* dod3.ini from dod3.default.ini, the first time */
        dod3_console_writetest();         /* only with writetest.txt in the data folder */
        init_ui_language();
        /* the launcher, with its Setup page when there is no game yet */
        if (dod3_console_launcher() != 0) ps3_console_exit(0);
        if (dod3_console_setup() != 0) ps3_console_exit(1);
#elif defined(__linux__)
        /* The executable's folder, as on Windows, unless it cannot be written
         * to: then ~/.local/share/dod3-recomp (src/os/linux/setup_linux.cpp). */
        const char* data = dod3_linux_data_dir();
        /* DOD3_INSTALL_BASE: somewhere else (tests) */
        if (const char* tb = getenv("DOD3_INSTALL_BASE"))
            if (*tb) data = tb;
        if (!data || chdir(data) != 0) {
            fprintf(stderr, "cannot open the data folder %s\n", data ? data : "(none)");
            return 1;
        }
        dod3_linux_log_to_file();
#ifdef __ANDROID__
        {
            char mfr[PROP_VALUE_MAX] = "", model[PROP_VALUE_MAX] = "", soc[PROP_VALUE_MAX] = "",
                 rel[PROP_VALUE_MAX] = "";
            __system_property_get("ro.product.manufacturer", mfr);
            __system_property_get("ro.product.model", model);
            __system_property_get("ro.soc.model", soc);
            if (!soc[0]) __system_property_get("ro.hardware", soc);
            __system_property_get("ro.build.version.release", rel);
            const long pages = sysconf(_SC_PHYS_PAGES);
            const long page_sz = sysconf(_SC_PAGESIZE);
            const unsigned long long ram_mib =
                (pages > 0 && page_sz > 0) ? ((unsigned long long)pages * (unsigned long long)page_sz) >> 20 : 0ULL;
            fprintf(stderr, "[android] device: %s %s, SoC: %s, Android %s, RAM: %llu MiB\n",
                    mfr[0] ? mfr : "unknown", model[0] ? model : "unknown",
                    soc[0] ? soc : "unknown", rel[0] ? rel : "unknown", ram_mib);
        }
#endif
        /* A new install's settings: the release's dod3.default.ini copied to
         * dod3.ini in the data folder (when that is elsewhere,
         * dod3_linux_data_dir has made it already) */
        {
            const std::string real_exe = s_exe_path;
            s_exe_path = std::string(data) + "/dod3";
            settings_from_defaults();
            s_exe_path = real_exe;
        }
        /* dod3.ini is the data folder's from here (the executable's may be read-only) */
        init_ui_language();   /* (translations beside the real executable; the settings below are the data folder's) */
        s_exe_path = std::string(data) + "/dod3";
        if (dod3_setup_linux(data, force_setup ? 1 : 0) != 0) return 1;
#else
        if (!dod3setup::installed(".").ready()) {
            printf("usage: %s <PPU ELF>\n(or run it from a folder the installer has set up: %s --install <file>...; "
                   "see src/install/install.h)\n",
                   argv[0], argv[0]);
            return 2;
        }
#endif
        dod3_setenv("PS3_TITLE", "Drakengard 3", 0);
        dod3_setenv("PS3_VFS_ROOT", "game/disc", 0);
        s_release_argv[0] = argv[0];
        s_release_argv[1] = s_release_elf;
        s_release_argv[2] = NULL;
        argv = s_release_argv;
        argc = 2;
    }
    dod3_boot_mark("the setup's checks done");
    load_settings_file();
#ifdef _WIN32
    pin_vulkan_dxgi();   /* ELF start, or the launcher set RSX_BACKEND after its window */
#endif
    /* the game's menus' language falls back on the launcher's, and their
     * translations are looked for beside the executable: started with an ELF
     * (no launcher), that is found now */
    if (!ui_language_set) init_ui_language();
#ifdef __linux__
    /* Timer slack (see slack_apply): before any thread starts, so all inherit it */
    {
        const char* e = getenv("DOD3_TIMERSLACK_NS");
        const long ns = e && *e ? atol(e) : 1;
        if (ns > 0) prctl(PR_SET_TIMERSLACK, (unsigned long)ns);
    }
#endif

    if (argc < 2) {
        printf("usage: %s <PPU ELF>\n", argv[0]);
        return 2;
    }

#ifdef _WIN32
    /* 1 ms timer resolution. The default granularity is about 15.6 ms, which
     * inflates every shorter wait the title makes and throttles the whole
     * thing. POSIX timers are already fine-grained. */
    timeBeginPeriod(1);
    setvbuf(stdout, NULL, _IONBF, 0);   /* unbuffered: do not lose prints on a kill */
    win_crash_start();
    win_stdio_buffer();                 /* ...except into a file or a pipe: buffered, flushed every 200 ms */
    pgo_writer_start();                 /* nothing unless DOD3_PGO=generate */
#else
    pgo_writer_start();                 /* nothing unless DOD3_PGO=generate */
#endif

    printf("=== Drakengard 3 Recompiled %s (BLUS31197 %s) ===\n", DOD3_VERSION_SHOWN, DOD3_EBOOT_NAME);
    fflush(stdout);
    /* The machine and which download this is (docs/DEBUGGING.md, "a player's log"). */
    dod3::log_system(
#if defined(DOD3_X86_V3)
        "the AVX2 download (x86-64-v3)"
#elif defined(DOD3_X86_V2)
        "the NoAVX2 download (x86-64-v2)"
#else
        ""
#endif
    );
    /* Where the player is: each map package the game opens, at the same
     * clock as the [frametime] lines (seconds since the first frame). */
    ps3_fs_open_hook = level_open_hook;

    /* Drakengard 3's RHI appends commands behind a JUMP-to-self park and patches
     * the park shortly after. The toolkit's FIFO resyncs skip past such a park
     * and drop the back-end label releases the render thread waits on, so keep
     * the FIFO waiting instead. An explicit GCM_FIFO_NO_RESYNC=0 overrides. */
    dod3_setenv("GCM_FIFO_NO_RESYNC", "1", 0);
    /* The memory-manager SPU tasks send on SPU port 1, the port lv2 would hand
     * a dynamic attach; the toolkit hands out 0x10 upward unless told not to. */
    dod3_setenv("SPURS_DYNPORT_LOW", "1", 0);
#if defined(__SWITCH__)
    /* The Switch hands no fault back to the program unless PS3_SWITCH_FAULTS=1
     * (ps3recomp/docs/SWITCH.md), so guest memory that host code writes through
     * pointers of its own is committed up front: main memory, the block the
     * game maps for the RSX at 0x30000000, the 16 MB at 0x50000000 and at
     * 0x58000000 (the sound's buffers), and the RSX's local memory: what the
     * runs in an emulator needed. dod3.env may set others. */
    dod3_setenv("PS3_SWITCH_PRECOMMIT",
                "00000000-10000000,30000000-30400000,50000000-51000000,58000000-59000000,C0000000-D0000000", 0);
#endif
    /* Loading the title peaks around 514 MB, just past the default overflow
     * window's end at 0x80000000; give it room. */
    dod3_setenv("SYS_MEM_OVERFLOW_END", "88000000", 0);
    /* The ShaderPatching job chain must run inside RunJobChain: the render
     * thread refills its 21 job descriptors every frame, and a job that runs
     * late reads the refilled one and never clears the FIFO park it was for. */
    dod3_setenv("SPURS_JC_SYNC", "1", 0);
    /* The HLE posts a job-chain completion event to every lv2 queue attached
     * to SPURS. This title's only attached queue belongs to CellMemoryManager,
     * which reads each one as a request and allocates: 400 MB in five seconds. */
    dod3_setenv("SPURS_JC_DONE_EVENTS", "0", 0);
    /* The toolkit's per-event log is on whenever stderr is redirected: two
     * lines and two flushes per SPURS job, a line per event-queue wait. At
     * this title's ~2700 jobs/s that is a measurable share of the render
     * thread, and the threads contend for the FILE lock. Quiet unless asked
     * (PS3_VERBOSE=1); the port's own milestone lines are not gated by it. */
    dod3_setenv("PS3_VERBOSE", "0", 0);
    /* The toolkit's lwcond wait gives up after PS3_LWCOND_POLL_MS (1 by
     * default) and lets the guest look again, signal or not. A signal wakes
     * its waiters at once either way, so here the poll only woke idle
     * threads: FIOS's seven, 1000 times a second each, ~5% of a core on the
     * Deck. A guest's own shorter timeout still applies. */
    dod3_setenv("PS3_LWCOND_POLL_MS", "50", 0);
    /* The console language. With PS3_LANG unset the toolkit answers the host's
     * UI language; this title has always been told English (US), and the DLC
     * English switch and the Spanish mod were made for that answer. The disc
     * has one more language, French, complete through the update and the DLC:
     * DOD3_LANGUAGE = fr (the launcher's Language row) asks for it. An
     * explicit PS3_LANG still picks another. */
    {
        const char* l = getenv("DOD3_LANGUAGE");
        dod3_setenv("PS3_LANG", l && !strcmp(l, "fr") ? "fr" : "en", 0);
    }
    /* The one firmware file the title loads: MultiStream fetches its MP3
     * decoder from /dev_flash/sys/external/flashMP3.pic when the first MP3
     * stream starts (without it the audio SPU task dies and the game hangs on
     * the next sound). We decode natively (src/apu/mp3_native.c), so what it
     * loads is our stand-in, written to gamedata/dev_flash -- nothing from the
     * firmware is needed. DOD3_MP3_NATIVE=0 and the MP3 check modes use Sony's
     * decoder instead, from a firmware dev_flash in fw/dev_flash. */
    {
        const std::string standin = data_path("gamedata/dev_flash");
        if (!getenv("PS3_DEV_FLASH") && dod3_mp3_standin_wanted() && dod3_mp3_standin_install(standin.c_str()))
            dod3_setenv("PS3_DEV_FLASH", standin.c_str(), 1);
    }
    dod3_setenv("PS3_DEV_FLASH", data_path("fw/dev_flash").c_str(), 0);
    /* The photo mode (F6), then the in-game layer that draws its panel, the
     * trophies' pop-ups and the performance read-out (src/ui/overlay.cpp). */
    dod3_photomode_install();
    dod3_overlay_install();
    /* The PhysX taskset (memory-manager and physics tasks sharing request
     * blocks) runs as hardware runs it: up to its maxContention (3) tasks at
     * once, started in creation order. With no limit its tasks raced (a task
     * read a request record before it was filled and died mid-chapter); one
     * at a time queued each Havok task behind the others for 1-3 ms in the
     * destruction scenes. SPURS_TASKSET_SERIAL=01AA7700 runs it one at a time. */
    dod3_setenv("SPURS_TASKSET_CONTENTION", "01AA7700", 0);
    /* The runtime treats SPU image 22 as You Don't Know Jack's cri media task
     * (context from the CreateTask globals, an EXIT that returns to the task).
     * Here image 22 is a PhysX task; it never returned and the serialised
     * taskset stalled behind it a few seconds into the first level. */
    dod3_setenv("SPU_CRI_IMAGE", "-1", 0);
    /* The modes that run a stretch of lifted SPU code up to an address
     * (cpu/spu_check.h: the native paths' checks, Sony's MP3 decoder) step it
     * through the trampoline. A lifted branch that calls its target directly
     * never comes back to that loop and runs on past the address, so these
     * modes keep the runtime's direct tail calls off. */
    {
        const char* n = getenv("DOD3_MP3_NATIVE");
        if (getenv("DOD3_SPU_NATIVE_CHECK") || getenv("DOD3_MP3_CHECK") || getenv("DOD3_MP3_TRACE") ||
            getenv("DOD3_MP3_DUMP") || (n && n[0] == '0'))
            dod3_setenv("PS3_SPU_DIRECT", "0", 0);
    }
    /* Drakengard 3's libgcm keeps NV0039 (memory-to-memory copy) on
     * subchannel 1: cellGcmSetTransferReportData is how its occlusion
     * queries come back. The runtime's default routes subchannel 1 to the 3D
     * engine (Twisted Metal binds NV4097 there). */
    dod3_setenv("GCM_SUBCH1_2D", "1", 0);
    /* The runtime's GCM window (labels, reports, the put/get/ref control
     * block and the IO offset tables) defaults to 0x20000000, and Drakengard 3
     * maps 10 MB of its own memory there (cellGcmMapMainMemory(0x20000000,
     * 0xA00000)): its occlusion-query results are copied to the start of it,
     * straight over the labels and the control block -- put and get turned to
     * 0xFFFF and misaligned values, the FIFO walker lost its place, and the
     * picture went black. 0x8F000000 is past the sys_memory overflow window
     * this port sets (..0x88000000) and below RSX local memory. */
    ppu_hle_inject_base = 0x8F000000u;
    /* The point-light shaft mask (fragment program fp-struct
     * 1a9b74dc1afc2a84) writes max(distance / radius, behind-the-light)^4
     * unclamped, and the shaft composite multiplies the scene by about
     * 0.3 + 1.05 * mask^2: the village interior's smoky doorway and windows
     * blew out to white. Clamped to [0, 1] the room matches the original. */
    dod3_setenv("RSX_FP_SAT_ALPHA", "1a9b74dc1afc2a84", 0);
    /* The targets that follow the internal resolution (RSX_SCALE): the
     * renderer's own rule is every one of 64 pixels or more each way. Here
     * the title draws into 1280x720, 640x360 and 322x182 (and a 512x512
     * and the 256x16 colour table), and the 322x182 ones are the blur chains
     * of its light shafts and its bloom: a few taps a pass, spaced for a
     * picture that soft. Made three times as fine they showed every tap --
     * the shaft through the roof of the village's hut a ladder of slanted
     * copies of the hole, the glow of embers a grid. Left at their own size
     * (the 182 is under 200) both look as they do at the original
     * resolution, at any scale. With 640x360 left alone as well (400) a seam
     * runs down the foliage of the open levels, so that one still scales. */
    dod3_setenv("RSX_SCALE_MIN", "200", 0);
    /* Our own version of the title's depth-of-field and bloom composite
     * (fp-struct a3e8d0b0476b7c09), shaders/override (RSX_FP_OVERRIDE_DIR),
     * in place of its translation for two settings:
     *   Post-Processing Quality, High (DOD3_POSTFX_QUALITY=high; its
     *   POSTFX_HIGH): the composite's blur and bloom are quarter-size
     *   targets stretched over the picture -- three times as far at 4K,
     *   where one bilinear tap shows their texels -- and it keeps the
     *   full-size picture where a pixel is half out of focus: at 4K sharp
     *   detail laid over the blur, at 1280x720 a picture as soft as its
     *   pixels. Ours reads the two smoothly and softens the picture as far
     *   as the pixel is out of focus; at 1280x720 it is the title's own.
     *   HDR (RSX_HDR, from the start): it also writes the renderer's HDR
     *   plane, each pixel's HDR version -- the light the title clips at
     *   white kept, through its own colour grade -- which the HDR present
     *   shows (switched on later in the game, HDR has no highlights until
     *   the next start).
     * The folder: the app's Resources on a Mac, else beside the executable,
     * else the working folder's. */
    const char* pq = getenv("DOD3_POSTFX_QUALITY");
    const char* hdr = getenv("RSX_HDR");
    const bool postfx_high = pq && !strcmp(pq, "high");
    if (postfx_high || (hdr && *hdr && hdr[0] != '0')) {
        static std::string dir = content_path("shaders/override");
        std::vector<std::string> where;
#ifdef __APPLE__
        if (const char* res = dod3_mac_resources_dir()) where.push_back(std::string(res) + "/shaders/override");
#elif defined(DOD3_LINUX_DESKTOP)
        /* the release's folder, which is not the data folder when that is
         * ~/.local/share/dod3-recomp (src/os/linux/setup_linux.cpp) */
        where.push_back(std::string(dod3_linux_exe_dir()) + "/shaders/override");
#endif
        const size_t slash = s_exe_path.find_last_of("/\\");
        if (slash != std::string::npos) where.push_back(s_exe_path.substr(0, slash + 1) + "shaders/override");
        std::error_code ec;
        for (const std::string& w : where)
            if (std::filesystem::is_directory(std::filesystem::u8path(w), ec)) { dir = w; break; }
#ifdef _WIN32
        dir = runtime_path(dir);
#endif
        dod3_setenv("RSX_FP_OVERRIDE_DIR", dir.c_str(), 0);
        if (postfx_high) dod3_setenv("RSX_FP_OVERRIDE_DEFINES", "POSTFX_HIGH", 0);
    }
    /* Translated shaders survive between runs (see rsx_metal_backend.m). */
    dod3_setenv("PS3RECOMP_MSL_CACHE", data_path("cache/msl").c_str(), 0);
    /* ...and compiled DXBC on Windows (rsx_d3d12_engine.c). */
    dod3_setenv("PS3RECOMP_DXBC_CACHE", data_path("cache/dxbc").c_str(), 0);
    mkdir(data_path("cache").c_str(), 0755);
#if defined(PS3RECOMP_VULKAN_ENGINE_SDL) || defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE) || defined(_WIN32)
    /* ...and the SPIR-V the guest's programs translate to (rsx_shader_spirv.cpp;
     * the directory has to exist), with the Vulkan engine's list of the
     * pipelines built (warmed up at the next start) and the driver's pipeline
     * cache beside it (rsx_vulkan_engine.c). Windows too, for its
     * RSX_BACKEND=vulkan: it had none of the three, and translated every
     * program again each start. */
    mkdir(data_path("cache/spirv").c_str(), 0755);
    dod3_setenv("PS3RECOMP_SPIRV_CACHE", data_path("cache/spirv").c_str(), 0);
#endif
    /* The draw engine lists every pipeline the game meets, its guest programs
     * and inputs, in cache/dxbc (guest_pipelines.txt, guest_programs.bin; the
     * list the shipped caches are made from, tools/shader_cache.py). The
     * folder exists on Windows; on the other platforms it is made here. */
    mkdir(data_path("cache/dxbc").c_str(), 0755);
    /* The pipelines the shipped caches were made from, by key
     * (shaders/known_pipelines.inc, tools/shader_cache.py keys): a pipeline
     * the game meets that is not among them is logged as a "[shaders] new
     * pipeline" line, its line of that list, to be added for the next
     * release. The leading 0 keeps the table from being empty. */
    {
        static const unsigned long long known[] = { 0ull,
#include "../shaders/known_pipelines.inc"
        };
        rsx_draw_engine_known_pipelines(known + 1, (unsigned)(sizeof known / sizeof known[0]) - 1u);
    }
    /* The sound driver (CDevSd's MultiStream threads and the MultiStream SPU
     * task, image 1 = spu_0000) at user-interactive QoS: at default QoS a
     * busy moment wrote its blocks late, 88 gaps (3.9 s of sound) in a
     * 4-minute battle, against 2 boosted (AUDIO_GAPS=1 counts them). */
    dod3_setenv("PPU_QOS_INTERACTIVE", "CDevSd", 0);
    dod3_setenv("SPU_QOS_INTERACTIVE", "1", 0);
#if defined(__SWITCH__)
    /* There that task is the busiest thread (75-88% of a core in play on a
     * Switch OLED, the sound crackling): the DSP plugin's biquads in plain
     * floats (apu/msdsp_hooks.c), a few bits off and inaudible, until the
     * exact form's FPCR path is checked on the console's GCC build.
     * DOD3_MSDSP_FAST=0 keeps the exact form. */
    dod3_setenv("DOD3_MSDSP_FAST", "1", 0);
#endif
    /* 6 GB / Low RAM Mode (DOD3_LOW_RAM=1): apply memory-saving defaults
     * without overwriting explicit user overrides from dod3.ini or the env. */
    if (const char* v = getenv("DOD3_LOW_RAM"); v && *v && v[0] != '0') {
        dod3_setenv("RSX_LOW_VRAM", "1", 0);
#ifdef __ANDROID__
        const long pages = sysconf(_SC_PHYS_PAGES);
        const long page_sz = sysconf(_SC_PAGESIZE);
        const unsigned long long ram_mib =
            (pages > 0 && page_sz > 0)
                ? ((unsigned long long)pages * (unsigned long long)page_sz) >> 20
                : 0;
        const char* threads = (ram_mib > 0 && ram_mib <= 4500ULL) ? "1" : "2";
#else
        const char* threads = "2";
#endif
        dod3_setenv("RSX_VK_WARMUP_THREADS", threads, 0);
        dod3_setenv("RSX_ASYNC_THREADS", threads, 0);
    }

    if (!alloc_guest_vm()) {
        fprintf(stderr, "ERROR: could not allocate the guest address space\n");
        return 1;
    }

    dod3_boot_mark("the guest address space");
    uint32_t entry = ppu_load_elf(argv[1]);
    dod3_boot_mark("the ELF loaded");
    if (!entry) {
        fprintf(stderr, "ERROR: could not load %s\n", argv[1]);
#ifdef _WIN32
        char msg[512];
        snprintf(msg, sizeof msg,
                 "The game's executable (%s) could not be loaded. Run dod3.exe --setup to "
                 "set the game up again.",
                 argv[1]);
        MessageBoxA(NULL, msg, "Drakengard 3 Recompiled", MB_OK | MB_ICONERROR);
#elif defined(DOD3_LINUX_DESKTOP)
        char msg[512];
        snprintf(msg, sizeof msg,
                 "The game's executable (%s) could not be loaded. Run dod3 --setup to "
                 "set the game up again.",
                 argv[1]);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Drakengard 3 Recompiled", msg, NULL);
#endif
        return 1;
    }
#if DOD3_EBOOT == 101
    /* 1.01 is the update: it finds its PATCH folder (the update's script
     * packages, which its EBOOT's hash table names) only when booted as one
     * (cellGame, PS3_GAME_PATCH). */
    dod3_setenv("PS3_GAME_PATCH", "1", 0);
#endif
    apply_fps_unlock();
    apply_unfocused();
    apply_sha_overrides();
    dod3_boot_mark("patches applied");
#ifndef PS3RECOMP_HOST_CONSOLE
    /* the title's game-data install as links onto the disc (install/install.h);
     * a console has no links and may not write beside the disc: the file
     * layer answers for those folders there (src/kernel/mods.cpp) */
    if (const std::filesystem::path root = dod3::env_path("PS3_VFS_ROOT"); !root.empty())
        dod3setup::gamedata_layout(root);
#endif
    dod3_boot_mark("the game-data layout");
    dod3_menu_patch_prepare();
    dod3_boot_mark("the menu patch");
    dod3_dlc_prepare();
    dod3_mods_prepare();
    dod3_boot_mark("DLC and mods");
#ifdef _WIN32
    /* DOD3_PROF / DOD3_STALL_MS / DOD3_STALL_SAMPLE: src/os/win32/prof.cpp. */
    win_prof_start();
#elif defined(__APPLE__)
    /* DOD3_PROF: src/os/macos/prof_mac.cpp. */
    mac_prof_start();
    if (const char* d = getenv("DOD3_STALL_SAMPLE")) {
        mkdir(d, 0755);
        pthread_t th;
        if (pthread_create(&th, NULL, stall_watch, (void*)d) == 0) pthread_detach(th);
    }
#endif
#ifdef __APPLE__
    if (getenv("DOD3_STUTTER_MS")) {
        pthread_t th;
        if (pthread_create(&th, NULL, cpu_watch, NULL) == 0) pthread_detach(th);
    }
#endif

    derive_vfs_root(argv[1]);
    printf("[boot] VFS root: %s\n", ppu_vfs_root);

    ppu_recomp_register();   /* lifted function table -> address map */
    dod3_boot_mark("the function table registered");
    dod3_load_log_start();   /* DOD3_LOAD_LOG: patches/load_idle.cpp */
#ifdef DOD3_DECOMP
    dod3_decomp_init();
#endif
    dod3_settings_menu_install();   /* the Graphics Settings page's two natives */
    dod3_sysset_install();          /* the tree detail row's hook */
    dod3_hud_aspect_install();      /* the HUD's markers in a view of another shape */
    /* The renderer's temporal upscalers ask where the title keeps its view:
     * Unreal Engine 3's view-projection matrix is vertex constants 0-3, and the
     * translation it adds to a world position first is constant 5. */
    rsx_view_constants_set(0, 5);
    dod3_song_autoplay_install();   /* branch D's final song: the lane, and auto-play if DOD3_SONG_AUTOPLAY=1 */
    dod3_achievements_start();      /* RecompLauncher's achievements, when it started the game (RL_SESSION) */
    dod3_cheats_install();          /* the launcher's Cheats tab (DOD3_CHEAT_*) */
    dod3_dragon_cursor_install();   /* the mouse moves the dragon's shooting cursor */
    dod3_pawn_step_install();       /* gravity in a part step, weighted as its move is */
    dod3_projectile_expiry_install(); /* a projectile past its range ends above 100 fps too */
    dod3_gauge_drain_install();     /* the Intoner gauge's drain, the part cut off carried over */
    dod3_camera_push_install();     /* the push away from a boxed-in camera, by the frame's time */
    dod3_text_reveal_install();     /* text uncovered a letter at a time, by the frame's time */
    dod3_archive_native_install();  /* the package loader's reads, natively */
    dod3_kbm_install();
    dod3_freecam_install();         /* before ps3_load_prx_modules, which gives it the pad's read */
    dod3_prompts_install();
    ps3_load_prx_modules();  /* this game's lifted system PRX, if it has any */
    ppu_hle_init();          /* firmware import NID -> HLE handlers */
    ppu_sysprx_register();   /* boot-critical CRT */
    ppu_fs_register();       /* cellFs over the game directory */
    lv2_init_syscalls();     /* the lv2 syscall table */

    /* Install the guest-callback hook, then start the frame clock. It no-ops
     * until the title registers its vblank and flip handlers during init. */
    g_ps3_guest_caller = harness_guest_caller;

    dod3_boot_mark("HLE modules and syscalls registered");
    printf("\n[boot] dispatching entry OPD 0x%08X (stack top 0x%08X)\n\n", entry, STACK_TOP);

#if defined(PS3RECOMP_HOST_CONSOLE)
    /* A console: the guest and the frame clock each on a thread whose stack
     * is asked for (the guest's 256 MB is cut to what the console allows,
     * PS3_CONSOLE_STACK_MB), and this thread, whose stack is the console's
     * small one, waits. The process ends from the guest's thread, or from the
     * frame clock when the system asks the title to close. */
    s_boot_entry = entry;
    {
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 16u * 1024 * 1024);
        pthread_t walker;
        if (pthread_create(&walker, &attr, frame_clock_thread, NULL) != 0) {
            fprintf(stderr, "ERROR: could not start the frame clock's thread\n");
            ps3_console_exit(1);
        }
        pthread_attr_setstacksize(&attr, 256u * 1024 * 1024);
        pthread_t guest;
        if (pthread_create(&guest, &attr, guest_main, NULL) != 0) {
            fprintf(stderr, "ERROR: could not start the guest thread\n");
            ps3_console_exit(1);
        }
        pthread_attr_destroy(&attr);
    }
    for (;;) Sleep(1000);
#elif defined(__APPLE__) || defined(__linux__)
    /* AppKit only creates windows on the main thread, and the Metal backend's
     * init dispatch_syncs onto the main queue when called from anywhere else.
     * With the guest occupying the main thread nothing drains that queue and
     * the frame clock deadlocks before it ever walks the FIFO -- the guest then
     * spins on GCM get forever. So on Apple the roles swap: the guest runs on
     * a thread with the same 256 MB host stack guest PPU threads get, and the
     * frame clock owns the main thread. A guest exit ends the process from
     * its own thread. */
    s_boot_entry = entry;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256u * 1024 * 1024);
    pthread_t guest;
    if (pthread_create(&guest, &attr, guest_main, NULL) != 0) {
        fprintf(stderr, "ERROR: could not start the guest thread\n");
        return 1;
    }
    pthread_attr_destroy(&attr);
    frame_clock(NULL);
    return 0;
#else
    CreateThread(NULL, 4u * 1024 * 1024, frame_clock, NULL, 0, NULL);

    wait_for_shaders();
    int rc = ppu_run(entry, STACK_TOP);
    printf("\n[boot] ppu_run returned %d (entry function unwound)\n", rc);

    /* A title that called sys_process_exit never reaches this line: that path
     * ends in the host exit(). Getting here means the entry function returned
     * instead, so hand back the status the guest published if it published
     * one. Returning a hardcoded 0 would report success for a run that never
     * got anywhere. */
    return g_sys_process_exit_called ? (int)g_sys_process_exit_code : 0;
#endif
}
