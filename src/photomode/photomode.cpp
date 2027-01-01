/*
 * The photo mode (F6): its switch, its panel's state, and the parts' comings
 * and goings.
 *
 * The photo mode is the free camera (src/input/freecam.cpp) with a panel. F6
 * asks the free camera for the view in the photo mode's name; the free camera
 * decides, and calls dod3_photomode_on_camera_acquired when it has the view
 * and dod3_photomode_exit when the photo mode ends -- F6 again, F5 (the plain
 * free camera goes on from where it is), a new level, a load. Everything here
 * runs on the game thread, from the free camera's tick; the panel (the
 * in-game layer's thread) only reads copies and leaves requests.
 *
 * The panel is drawn by the in-game layer (src/ui/overlay.cpp) on every
 * platform, and works with the mouse (Windows, macOS, Linux) and with the
 * pad (everywhere: src/ui/photomode_ui.cpp). Where the layer is not running
 * (it failed, or DOD3_VULKAN_LAYER=0 keeps only the shader bar) F6 says so
 * in the log and does nothing: a photo mode that froze the world with no
 * panel to show would leave the player stuck. F5's free camera works on
 * every renderer.
 *
 *   DOD3_PHOTOMODE=0              no photo mode
 *   DOD3_PHOTOMODE_KEY=F6         on and off
 *   DOD3_PHOTOMODE_MENU_KEY=Tab   the panel shown and hidden (Triangle on the pad)
 *   DOD3_PHOTOMODE_AUTO_FREEZE=0  the world is not held still when it starts
 *   DOD3_PHOTOMODE_LOGO=<file>    a PNG of the player's to lay over the picture,
 *                                 beside dod3.ini or a full path
 *   DOD3_PHOTOMODE_TEST_FILE=<path>  commands for scripted tests (below)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include "cpu/eboot.h"
#include "input/freecam.h"
#include "input/kbm.h"
#include "photomode/internal.h"
#include "photomode/photomode.h"
#include "ui/overlay.h"
#include "util.h"

const char* dod3_settings_path();   /* main.cpp: the dod3.ini read at boot (UTF-8) */
std::string dod3_release_file(const char* rel);   /* main.cpp: a file the release brings, only read */

namespace {

constexpr uint16_t kPadTriangle = 0x1000;

enum Bind { kToggle, kMenu, kKeyCount };
const char* const kBindName[kKeyCount] = { "DOD3_PHOTOMODE_KEY", "DOD3_PHOTOMODE_MENU_KEY" };
const char* const kBindDefault[kKeyCount] = { "F6", "Tab" };

bool s_enabled = true;
bool s_auto_freeze = true;
std::string s_logo_path;
/* The logo when dod3.ini names none: a placeholder that says how to replace it,
 * beside dod3.ini. An update never writes over it (src/install/update.cpp). */
constexpr const char* kLogoDefault = "photomode_logo.png";
/* With none there, the one the release brings (main.cpp dod3_release_file):
 * where dod3.ini is elsewhere (macOS, Linux's ~/.local/share), or where a new
 * version is copied over the old folder (a console's, named so that a
 * player's own photomode_logo.png there is not written over). */
#ifdef PS3RECOMP_HOST_CONSOLE
constexpr const char* kLogoRelease = "photomode_logo.default.png";
#else
constexpr const char* kLogoRelease = "photomode_logo.png";
#endif
const char* s_test_file;

std::atomic<bool> s_active{ false };
std::atomic<bool> s_panel_open{ false };

int s_keys[kKeyCount][4];
int s_nkeys[kKeyCount];
bool s_held[kKeyCount];
bool s_said_no_layer = false;
std::atomic<bool> s_menu_start{ false };   /* the Select menu's Photo Mode, chosen */

std::mutex s_status_mu;
Dod3PhotomodeStatus s_status{};

std::mutex s_panel_cmd_mu;
bool s_has_panel_cmd = false;
bool s_req_panel_open = false;

bool edge(int b)
{
    const bool now = dod3_freecam_keys_down(s_keys[b], s_nkeys[b]);
    const bool was = s_held[b];
    s_held[b] = now;
    return now && !was;
}

void publish_status()
{
    bool postfx_off = false;
#ifdef DOD3_FN_UBER_CREATE_PROXY
    if (dod3photo::readable(DOD3_A_SYSTEM_SETTINGS_DATA + 0x03Cu, 4))
        postfx_off = vm_read32(DOD3_A_SYSTEM_SETTINGS_DATA + 0x03Cu) == 0;
#endif
    Dod3FreeCamState cam{};
    dod3_freecam_get_state(&cam);
    std::lock_guard<std::mutex> lk(s_status_mu);
    s_status.active = s_active.load();
    s_status.panel_open = s_status.active && s_panel_open.load();
#ifdef DOD3_FN_UBER_CREATE_PROXY
    s_status.postfx_supported = true;
#else
    s_status.postfx_supported = false;
#endif
    s_status.postfx_globally_disabled = postfx_off;
    s_status.cam = cam;
}

void set_panel(bool open)
{
    s_panel_open.store(open);
    dod3_freecam_set_cursor_free(open);
}

/* DOD3_PHOTOMODE_TEST_FILE: a command a line, run once each time the file
 * changes -- "panel 0|1", "preset N", "pose N" (the catalog's Nth), "face N",
 * "logo N" (a placement preset), "dof N", "bloom N", "player 0|1", "freeze 0|1",
 * "look DX DY" (a turn, as a right-button drag of so many pixels),
 * "tab NAME" (the panel's tab, for pictures). */
void run_test_commands()
{
    static uint64_t next;
    static std::string last;
    if (!s_test_file) return;
    const uint64_t now = dod3_now_us();
    if (now < next) return;
    next = now + 50000;
    std::string text;
    if (FILE* f = fopen(s_test_file, "r")) {
        char buf[512];
        const size_t n = fread(buf, 1, sizeof buf - 1, f);
        buf[n] = 0;
        fclose(f);
        text = buf;
    }
    if (text == last) return;
    last = text;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        char word[32] = {}, arg[64] = {}, arg2[64] = {};
        if (sscanf(text.substr(at, end - at).c_str(), "%31s %63s %63s", word, arg, arg2) >= 1) {
            const int n = atoi(arg);
            if (!strcmp(word, "panel"))
                set_panel(n != 0);
            else if (!strcmp(word, "look"))
                dod3_freecam_add_drag_look((float)atof(arg), (float)atof(arg2));
            else if (!strcmp(word, "preset"))
                dod3_photomode_apply_preset(n);
            else if (!strcmp(word, "pose"))
                dod3_photomode_pose_select(n);
            else if (!strcmp(word, "face"))
                dod3_photomode_face_apply_preset(n);
            else if (!strcmp(word, "logo"))
                dod3_photomode_apply_logo_preset(n);
            else if (!strcmp(word, "player"))
                dod3_freecam_set_player_control(n != 0);
            else if (!strcmp(word, "freeze"))
                dod3_freecam_set_frozen(n != 0);
            else if (!strcmp(word, "tab"))
                dod3photo::test_tab(arg);
            else if (!strcmp(word, "dof") || !strcmp(word, "bloom")) {
                Dod3PhotoPostFx p;
                dod3_photomode_get_postfx(&p);
                (word[0] == 'd' ? p.dof_mode : p.bloom_mode) = n;
                dod3_photomode_set_postfx(p);
            }
            fprintf(stderr, "[photomode] test: %s %s\n", word, arg);
        }
        at = end + 1;
    }
}

}  // namespace

namespace dod3photo {

std::mutex s_tab_mu;
std::string s_tab;

void test_tab(const char* name)
{
    std::lock_guard<std::mutex> lk(s_tab_mu);
    s_tab = name;
}

bool take_test_tab(char* out, size_t n)
{
    std::lock_guard<std::mutex> lk(s_tab_mu);
    if (s_tab.empty() || !n) return false;
    snprintf(out, n, "%s", s_tab.c_str());
    s_tab.clear();
    return true;
}

}  // namespace dod3photo

void dod3_photomode_install()
{
    s_enabled = !getenv("DOD3_PHOTOMODE") || strcmp(getenv("DOD3_PHOTOMODE"), "0") != 0;
    /* on every platform: where the in-game layer is not drawing the panel,
     * F6 says so when it is pressed (dod3_overlay_live) */
    if (!s_enabled) return;
    if (const char* e = getenv("DOD3_PHOTOMODE_AUTO_FREEZE")) s_auto_freeze = strcmp(e, "0") != 0;
    for (int b = 0; b < kKeyCount; b++) {
        const char* e = getenv(kBindName[b]);
        s_nkeys[b] = dod3_kbm_keys(e && *e ? e : kBindDefault[b], s_keys[b], 4);
    }
    {   /* the player's own file, or the placeholder that comes with the game (src/res/photomode_logo.png) */
        std::filesystem::path p = dod3::env_path("DOD3_PHOTOMODE_LOGO");
        const bool named = !p.empty();
        if (!named) p = std::filesystem::u8path(kLogoDefault);
        if (p.is_relative()) {
            const char* ini = dod3_settings_path();
            if (ini && *ini) p = std::filesystem::u8path(ini).parent_path() / p;
        }
        std::error_code ec;
        if (!named && !std::filesystem::exists(p, ec)) {   /* none beside dod3.ini: the release's own */
            const std::filesystem::path r = std::filesystem::u8path(dod3_release_file(kLogoRelease));
            if (std::filesystem::exists(r, ec)) p = r;
        }
        s_logo_path = dod3::utf8(p);
    }
    s_test_file = getenv("DOD3_PHOTOMODE_TEST_FILE");
    if (s_test_file && !*s_test_file) s_test_file = nullptr;
    dod3photo::pose_init();
    dod3photo::face_init();
    publish_status();
    const char* key = getenv(kBindName[kToggle]);
    fprintf(stderr, "[photomode] %s for the photo mode (DOD3_PHOTOMODE=0 leaves it out)\n", key && *key ? key : "F6");
}

bool dod3_photomode_enabled() { return s_enabled; }
bool dod3_photomode_active() { return s_enabled && s_active.load(std::memory_order_relaxed); }
bool dod3_photomode_available() { return s_enabled && !s_active.load() && dod3_overlay_live(); }

void dod3_photomode_start_from_menu()
{
    s_menu_start.store(true);
    fprintf(stderr, "[photomode] chosen on the Select menu: on with the next frame of play\n");
}

bool dod3_photomode_panel_shown()
{
    return s_enabled && s_active.load(std::memory_order_relaxed) && s_panel_open.load(std::memory_order_relaxed);
}
const std::string& dod3_photomode_logo_path() { return s_logo_path; }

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

bool dod3_photomode_owns_key(int key)
{
    if (!dod3_photomode_active()) return false;
    for (int b = 0; b < kKeyCount; b++)
        for (int i = 0; i < s_nkeys[b]; i++)
            if (s_keys[b][i] == key) return true;
    return false;
}

void dod3_photomode_on_camera_acquired()
{
    if (!s_enabled) return;
    s_active.store(true);
    set_panel(true);
    if (s_auto_freeze) dod3_freecam_set_frozen(true);
    dod3photo::pose_on_enter();
    dod3photo::face_on_enter();
    publish_status();
    fprintf(stderr, "[photomode] on\n");
}

void dod3_photomode_on_pawn_changed(uint32_t new_pawn)
{
    if (s_enabled) dod3photo::pose_on_pawn_changed(new_pawn);
}

void dod3_photomode_on_player_control()
{
    if (s_enabled) dod3photo::pose_on_player_control();
}

void dod3_photomode_exit(bool release, bool level_gone)
{
    if (!s_active.load()) return;
    dod3photo::pose_on_exit(level_gone);
    dod3photo::face_on_exit(level_gone);
    dod3photo::postfx_on_exit();
    {
        std::lock_guard<std::mutex> lk(s_panel_cmd_mu);
        s_has_panel_cmd = false;
    }
    s_panel_open.store(false);
    s_active.store(false);
    publish_status();
    fprintf(stderr, "[photomode] off%s\n", release ? "" : ": the free camera flies on");
}

void dod3_photomode_tick(bool focused, uint16_t pad_pressed)
{
    if (!s_enabled) return;
    run_test_commands();

    bool has_cmd = false, req_open = false;
    {
        std::lock_guard<std::mutex> lk(s_panel_cmd_mu);
        has_cmd = s_has_panel_cmd;
        req_open = s_req_panel_open;
        s_has_panel_cmd = false;
    }
    if (has_cmd && s_active.load()) set_panel(req_open);

    /* the Select menu's entry (it only ever starts the photo mode), F6, the
     * pad's Select then Triangle */
    const bool from_menu = s_menu_start.exchange(false) && !s_active.load();
    const bool from_pad = dod3_freecam_take_pad_photo_toggle();
    if (edge(kToggle) || from_pad || from_menu) {
        if (s_active.load()) {
            dod3_freecam_request_photomode(false);
            return;   /* the exit chord's Triangle must not toggle the panel too */
        } else if (!dod3_overlay_live()) {
            if (!s_said_no_layer)
                fprintf(stderr, "[photomode] no in-game layer to draw its panel on (it failed, or "
                                "DOD3_VULKAN_LAYER=0): no photo mode; F5 flies\n");
            s_said_no_layer = true;
        } else {
            dod3_freecam_request_photomode(true);
        }
    }
    if (!s_active.load()) {
        edge(kMenu);   /* no press waits for the next time */
        return;
    }
    if (edge(kMenu) || (pad_pressed & kPadTriangle)) {
        set_panel(!s_panel_open.load());
        fprintf(stderr, "[photomode] panel %s\n", s_panel_open.load() ? "shown" : "hidden");
    }
    dod3photo::pose_tick();
    dod3photo::face_tick();
    Dod3FreeCamState cam{};
    if (dod3_freecam_get_state(&cam) && cam.pawn_distance > 0.0f) dod3photo::postfx_tick_autofocus(cam.pawn_distance);
    publish_status();
}
