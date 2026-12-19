#include "os/android/touchpad/touchpad_bridge.h"

#include "imgui.h"
#include "lang.h"
#include "os/android/gpu_drivers.h"
#include "ui/ini.h"
#include "ui/look.h"
#include "ui/photomode_ui.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <stdlib.h>
#include <string>
#include <utility>
#include <vector>

extern "C" const char* dod3_linux_data_dir(void);
extern "C" volatile int g_rsx_display_reload;
extern "C" void rsx_upscale_reload(void);   /* rsx_draw_engine.c */
extern "C" void rsx_dynres_reload(void);    /* rsx_dynres.c */
const char* dod3_settings_path_now();       /* main.cpp: the dod3.ini the game reads */
void dod3_fps_reload();
extern "C" void dod3_quit_to_menu();        /* main.cpp */

namespace {

std::atomic<int> g_tp_paused{ 0 };
std::atomic<bool> g_layout_editor{ false };
int g_layout_sel = -1;   /* the control the launcher's editor has selected */

/* The pad's text for the in-game layer (overlay.cpp): filled while the pad
 * draws a frame, drawn by ImGui over the pad's shapes just after. */
struct PadTextItem {
    float x, cy, size;
    uint32_t col;
    int align;   /* 0 left, 1 centre, 2 right */
    char text[96];
};
PadTextItem g_pad_text[96];
int g_pad_text_n = 0;
std::atomic<int> g_pad_text_ready{ 0 };

/* What the drawer sets, in dod3.ini: the choice is the file's at the next
 * start too (main.cpp reads it into the environment). A NULL value comments
 * the key out, as an unset one is. */
void save_key(const char* key, const char* value)
{
    const char* path = dod3_settings_path_now();
    if (!path || !*path) return;
    dod3::ini_write(std::filesystem::u8path(path),
                    { std::make_pair(std::string(key), value && *value ? value : nullptr) });
}

void apply_hdr_env(const char* key, const char* val)
{
    if (val && *val) setenv(key, val, 1);
    else unsetenv(key);
    g_rsx_display_reload = 1;
    save_key(key, val);
}

ImFont* pick_font(const dod3setup::look::Kit* k, int font_id)
{
    if (!k) return nullptr;
    switch (font_id) {
    case TP_FONT_MEDIUM: return k->F.medium;
    case TP_FONT_SEMIBOLD: return k->F.semibold;
    default: return k->F.regular;
    }
}

}  // namespace

extern "C" {

const char* tp_tr(const char* en) { return dod3::tr(en ? en : ""); }

int tp_bridge_sgsr2_supported(void) { return dod3drivers::sgsr2_supported() ? 1 : 0; }

int tp_bridge_photo_panel_rect(float* x0, float* y0, float* x1, float* y1)
{
    return dod3_photomode_ui_panel_rect(x0, y0, x1, y1) ? 1 : 0;
}

void tp_pad_text_clear(void) { g_pad_text_n = 0; }

void tp_pad_text_add(float x, float cy, float char_h, uint32_t rgba, int align, const char* text)
{
    if (!text || !*text || g_pad_text_n >= (int)(sizeof g_pad_text / sizeof g_pad_text[0])) return;
    PadTextItem& it = g_pad_text[g_pad_text_n++];
    it.x = x;
    it.cy = cy;
    it.size = char_h;
    it.col = rgba;
    it.align = align;
    snprintf(it.text, sizeof it.text, "%s", text);
}

int tp_pad_text_count(void) { return g_pad_text_n; }

void tp_pad_text_layer_set(int on) { g_pad_text_ready.store(on ? 1 : 0, std::memory_order_release); }

int tp_pad_text_layer_ready(void) { return g_pad_text_ready.load(std::memory_order_acquire); }

void tp_pad_text_draw(void* fonts_ptr, float w, float h)
{
    (void)w;
    (void)h;
    auto* fonts = static_cast<dod3setup::look::Fonts*>(fonts_ptr);
    if (!fonts || !fonts->semibold) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    for (int i = 0; i < g_pad_text_n; i++) {
        const PadTextItem& it = g_pad_text[i];
        const float size = it.size * 1.25f;
        const ImVec2 ts = fonts->semibold->CalcTextSizeA(size, FLT_MAX, 0.0f, it.text);
        float x = it.x;
        if (it.align == 1) x -= ts.x * 0.5f;
        else if (it.align == 2) x -= ts.x;
        const float y = it.cy - ts.y * 0.5f;
        dl->AddText(fonts->semibold, size, ImVec2(x, y), it.col, it.text);
    }
}

const char* tp_bridge_cfg_path(void)
{
    static std::string s_path;
    if (s_path.empty()) {
        const char* dir = dod3_linux_data_dir();
        if (dir && *dir) {
            s_path = std::string(dir) + "/touchpad.cfg";
        } else {
            return "/data/data/io.github.soyjxck.dod3recomp/files/touchpad.cfg";
        }
    }
    return s_path.c_str();
}

void tp_bridge_apply_res(const char* val)
{
    if (!val) return;
    setenv("RSX_SCALE", val, 1);
    g_rsx_display_reload = 1;
    save_key("RSX_SCALE", val);
}

void tp_bridge_apply_vsync(const char* val)
{
    if (!val) return;
    setenv("RSX_VSYNC", val, 1);
    g_rsx_display_reload = 1;
    save_key("RSX_VSYNC", val);
}

void tp_bridge_apply_upscale(const char* val)
{
    if (val && *val) setenv("RSX_UPSCALE", val, 1);
    else unsetenv("RSX_UPSCALE");
    rsx_upscale_reload();   /* read once, so the mode and its default fraction again */
    g_rsx_display_reload = 1;
    save_key("RSX_UPSCALE", val);
}

void tp_bridge_apply_upq(const char* frac)
{
    if (!frac || !*frac) return;
    setenv("RSX_UPSCALE_QUALITY", frac, 1);
    rsx_upscale_reload();
    g_rsx_display_reload = 1;
    save_key("RSX_UPSCALE_QUALITY", frac);
}

void tp_bridge_apply_sharpness(const char* frac)
{
    if (!frac || !*frac) return;
    setenv("RSX_UPSCALE_SHARPNESS", frac, 1);
    rsx_upscale_reload();   /* the sharpening is read once too */
    g_rsx_display_reload = 1;
    save_key("RSX_UPSCALE_SHARPNESS", frac);
}

void tp_bridge_quit_to_menu(void) { dod3_quit_to_menu(); }

void tp_bridge_apply_dynres(int on)
{
    if (on) setenv("RSX_DYNRES", "1", 1);
    else unsetenv("RSX_DYNRES");
    rsx_dynres_reload();
    g_rsx_display_reload = 1;
    save_key("RSX_DYNRES", on ? "1" : NULL);
}

void tp_bridge_apply_fps(const char* val)
{
    if (!val) return;
    setenv("DOD3_FPS", val, 1);
    dod3_fps_reload();
    save_key("DOD3_FPS", val);
}

void tp_bridge_apply_hdr(int on) { apply_hdr_env("RSX_HDR", on ? "1" : NULL); }

void tp_bridge_apply_hdr_white(const char* val) { apply_hdr_env("RSX_HDR_WHITE", val); }

void tp_bridge_apply_hdr_peak(const char* val) { apply_hdr_env("RSX_HDR_PEAK", val); }

void tp_bridge_apply_hdr_contrast(const char* val) { apply_hdr_env("RSX_HDR_CONTRAST", val); }

void tp_bridge_apply_hdr_saturation(const char* val) { apply_hdr_env("RSX_HDR_SATURATION", val); }

void tp_bridge_apply_hdr_gamma(const char* val) { apply_hdr_env("RSX_HDR_GAMMA", val); }

void tp_bridge_apply_hdr_hue(const char* val) { apply_hdr_env("RSX_HDR_HUE", val); }

void tp_bridge_apply_hdr_highlights(int on) { apply_hdr_env("RSX_HDR_HIGHLIGHTS", on ? NULL : "0"); }

void tp_bridge_set_paused(int paused) { g_tp_paused.store(paused ? 1 : 0, std::memory_order_release); }

int tp_is_paused(void) { return g_tp_paused.load(std::memory_order_acquire); }

float tp_ui_kit_scale(const void* kit)
{
    const auto* k = static_cast<const dod3setup::look::Kit*>(kit);
    if (!k || !k->F.regular || !k->F.medium || !k->F.semibold) return 0.0f;
    return k->s > 0.0f ? k->s : 1.0f;
}

void tp_ui_kit_label(void* kit, int font_id, float sz, uint32_t col, const char* txt)
{
    auto* k = static_cast<dod3setup::look::Kit*>(kit);
    ImFont* f = pick_font(k, font_id);
    if (!k || !f) return;
    k->label(f, sz, col, txt);
}

int tp_ui_kit_toggle(void* kit, const char* id, int val, int enabled)
{
    auto* k = static_cast<dod3setup::look::Kit*>(kit);
    if (!k) return 0;
    return k->toggle(id, val != 0, enabled != 0) ? 1 : 0;
}

int tp_ui_kit_button(void* kit, const char* label, float w_dp, int kind, int enabled, float h_dp)
{
    auto* k = static_cast<dod3setup::look::Kit*>(kit);
    if (!k) return 0;
    return k->button(label, w_dp, static_cast<dod3setup::look::ButtonKind>(kind), enabled != 0, h_dp) ? 1 : 0;
}

TpVec2 tp_ui_kit_text_size(const void* kit, int font_id, float sz, const char* txt, float wrap_w)
{
    const auto* k = static_cast<const dod3setup::look::Kit*>(kit);
    ImFont* f = pick_font(k, font_id);
    if (!k || !f) return { 0.0f, 0.0f };
    const ImVec2 r = k->text_size(f, sz, txt, wrap_w);
    return { r.x, r.y };
}

void tp_ui_dummy(float w, float h) { ImGui::Dummy(ImVec2(w, h)); }

TpVec2 tp_ui_get_cursor_screen_pos(void)
{
    const ImVec2 p = ImGui::GetCursorScreenPos();
    return { p.x, p.y };
}

void tp_ui_set_cursor_screen_pos(float x, float y) { ImGui::SetCursorScreenPos(ImVec2(x, y)); }

TpVec2 tp_ui_get_content_region_avail(void)
{
    const ImVec2 av = ImGui::GetContentRegionAvail();
    return { av.x, av.y };
}

int tp_ui_invisible_button(const char* str_id, float w, float h, int flags)
{
    if (flags == 0) { return dod3setup::look::Kit::hit(str_id, ImVec2(w, h)) ? 1 : 0; }
    return ImGui::InvisibleButton(str_id, ImVec2(w, h), flags) ? 1 : 0;
}

int tp_ui_is_item_hovered(int flags) { return ImGui::IsItemHovered(flags) ? 1 : 0; }

void tp_ui_push_id(const char* str_id) { ImGui::PushID(str_id); }

void tp_ui_pop_id(void) { ImGui::PopID(); }

void tp_ui_begin_disabled(int disabled) { ImGui::BeginDisabled(disabled != 0); }

void tp_ui_end_disabled(void) { ImGui::EndDisabled(); }

void tp_ui_dl_rect_filled(float x0, float y0, float x1, float y1, uint32_t col, float rounding, int flags)
{ ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), col, rounding, flags); }

void tp_ui_dl_text(const void* kit, int font_id, float font_size, float x, float y, uint32_t col, const char* text,
                   float wrap_width)
{
    const auto* k = static_cast<const dod3setup::look::Kit*>(kit);
    ImFont* f = pick_font(k, font_id);
    if (!f || !text) return;
    ImGui::GetWindowDrawList()->AddText(f, font_size, ImVec2(x, y), col, text, nullptr, wrap_width, nullptr);
}

void tp_ui_dl_circle_filled(float cx, float cy, float radius, uint32_t col, int num_segments)
{ ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(cx, cy), radius, col, num_segments); }

void tp_ui_dl_line(float x1, float y1, float x2, float y2, uint32_t col, float thickness)
{ ImGui::GetWindowDrawList()->AddLine(ImVec2(x1, y1), ImVec2(x2, y2), col, thickness); }

void tp_ui_dl_polyline(const TpVec2* points, int num_points, uint32_t col, int flags, float thickness)
{
    if (!points || num_points <= 0 || num_points > 16) return;
    ImVec2 pts[16];
    for (int i = 0; i < num_points; i++) { pts[i] = ImVec2(points[i].x, points[i].y); }
    ImGui::GetWindowDrawList()->AddPolyline(pts, num_points, col, flags, thickness);
}

/* ---- the launcher's on-screen layout editor ------------------------------ */

void tp_layout_editor_open(void)
{
    g_layout_sel = -1;
    g_layout_editor.store(true, std::memory_order_release);
}

int tp_layout_editor_active(void) { return g_layout_editor.load(std::memory_order_acquire) ? 1 : 0; }

void tp_layout_editor_draw(void* kit_ptr)
{
    if (!tp_layout_editor_active()) return;
    auto* k = static_cast<dod3setup::look::Kit*>(kit_ptr);
    if (!k) return;

    ImGuiIO& io = ImGui::GetIO();
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    if (W < 100.0f || H < 100.0f) return;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(W, H));
    ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.035f, 0.040f, 0.055f, 1.0f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoCollapse;

    bool done = false;
    if (ImGui::Begin("##tp_layout_editor", nullptr, flags)) {
        const float m = k->px(40);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) done = true;

        ImGui::SetCursorPos(ImVec2(m, k->px(24)));
        k->label(k->F.semibold, 23.0f, IM_COL32(238, 242, 248, 255), tp_tr("On-Screen Layout"));
        ImGui::SetCursorPos(ImVec2(m, k->px(60)));
        k->label(k->F.regular, 14.0f, IM_COL32(158, 165, 180, 255),
                 tp_tr("Drag a control to move it. Tap one to select it."));

        const float top = k->px(94);
        const float footer_h = k->px(164);
        const float avail_w = W - 2.0f * m;
        const float avail_h = H - top - footer_h;
        if (avail_w > 20.0f && avail_h > 20.0f) {
            const float aspect = W / H;   /* the game's own frame: the pad is placed in it */
            float pw = avail_w, ph = pw / aspect;
            if (ph > avail_h) { ph = avail_h; pw = ph * aspect; }
            const ImVec2 p0(m + (avail_w - pw) * 0.5f, top + (avail_h - ph) * 0.5f);
            const ImVec2 p1(p0.x + pw, p0.y + ph);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p0, p1, IM_COL32(9, 11, 17, 255), k->px(10));
            dl->AddRect(p0, p1, IM_COL32(255, 255, 255, 28), k->px(10), 0, std::max(1.0f, k->px(1)));
            dl->AddLine(ImVec2((p0.x + p1.x) * 0.5f, p0.y), ImVec2((p0.x + p1.x) * 0.5f, p1.y),
                        IM_COL32(255, 255, 255, 12), std::max(1.0f, k->px(1)));

            const float unit = ph / 1200.0f;
            const float gscale = tp_layout_global_scale();
            const int count = tp_layout_count();
            for (int i = 0; i < count; i++) {
                float nx = 0.5f, ny = 0.5f, size = 1.0f, bhw = 0.0f, bhh = 0.0f;
                int vis = 1, shape = 1;
                tp_layout_item(i, &nx, &ny, &size, &vis, &shape, &bhw, &bhh);
                const float cx = p0.x + nx * pw, cy = p0.y + ny * ph;
                const float hw = bhw * size * gscale * unit, hh = bhh * size * gscale * unit;
                const bool sel = i == g_layout_sel;
                const float a = vis ? 1.0f : 0.30f;
                const ImVec2 q0(cx - hw, cy - hh), q1(cx + hw, cy + hh);

                if (sel) {
                    dl->AddRectFilled(q0, q1, IM_COL32(196, 48, 62, (int)(70 * a)), std::min(hw, hh));
                }
                const ImU32 fill = sel ? IM_COL32(202, 58, 72, 225)
                                       : IM_COL32(128, 136, 154, (int)(120 * a));
                const ImU32 line = sel ? IM_COL32(255, 210, 216, 255) : IM_COL32(232, 236, 245, (int)(150 * a));
                if (shape == 0) {
                    dl->AddCircleFilled(ImVec2(cx, cy), hw, fill, 40);
                    dl->AddCircle(ImVec2(cx, cy), hw, line, 40, std::max(1.0f, k->px(1.5f)));
                } else {
                    /* the d-pad and face buttons are rounder than the bars */
                    const float round = std::min(hw, hh) * (i >= 8 ? 0.30f : 0.48f);
                    dl->AddRectFilled(q0, q1, fill, round);
                    dl->AddRect(q0, q1, line, round, 0, std::max(1.0f, k->px(1.5f)));
                }

                const char* name = tp_layout_name(i);
                const ImVec2 ts = k->text_size(k->F.semibold, 10.0f, name);
                const float ty = cy - ts.y * 0.5f;
                dl->PushClipRect(q0, q1, true);
                dl->AddText(k->F.semibold, k->px(10.0f), ImVec2(cx - ts.x * 0.5f, ty),
                            sel ? IM_COL32(255, 255, 255, 255) : IM_COL32(236, 240, 248, (int)(220 * a)), name);
                dl->PopClipRect();

                ImGui::SetCursorScreenPos(ImVec2(q0.x - k->px(4), q0.y - k->px(4)));
                ImGui::PushID(i);
                ImGui::InvisibleButton("##ctl", ImVec2(hw * 2.0f + k->px(8), hh * 2.0f + k->px(8)));
                if (ImGui::IsItemClicked()) g_layout_sel = i;
                if (ImGui::IsItemActive() && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
                    tp_layout_move(i, nx + io.MouseDelta.x / pw, ny + io.MouseDelta.y / ph);
                    tp_layout_save();
                }
                ImGui::PopID();
            }
        }

        /* the selected control, and the actions */
        const float fy = H - k->px(126);
        char sel[96];
        sel[0] = 0;
        if (g_layout_sel >= 0) {
            const char* name = tp_layout_name(g_layout_sel);
            snprintf(sel, sizeof sel, "%s: %s", tp_tr("Selected"), name);
        } else {
            snprintf(sel, sizeof sel, "%s", tp_tr("No control selected"));
        }
        ImGui::SetCursorPos(ImVec2(m, fy - k->px(30)));
        k->label(k->F.medium, 14.0f, IM_COL32(180, 188, 204, 255), sel);

        bool any = g_layout_sel >= 0;
        float bx = m;
        auto action = [&](const char* label, dod3setup::look::ButtonKind kind, bool enabled) {
            ImGui::SetCursorPos(ImVec2(bx, fy));
            const bool hit = k->button(label, 0.0f, kind, enabled, 42.0f);
            bx += k->button_width(label) + k->px(10);
            return hit;
        };
        if (action(tp_tr("SIZE -"), dod3setup::look::ButtonKind::Quiet, any)) {
            tp_layout_bump_size(g_layout_sel, -0.10f);
            tp_layout_save();
        }
        if (action(tp_tr("SIZE +"), dod3setup::look::ButtonKind::Quiet, any)) {
            tp_layout_bump_size(g_layout_sel, 0.10f);
            tp_layout_save();
        }
        if (any) {
            int vis = 1;
            tp_layout_item(g_layout_sel, nullptr, nullptr, nullptr, &vis, nullptr, nullptr, nullptr);
            if (action(vis ? tp_tr("HIDE") : tp_tr("SHOW"), dod3setup::look::ButtonKind::Quiet, true)) {
                tp_layout_set_visible(g_layout_sel, !vis);
                tp_layout_save();
            }
        } else {
            action(tp_tr("HIDE/SHOW"), dod3setup::look::ButtonKind::Quiet, false);
        }
        if (action(tp_tr("RESET"), dod3setup::look::ButtonKind::Danger, true)) {
            tp_layout_reset();
            tp_layout_save();
            g_layout_sel = -1;
        }
        if (action(tp_tr("DONE"), dod3setup::look::ButtonKind::Main, true)) done = true;
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);

    if (done) g_layout_editor.store(false, std::memory_order_release);
}

}  // extern "C"
