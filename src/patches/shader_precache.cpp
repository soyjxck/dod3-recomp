/* Shader precache (patches/shader_precache.h).
 *
 * At start the title already waits for the renderer's warm-up when asked
 * (src/main.cpp, wait_for_shaders). Before a mission, this waits on the game
 * thread once the load's packages are idle and the persistent level has held
 * still for two observations: the warm-up, if it is still going, and any
 * pipeline a draw has asked for that a worker has not finished. The frame
 * clock keeps presenting the loading screen, with the bar over it. Nothing
 * to wait for: it returns at once, which is the usual case after a full
 * precache at start. */
#include "patches/shader_precache.h"

#include "cpu/eboot.h"
#include "cpu/ppu.h"
#include "ppu_vm_page.h"
#include "rsx_warmup.h"
#include "util.h"
#include "win32_compat.h"

extern "C" int rsx_draw_engine_shader_pending(void);

#include <atomic>
#include <stdio.h>
#include <string.h>

namespace {

std::atomic<int> s_holding{ 0 };
int s_ready;
int s_start;
int s_mission;
Dod3PrecacheWatch s_watch;

void load(void)
{
    if (s_ready) return;
    s_ready = 1;
    const char* precache = getenv("DOD3_SHADER_PRECACHE");
    const char* wait = getenv("DOD3_SHADER_WAIT");
    const Dod3ShaderPrecacheMode mode = dod3_shader_precache_parse(precache);
    s_start = dod3_shader_precache_waits_at_start(mode, wait);
    s_mission = dod3_shader_precache_waits_at_mission(mode);
    fprintf(stderr, "[shaders] precache: %s\n",
            s_start && s_mission ? "the full list at start, and before each mission"
            : s_start          ? "the full list at start"
            : s_mission        ? "before each mission"
                               : "off, built in the background");
}

bool readable(uint32_t a, uint32_t n)
{
    if (!a || a + n < a) return false;
    for (uint32_t p = a >> 16; p <= (a + n - 1) >> 16; p++)
        if (!(__atomic_load_n(&g_ppu_vm_page[p], __ATOMIC_RELAXED) & PPU_VM_PAGE_RD)) return false;
    return true;
}

uint32_t persistent_level(void)
{
    if (!readable(DOD3_A_GWORLD, 4)) return 0;
    const uint32_t world = vm_read32(DOD3_A_GWORLD);
    if (!world || !readable(world + 0x50u, 4)) return 0;
    return vm_read32(world + 0x50u);   /* UWorld::PersistentLevel, as freecam.cpp */
}

uint32_t async_packages(void)
{
#ifdef DOD3_A_GOBJ_ASYNC_PACKAGES
    if (!readable(DOD3_A_GOBJ_ASYNC_PACKAGES + 4, 4)) return 0;
    return vm_read32(DOD3_A_GOBJ_ASYNC_PACKAGES + 4);
#else
    return 0;
#endif
}

/* The level's name, when it is plain text, for the log. Empty otherwise. */
void level_name(uint32_t level, char* out, size_t n)
{
    out[0] = 0;
#if !defined(DOD3_A_GNAMES) || !defined(DOD3_O_OBJECT_NAME)
    (void)level;
    (void)n;
    return;
#else
    if (n < 2 || !readable(level + DOD3_O_OBJECT_NAME, 4) || !readable(DOD3_A_GNAMES, 8)) return;
    const uint32_t index = vm_read32(level + DOD3_O_OBJECT_NAME);
    const uint32_t names = vm_read32(DOD3_A_GNAMES);
    if (index >= vm_read32(DOD3_A_GNAMES + 4) || !readable(names + index * 4, 4)) return;
    const uint32_t entry = vm_read32(names + index * 4);
    if (!entry || !readable(entry, 9) || (vm_read32(entry) & 1)) return;
    size_t i = 0;
    for (; i + 1 < n; i++) {
        const uint8_t c = vm_read8(entry + 8 + (uint32_t)i);
        if (!c) break;
        if (c < 32 || c > 126) {
            out[0] = 0;
            return;
        }
        out[i] = (char)c;
    }
    out[i] = 0;
#endif
}

int busy(rsx_warmup_state* st)
{
    memset(st, 0, sizeof *st);
    const int have = rsx_warmup_progress(st);
    if (have && st->running) return 1;
    return rsx_draw_engine_shader_pending() > 0;
}

void wait_for_mission(uint32_t level)
{
    rsx_warmup_state st;
    if (!busy(&st)) return;
    char name[64];
    level_name(level, name, sizeof name);
    const uint64_t t0 = dod3_now_us();
    fprintf(stderr, "[shaders] before %s: waiting for shaders (%u listed, %d pipelines still building)\n",
            name[0] ? name : "the mission", st.total, rsx_draw_engine_shader_pending());
    s_holding.store(1, std::memory_order_release);
    /* A build that never finishes must not hold the mission forever. The
     * start's wait has no limit; two minutes is past a slow machine's full
     * list (dod3.ini). */
    while (busy(&st) && dod3_now_us() - t0 < 120000000ull) Sleep(10);
    s_holding.store(0, std::memory_order_release);
    const int left = rsx_draw_engine_shader_pending();
    fprintf(stderr, "[shaders] before %s: shaders %s after %.1f s (%u of %u built, %d pipelines still building)\n",
            name[0] ? name : "the mission", (left || st.running) ? "left" : "ready",
            (double)(dod3_now_us() - t0) / 1e6, st.built, st.total, left);
}

}  // namespace

int dod3_shader_precache_at_start(void)
{
    load();
    return s_start;
}

int dod3_shader_precache_at_mission(void)
{
    load();
    return s_mission;
}

int dod3_shader_precache_holding(void) { return s_holding.load(std::memory_order_acquire); }

void dod3_shader_precache_tick(void)
{
    load();
    if (!s_mission) return;
    const uint32_t level = persistent_level();
    rsx_warmup_state st;
    if (!dod3_shader_precache_watch(&s_watch, async_packages(), level, busy(&st))) return;
    wait_for_mission(level);
}
