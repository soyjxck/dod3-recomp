/* Shader precache at a mission load (src/patches/shader_precache.h).
 * Start-up's wait is src/main.cpp's wait_for_shaders. */
#include "patches/shader_precache.h"

#include "rsx_warmup.h"
#include "util.h"
#include "win32_compat.h"

#include <atomic>
#include <stdio.h>
#include <stdlib.h>

static int boot_mode(void)
{
    static int mode = -1;
    if (mode < 0) mode = dod3_shader_precache_mode(getenv("DOD3_SHADER_WAIT"));
    return mode;
}

int dod3_shader_precache_boot_mode(void) { return boot_mode(); }

static std::atomic<int> s_holding{ 0 };

int dod3_shader_precache_holding(void) { return s_holding.load(std::memory_order_acquire); }

/* The guest sleeps here; the frame clock keeps the window up and draws the
 * bar. Blocking turns the bar into the one that cannot be skipped. The
 * workers keep the priority they started at, and with the guest asleep they
 * still run. */
static void hold_for_shaders(void)
{
    rsx_warmup_state st;
    if (!rsx_warmup_progress(&st) || !st.running) return;
    rsx_warmup_set_blocking(1);
    s_holding.store(1, std::memory_order_release);
    dod3_guest_hold(1);
    const uint64_t t0 = dod3_now_us();
    fprintf(stderr, "[shaders] a mission waits for its shaders: %u listed, %u ready (DOD3_SHADER_WAIT=mission)\n",
            st.total, st.built + st.failed);
    while (rsx_warmup_progress(&st) && st.running) Sleep(10);
    dod3_guest_hold(0);
    s_holding.store(0, std::memory_order_release);
    fprintf(stderr, "[shaders] ready after %.1f s: %u of %u built (%u not); the mission starts\n",
            (double)(dod3_now_us() - t0) / 1e6, st.built, st.total, st.failed);
}

void dod3_shader_precache_on_frame(unsigned frame_draws, unsigned packages)
{
    if (boot_mode() != DOD3_SHADER_PRECACHE_MISSION) return;

    /* A loading screen: few draws, and packages still coming in. The scene
     * that follows is the mission. */
    static int load_seen;
    const int loading = frame_draws < 300u;
    if (packages > 0 && loading) load_seen = 1;

    rsx_warmup_state st;
    const int running = rsx_warmup_progress(&st) && st.running;
    if (dod3_shader_precache_should_hold(DOD3_SHADER_PRECACHE_MISSION, running, load_seen, (int)packages)) {
        hold_for_shaders();
        load_seen = 0;
        return;
    }
    if (!loading && packages == 0) load_seen = 0;
}
