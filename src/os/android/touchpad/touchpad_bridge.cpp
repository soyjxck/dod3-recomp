#include "os/android/touchpad/touchpad_bridge.h"

#include "imgui.h"
#include "lang.h"
#include "ui/look.h"

#include <atomic>
#include <stdlib.h>
#include <string>

extern "C" const char* dod3_linux_data_dir(void);
extern "C" volatile int g_rsx_display_reload;
void dod3_fps_reload();

namespace {

std::atomic<int> g_tp_paused{ 0 };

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
}

void tp_bridge_apply_vsync(const char* val)
{
    if (!val) return;
    setenv("RSX_VSYNC", val, 1);
    g_rsx_display_reload = 1;
}

void tp_bridge_apply_fps(const char* val)
{
    if (!val) return;
    setenv("DOD3_FPS", val, 1);
    dod3_fps_reload();
}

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

}  // extern "C"
