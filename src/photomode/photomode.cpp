/* Photomode coordinator (F6): toggle, panel state, config, and subsystem lifecycle. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <mutex>
#include "cpu/eboot.h"
#include "input/freecam.h"
#include "input/kbm.h"
#include "photomode/internal.h"
#include "photomode/photomode.h"

namespace {

constexpr uint16_t kPadRight = 1 << 5;
constexpr uint16_t kPadL1 = 1 << 10;
constexpr uint16_t kPadTriangle = 1 << 12;

enum Bind {
    kToggle,
    kMenu,
    kBinds
};

const char* const kBindName[kBinds] = {
    "DOD3_PHOTOMODE_KEY",
    "DOD3_PHOTOMODE_MENU_KEY",
};
const char* const kBindDefaults[kBinds] = {
    "F6",
    "Tab",
};

bool s_enabled = true;
bool s_overlay = true;
bool s_auto_freeze = true;

std::atomic<bool> s_active{ false };
std::atomic<bool> s_panel_open{ false };

int s_keys[kBinds][4];
int s_nkeys[kBinds];
bool s_held[kBinds];
bool s_combo_last = false;
bool s_tri_last = false;

std::mutex s_status_mu;
Dod3PhotomodeStatus s_status{};

std::mutex s_panel_cmd_mu;
bool s_has_panel_cmd = false;
bool s_req_panel_open = false;

bool any_held(int b, bool focused)
{
    if (!focused) return false;
    for (int i = 0; i < s_nkeys[b]; i++)
        if (dod3_kbm_key_held(s_keys[b][i])) return true;
    return false;
}

bool edge(int b, bool focused)
{
    const bool now = any_held(b, focused);
    const bool was = s_held[b];
    s_held[b] = now;
    return now && !was;
}

void publish_status()
{
    bool postfx_disabled = false;
#ifdef DOD3_FN_UBER_CREATE_PROXY
    if (dod3photo::readable(DOD3_A_SYSTEM_SETTINGS_DATA + 0x03Cu, 4))
        postfx_disabled = (vm_read32(DOD3_A_SYSTEM_SETTINGS_DATA + 0x03Cu) == 0);
#endif
    Dod3FreeCamState cam{};
    dod3_freecam_get_state(&cam);

    std::lock_guard<std::mutex> lk(s_status_mu);
    s_status.active = s_enabled && s_active.load(std::memory_order_relaxed);
    s_status.overlay_enabled = s_overlay;
    s_status.panel_open = s_status.active && s_panel_open.load(std::memory_order_relaxed);
#ifdef DOD3_FN_UBER_CREATE_PROXY
    s_status.postfx_supported = true;
#else
    s_status.postfx_supported = false;
#endif
    s_status.postfx_globally_disabled = postfx_disabled;
    s_status.cam = cam;
}

void exit_photomode(bool release_camera)
{
    if (!s_active.load(std::memory_order_relaxed)) return;
    dod3photo::pose_on_exit();
    dod3photo::face_on_exit();
    dod3photo::postfx_on_exit();
    {
        std::lock_guard<std::mutex> lk(s_panel_cmd_mu);
        s_has_panel_cmd = false;
    }
    s_panel_open.store(false, std::memory_order_relaxed);
    s_active.store(false, std::memory_order_relaxed);
    dod3_freecam_set_cursor_unlocked(false);
    if (release_camera) {
        dod3_freecam_request_photomode(false);
    }
    publish_status();
    fprintf(stderr, "[photomode] off%s\n", release_camera ? "" : " (switched to Free Cam)");
}

void read_config()
{
    if (const char* e = getenv("DOD3_PHOTOMODE")) s_enabled = strcmp(e, "0") != 0;
    if (!s_enabled) return;
    if (const char* e = getenv("DOD3_PHOTOMODE_OVERLAY")) s_overlay = strcmp(e, "0") != 0;
    if (const char* e = getenv("DOD3_PHOTOMODE_AUTO_FREEZE")) s_auto_freeze = strcmp(e, "0") != 0;
    for (int b = 0; b < kBinds; b++) {
        const char* e = getenv(kBindName[b]);
        s_nkeys[b] = dod3_kbm_keys(e && *e ? e : kBindDefaults[b], s_keys[b], 4);
    }
}

}  // namespace

void dod3_photomode_install()
{
    read_config();
    dod3photo::pose_init();
    dod3photo::face_init();
    publish_status();
    if (!s_enabled) return;
    auto bind_str = [](int b) {
        const char* e = getenv(kBindName[b]);
        return e && *e ? e : kBindDefaults[b];
    };
    fprintf(stderr, "[photomode] %s toggles Photomode, %s toggles panel (%s turns it off)\n",
            bind_str(kToggle), bind_str(kMenu), "DOD3_PHOTOMODE=0");
}

bool dod3_photomode_enabled() { return s_enabled; }
bool dod3_photomode_active() { return s_enabled && s_active.load(std::memory_order_relaxed); }

bool dod3_photomode_status(Dod3PhotomodeStatus* out)
{
    if (!s_enabled || !out) return false;
    std::lock_guard<std::mutex> lk(s_status_mu);
    *out = s_status;
    return true;
}

void dod3_photomode_set_panel_open(bool open)
{
    std::lock_guard<std::mutex> lk(s_panel_cmd_mu);
    s_has_panel_cmd = true;
    s_req_panel_open = open;
}

void dod3_photomode_on_camera_acquired()
{
    if (!s_enabled) return;
    s_panel_open.store(s_overlay, std::memory_order_relaxed);
    s_active.store(true, std::memory_order_relaxed);
    if (s_auto_freeze) dod3_freecam_set_frozen(true);
    dod3_freecam_set_cursor_unlocked(s_overlay);
    dod3photo::pose_on_enter();
    dod3photo::face_on_enter();
    publish_status();
    fprintf(stderr, "[photomode] on\n");
}

void dod3_photomode_on_pawn_changed(uint32_t new_pawn)
{
    if (!s_enabled) return;
    dod3photo::pose_on_pawn_changed(new_pawn);
}

void dod3_photomode_on_player_control()
{
    if (!s_enabled) return;
    dod3photo::pose_on_player_control();
}

void dod3_photomode_exit_to_freecam()
{
    exit_photomode(false);
}

void dod3_photomode_tick(bool focused)
{
    if (!s_enabled) return;

    /* Apply pending panel open/close command from the UI thread. */
    bool has_panel_cmd = false, req_panel = false;
    {
        std::lock_guard<std::mutex> lk(s_panel_cmd_mu);
        has_panel_cmd = s_has_panel_cmd;
        req_panel = s_req_panel_open;
        s_has_panel_cmd = false;
    }
    if (has_panel_cmd && s_active.load(std::memory_order_relaxed)) {
        s_panel_open.store(req_panel, std::memory_order_relaxed);
        dod3_freecam_set_cursor_unlocked(req_panel);
    }

    const uint16_t buttons = dod3_freecam_pad_buttons();
    const bool combo = (buttons & (kPadL1 | kPadRight)) == (kPadL1 | kPadRight);
    const bool combo_edge = combo && !s_combo_last;
    s_combo_last = combo;

    const bool tri = (buttons & kPadTriangle) != 0;
    const bool tri_edge = tri && !s_tri_last;
    s_tri_last = tri;

    if ((focused && edge(kToggle, focused)) || combo_edge) {
        if (s_active.load(std::memory_order_relaxed)) {
            exit_photomode(true);
        } else {
            dod3_freecam_request_photomode(true);
        }
    }

    if (!s_active.load(std::memory_order_relaxed)) {
        /* Drain menu key edge so it doesn't fire immediately on entry. */
        edge(kMenu, focused);
        return;
    }

    if ((focused && edge(kMenu, focused)) || tri_edge) {
        const bool open = !s_panel_open.load(std::memory_order_relaxed);
        s_panel_open.store(open, std::memory_order_relaxed);
        dod3_freecam_set_cursor_unlocked(open);
        fprintf(stderr, "[photomode] panel %s\n", open ? "open" : "closed");
    }

    dod3photo::pose_tick();
    dod3photo::face_tick();
    Dod3FreeCamState cam{};
    if (dod3_freecam_get_state(&cam) && cam.pawn_distance > 0.0f) {
        dod3photo::postfx_tick_autofocus(cam.pawn_distance);
    }
    publish_status();
}
