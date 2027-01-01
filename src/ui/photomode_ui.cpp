/* The photo mode's panel, its framing guides and the player's logo, drawn by
 * the in-game layer on every platform (ui/photomode_ui.h, ui/overlay.cpp).
 *
 * The pad works the panel while it shows, as ImGui's gamepad navigation: the
 * D-pad moves, Cross chooses (on a slider: Cross, then left and right, then
 * Cross or Circle), Circle goes back, L1 and R1 change the tab. The sticks,
 * L2, R2 and Square stay the camera's, Triangle hides the panel
 * (src/input/freecam.cpp keeps the panel's buttons from the camera and the
 * game). */
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/photomode_ui.h"

#ifdef DOD3_PHOTOMODE_PANEL
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#endif
#include "input/freecam.h"
#include "photomode/internal.h"   /* dod3photo::take_test_tab */
#include "photomode/photomode.h"
#include "rsx_draw_engine.h"
#include "ui/look.h"
#include "util.h"

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include "rsx_metal_backend.h"   /* rsx_metal_backend_cursor */
#include <strings.h>                /* strcasecmp */
#else
#include <strings.h>                /* strcasecmp */
/* ps3recomp/libs/video/rsx_vulkan_engine.h: the SDL window's free cursor
 * (Linux, Android); none on a console */
extern "C" int rsx_vulkan_engine_cursor(float* x, float* y, unsigned* buttons);
#endif
#include <atomic>
#include <cstring>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace dod3setup {
bool png_rgba(const std::vector<uint8_t>& file, std::vector<uint8_t>* rgba, int* w, int* h);   /* ui/png.cpp */
}

namespace {

using namespace dod3setup::look;

/* Per-frame cached Photomode snapshot */
Dod3PhotomodeStatus g_pm{};
Dod3PhotoPostFx g_pfx{};
bool g_show_panel = false;
bool g_show_letterbox = false;
bool g_show_grid = false;
bool g_show_logo = false;

/* The panel's place on the frame, in its pixels: written by the draw, read by
 * the on-screen pad's thread (touchpad.c) to let a touch on the panel work
 * the panel. */
std::atomic<float> g_panel_x0{ 0.0f }, g_panel_y0{ 0.0f }, g_panel_x1{ 0.0f }, g_panel_y1{ 0.0f };
std::atomic<bool> g_panel_valid{ false };

/* Photomode panel cursor & RMB drag state */
bool g_prev_interactive = false;
bool g_rmb_dragging = false;
bool g_prev_rmb = false;
float g_rmb_last_x = 0.0f, g_rmb_last_y = 0.0f;

/* The pad on the panel (begin_frame, then the panel's draw; the layer's thread) */
constexpr uint16_t kPadUp = 0x0010, kPadRight = 0x0020, kPadDown = 0x0040, kPadLeft = 0x0080, kPadL1 = 0x0400,
                   kPadR1 = 0x0800, kPadCircle = 0x2000, kPadCross = 0x4000;   /* freecam.cpp's masks */
uint16_t g_pad_prev = 0;
bool g_pad_focus = false;      /* a pad press: the panel takes the focus, for ImGui's navigation */
bool g_panel_focused = false;  /* the panel (or a pop-up of it) had the focus at the last draw */
std::vector<const char*> g_tabs;   /* the tabs, in order, as the last draw had them */
const char* g_tab_now = nullptr;   /* the one shown */
const char* g_tab_want = nullptr;  /* L1 or R1: the one to show at the next draw */
bool g_draw_cursor = false;        /* ImGui draws the cursor: the window hides its own (Linux) */

/* Photomode Logo texture (lazy-loaded on first use) */
ImTextureData* g_logo_tex = nullptr;
int g_logo_w = 0, g_logo_h = 0;
bool g_logo_tried = false;

/* Photomode Pose catalog cache (render thread) */
Dod3PoseCatalog g_pose_catalog{};
int g_pose_set_filter = -1; /* -1 = All AnimSets */

void draw_letterbox(ImDrawList* dl, float W, float H, int mode)
{
    float target = 0.0f;
    switch (mode) {
    case 1: target = 2.35f; break;
    case 2: target = 1.85f; break;
    case 3: target = 1.0f; break;
    case 4: target = 0.8f; break;
    default: return;
    }
    const float cur = W / std::max(1.0f, H);
    if (target > cur + 0.005f) {
        const float bar_h = 0.5f * (H - W / target);
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, bar_h), IM_COL32(0, 0, 0, 255));
        dl->AddRectFilled(ImVec2(0, H - bar_h), ImVec2(W, H), IM_COL32(0, 0, 0, 255));
    } else if (target < cur - 0.005f) {
        const float bar_w = 0.5f * (W - H * target);
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(bar_w, H), IM_COL32(0, 0, 0, 255));
        dl->AddRectFilled(ImVec2(W - bar_w, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 255));
    }
}

void draw_composition_grid(ImDrawList* dl, float W, float H, int mode)
{
    if (mode <= 0) return;
    const ImU32 dark = IM_COL32(0, 0, 0, 56);
    const ImU32 light = IM_COL32(255, 255, 255, 76);
    auto line_shadowed = [&](ImVec2 a, ImVec2 b) {
        dl->AddLine(a + ImVec2(1.0f, 1.0f), b + ImVec2(1.0f, 1.0f), dark, 1.0f);
        dl->AddLine(a, b, light, 1.0f);
    };
    if (mode == 1 || mode == 2) {
        const float f1 = (mode == 1) ? (1.0f / 3.0f) : 0.381966f;
        const float f2 = 1.0f - f1;
        line_shadowed(ImVec2(W * f1, 0), ImVec2(W * f1, H));
        line_shadowed(ImVec2(W * f2, 0), ImVec2(W * f2, H));
        line_shadowed(ImVec2(0, H * f1), ImVec2(W, H * f1));
        line_shadowed(ImVec2(0, H * f2), ImVec2(W, H * f2));
    } else if (mode == 3) {
        const float cx = W * 0.5f, cy = H * 0.5f, arm = std::min(W, H) * 0.028f;
        line_shadowed(ImVec2(cx - arm, cy), ImVec2(cx + arm, cy));
        line_shadowed(ImVec2(cx, cy - arm), ImVec2(cx, cy + arm));
        dl->AddCircle(ImVec2(cx, cy), arm * 0.45f, light, 24, 1.0f);
    }
}

/* The player's logo: the PNG that DOD3_PHOTOMODE_LOGO names, read the first
 * time it is needed. None is built into the program. */
bool ensure_logo_texture()
{
    if (g_logo_tex) return true;
    if (g_logo_tried) return false;
    g_logo_tried = true;
    const std::string& path = dod3_photomode_logo_path();
    if (path.empty()) return false;
    std::vector<uint8_t> png;
    if (FILE* f = dod3::open_file(std::filesystem::u8path(path), "rb")) {
        uint8_t buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0 && png.size() < (64u << 20)) png.insert(png.end(), buf, buf + n);
        fclose(f);
    }
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (png.empty() || !dod3setup::png_rgba(png, &rgba, &w, &h) || w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        fprintf(stderr, "[photomode] the logo %s could not be read as a PNG (up to 4096x4096)\n", path.c_str());
        return false;
    }
    g_logo_tex = art_texture(rgba, w, h);
    g_logo_w = w;
    g_logo_h = h;
    return g_logo_tex != nullptr;
}

void draw_logo(ImDrawList* dl, float W, float H, const Dod3PhotoPostFx& pfx)
{
    if (!pfx.logo_enabled || !ensure_logo_texture() || g_logo_w <= 0 || g_logo_h <= 0) return;
    const float ref_w = std::min(W, H * (16.0f / 9.0f));
    const float draw_w = ref_w * 0.40f * std::clamp(pfx.logo_scale, 0.05f, 4.0f);
    const float draw_h = draw_w * ((float)g_logo_h / (float)g_logo_w);
    const float hw = draw_w * 0.5f;
    const float hh = draw_h * 0.5f;
    const float cx = pfx.logo_x * W;
    const float cy = pfx.logo_y * H;
    const float rad = pfx.logo_rotation * (3.14159265358979323846f / 180.0f);
    const float cs = std::cos(rad);
    const float sn = std::sin(rad);
    auto rot = [&](float dx, float dy) { return ImVec2(cx + dx * cs - dy * sn, cy + dx * sn + dy * cs); };
    const ImVec2 p1 = rot(-hw, -hh);
    const ImVec2 p2 = rot(hw, -hh);
    const ImVec2 p3 = rot(hw, hh);
    const ImVec2 p4 = rot(-hw, hh);
    const ImU32 col = alpha(IM_COL32_WHITE, std::clamp(pfx.logo_opacity, 0.0f, 1.0f));
    dl->AddImageQuad(g_logo_tex->GetTexRef(), p1, p2, p3, p4, ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1),
                     col);
}

bool logo_ready() { return ensure_logo_texture(); }

/* DOD3_PHOTOMODE_TEST_FILE's "tab NAME": that tab is selected for one frame. */
char g_test_tab[32];
ImGuiTabItemFlags tab_flags(const char* name)
{
#ifdef _WIN32
    return g_test_tab[0] && !_stricmp(g_test_tab, name) ? ImGuiTabItemFlags_SetSelected : 0;
#else
    return g_test_tab[0] && !strcasecmp(g_test_tab, name) ? ImGuiTabItemFlags_SetSelected : 0;
#endif
}

/* BeginTabItem, with the tab L1 or R1 asked for, and the tabs counted for them. */
bool tab_item(const char* name)
{
    g_tabs.push_back(name);
    ImGuiTabItemFlags f = tab_flags(name);
    if (g_tab_want && !strcmp(g_tab_want, name)) f |= ImGuiTabItemFlags_SetSelected;
    if (!ImGui::BeginTabItem(name, nullptr, f)) return false;
    g_tab_now = name;
    return true;
}

void draw_photomode_controls(const Fonts& fonts, float s)
{
    auto px = [s](float v) { return v * s; };

    ImGui::Spacing();
    ImGui::Separator();

    ImGui::PushFont(fonts.semibold, px(11.0f));
    ImGui::TextColored(ImVec4(0.68f, 0.66f, 0.70f, 1.0f), "CONTROLS");
    ImGui::PopFont();

    ImGui::PushFont(fonts.regular, px(11.5f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.68f, 0.66f, 0.72f, 1.0f));
#if defined(PS3RECOMP_HOST_CONSOLE) || defined(__ANDROID__)
    const bool pad_first = true;   /* no keyboard here */
#else
    const bool pad_first = false;
#endif
    if (pad_first) {
        ImGui::TextWrapped("Panel: D-Pad, Cross, Circle   Tabs: L1/R1");
        ImGui::TextWrapped("Move: Left Stick   Look: Right Stick   Up/Down: R2/L2");
        ImGui::TextWrapped("Triangle Panel  \xC2\xB7  Square Freeze");
    } else {
        ImGui::TextWrapped("Move: WASD, E/Q   Look: Mouse (RMB drag)");
        ImGui::TextWrapped("Speed: Shift/Ctrl/Wheel   Roll: Z/X   FOV: -/=");
        ImGui::TextWrapped("F6 Exit  \xC2\xB7  Tab Panel  \xC2\xB7  F8 Freeze  \xC2\xB7  F5 Free Cam  \xC2\xB7  R Reset");
    }
    ImGui::PopStyleColor();

    if (ImGui::CollapsingHeader("All Controls (KB/M & Pad)")) {
        struct BindingRow {
            const char* action;
            const char* keys;
        };
        static constexpr BindingRow kKbmRows[] = {
            { "Toggle Photomode", "F6" },
            { "Toggle Free Cam", "F5" },
            { "Toggle Panel", "Tab" },
            { "Freeze World", "F8" },
            { "Reset Camera", "R" },
            { "Move", "W / A / S / D" },
            { "Up / Down", "E, Space / Q, C" },
            { "Look Around", "Mouse / RMB Drag" },
            { "Roll Left / Right", "Z / X" },
            { "Fast / Slow", "LShift / LCtrl" },
            { "Fly Speed", "Mouse Wheel" },
            { "Zoom FOV", "- / =" },
        };
        static constexpr BindingRow kPadRows[] = {
            { "Exit Photomode", "Select + Triangle" },
            { "Enter Photomode", "Select, then Triangle *" },
            { "Toggle Free Cam", "Select, then Start *" },
            { "Toggle Panel", "Triangle" },
            { "Panel: Move / Choose / Back", "D-Pad / Cross / Circle" },
            { "Panel: Previous / Next Tab", "L1 / R1" },
            { "Freeze World", "Square" },
            { "Move", "Left Stick" },
            { "Look Around", "Right Stick" },
            { "Up / Down", "R2 / L2" },
            { "Panel hidden:", "" },
            { "Reset Camera", "Circle" },
            { "Faster / Slower", "R1 / L1" },
            { "Roll Left / Right", "D-Pad Left / Right" },
            { "Zoom FOV", "D-Pad Up / Down" },
        };

        auto draw_table = [&](const char* title, const char* id, const BindingRow* rows, int count) {
            ImGui::PushFont(fonts.semibold, px(11.5f));
            ImGui::TextColored(ImVec4(0.84f, 0.82f, 0.86f, 1.0f), "%s", title);
            ImGui::PopFont();
            const ImGuiTableFlags tf =
                ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH;
            if (ImGui::BeginTable(id, 2, tf)) {
                ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 0.54f);
                ImGui::TableSetupColumn("Binding", ImGuiTableColumnFlags_WidthStretch, 0.46f);
                for (int i = 0; i < count; i++) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(rows[i].action);
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextColored(ImVec4(0.86f, 0.85f, 0.90f, 1.0f), "%s", rows[i].keys);
                }
                ImGui::EndTable();
            }
        };

        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(px(5), px(2)));
        draw_table("Keyboard & Mouse", "##PhotoControlsKBM", kKbmRows, (int)(sizeof(kKbmRows) / sizeof(kKbmRows[0])));
        ImGui::Spacing();
        draw_table("Controller", "##PhotoControlsPad", kPadRows, (int)(sizeof(kPadRows) / sizeof(kPadRows[0])));
#if defined(PS3RECOMP_HOST_CONSOLE) || defined(__ANDROID__)
        ImGui::TextWrapped("* DOD3_FREECAM_PAD = 0 in dod3.ini turns these off");
#else
        ImGui::TextWrapped("* with DOD3_FREECAM_PAD = 1 in dod3.ini");
#endif
        ImGui::PopStyleVar();
    }
    ImGui::PopFont();
}

void draw_photomode_panel(const Fonts& fonts, float W, float H, const Dod3PhotomodeStatus& pm, Dod3PhotoPostFx& pfx)
{
    const Dod3FreeCamState& fc = pm.cam;
    const float s = H / 720.0f;
    auto px = [s](float v) { return v * s; };

    const float margin = px(18);
    const float panel_w = px(332);
    const float max_h = std::max(px(260), H - margin * 2.0f);

    ImGui::SetNextWindowPos(ImVec2(W - panel_w - margin, margin), ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(panel_w, px(120)), ImVec2(panel_w, max_h));

    ImGui::PushFont(fonts.regular, px(13.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, px(12));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(14), px(12)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, px(5));
    ImGui::PushStyleVar(ImGuiStyleVar_TabRounding, px(5));
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, px(4));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(8), px(6)));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(8), px(4)));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.055f, 0.055f, 0.075f, 0.91f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 1.0f, 1.0f, 0.14f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(1.0f, 1.0f, 1.0f, 0.08f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.14f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.77f, 0.12f, 0.18f, 0.35f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(0.87f, 0.20f, 0.25f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0.95f, 0.30f, 0.35f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 1.0f, 1.0f, 0.09f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.17f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.77f, 0.12f, 0.18f, 0.70f));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.92f, 0.26f, 0.31f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(1.0f, 1.0f, 1.0f, 0.06f));
    ImGui::PushStyleColor(ImGuiCol_TabHovered, ImVec4(0.77f, 0.12f, 0.18f, 0.55f));
    ImGui::PushStyleColor(ImGuiCol_TabSelected, ImVec4(0.77f, 0.12f, 0.18f, 0.88f));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.77f, 0.12f, 0.18f, 0.65f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.87f, 0.20f, 0.25f, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.07f, 0.07f, 0.095f, 0.97f));
    /* the pad's place on the panel (the shared look hides ImGui's: the launcher's
     * items show their own focus, the panel's do not) */
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0.96f, 0.94f, 0.98f, 0.95f));

    const ImGuiWindowFlags wf = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize;

    if (g_pad_focus) {
        if (!g_panel_focused) ImGui::SetNextWindowFocus();   /* ImGui navigates the focused window */
        g_pad_focus = false;
    }
    const bool shown = ImGui::Begin("##PhotomodePanel", nullptr, wf);
    g_panel_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) ||
                      ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    if (shown) {
        const ImVec2 pp = ImGui::GetWindowPos();
        const ImVec2 ps = ImGui::GetWindowSize();
        g_panel_x0.store(pp.x, std::memory_order_relaxed);
        g_panel_y0.store(pp.y, std::memory_order_relaxed);
        g_panel_x1.store(pp.x + ps.x, std::memory_order_relaxed);
        g_panel_y1.store(pp.y + ps.y, std::memory_order_relaxed);
        g_panel_valid.store(true, std::memory_order_release);
    }
    if (shown) {
        Dod3PoseState pose{};
        dod3_photomode_get_pose_state(&pose);
        if (pose.catalog_generation != g_pose_catalog.generation) {
            if (dod3_photomode_get_pose_catalog(&g_pose_catalog, g_pose_catalog.generation)) {
                if (g_pose_set_filter >= (int)g_pose_catalog.sets.size()) g_pose_set_filter = -1;
            }
        }
        Dod3FaceState face{};
        dod3_photomode_get_face_state(&face);

        /* Header row */
        ImGui::PushFont(fonts.semibold, px(15.0f));
        ImGui::TextColored(ImVec4(0.94f, 0.30f, 0.34f, 1.0f), "PHOTOMODE");
        ImGui::PopFont();

        const float btn_close_w = px(26);
        const float btn_reset_w = px(72);
        ImGui::SameLine(ImGui::GetWindowWidth() - px(14) - btn_reset_w - btn_close_w - px(6));
        if (ImGui::Button("Reset All", ImVec2(btn_reset_w, 0))) {
            dod3_photomode_reset_postfx();
            dod3_freecam_reset_camera();
            dod3_photomode_pose_restore();
            dod3_photomode_face_restore();
            dod3_photomode_get_postfx(&pfx);
        }
        ImGui::SameLine();
        if (ImGui::Button("X", ImVec2(btn_close_w, 0))) dod3_photomode_set_panel_open(false);
        ImGui::TextDisabled("Hold Select and press Triangle to exit");

        const bool has_pfx =
            pfx.dof_mode != 0 || pfx.bloom_mode != 0 || pfx.color_override || pfx.motion_blur_mode != 0;
        if (fc.frozen || fc.player_control || fc.cutscene || pose.active || face.active || has_pfx ||
            pfx.logo_enabled) {
            ImDrawList* pdl = ImGui::GetWindowDrawList();
            const float f_pill = px(10.5f), ppx = px(6), ppy = px(2);
            auto status_pill = [&](const char* label, ImU32 bg, ImU32 fg, bool first) {
                if (!first) ImGui::SameLine(0, px(5));
                const ImVec2 sz = fonts.semibold->CalcTextSizeA(f_pill, FLT_MAX, 0, label);
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                const ImVec2 bsz(sz.x + ppx * 2, sz.y + ppy * 2);
                pdl->AddRectFilled(pos, pos + bsz, bg, px(4));
                pdl->AddText(fonts.semibold, f_pill, pos + ImVec2(ppx, ppy), fg, label);
                ImGui::Dummy(bsz);
            };
            bool first = true;
            if (fc.frozen) {
                status_pill("FROZEN", IM_COL32(215, 150, 42, 220), IM_COL32(18, 16, 14, 255), first);
                first = false;
            }
            if (fc.player_control) {
                status_pill("PLAYER", IM_COL32(84, 184, 118, 220), IM_COL32(16, 22, 18, 255), first);
                first = false;
            }
            if (fc.cutscene) {
                status_pill("CUTSCENE", IM_COL32(68, 152, 210, 220), IM_COL32(255, 255, 255, 245), first);
                first = false;
            }
            if (pose.active) {
                status_pill("POSE", IM_COL32(46, 178, 178, 225), IM_COL32(12, 22, 24, 255), first);
                first = false;
            }
            if (face.active) {
                status_pill("FACE", IM_COL32(228, 122, 168, 225), IM_COL32(26, 12, 18, 255), first);
                first = false;
            }
            if (has_pfx) {
                status_pill("POST-FX", IM_COL32(118, 92, 214, 220), IM_COL32(255, 255, 255, 245), first);
                first = false;
            }
            if (pfx.logo_enabled) status_pill("LOGO", IM_COL32(196, 30, 45, 220), IM_COL32(255, 255, 255, 245), first);
        }

        if (!pm.postfx_supported) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.69f, 0.31f, 1.0f));
            ImGui::TextWrapped("Post-FX controls require EBOOT 1.01.");
            ImGui::PopStyleColor();
        } else if (pm.postfx_globally_disabled) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.69f, 0.31f, 1.0f));
            ImGui::TextWrapped("Post-Processing is Off in Graphics Settings.");
            ImGui::PopStyleColor();
        }

        /* Presets grid */
        ImGui::Spacing();
        ImGui::PushFont(fonts.semibold, px(12.0f));
        ImGui::TextColored(ImVec4(0.68f, 0.66f, 0.70f, 1.0f), "PRESETS");
        ImGui::PopFont();

        const char* kPresetNames[6] = { "Default", "Clean", "Portrait", "Noir", "Dreamy", "Vibrant" };
        const float col_w = (ImGui::GetContentRegionAvail().x - px(12)) / 3.0f;
        for (int i = 0; i < 6; i++) {
            if (i % 3 != 0) ImGui::SameLine(0, px(6));
            const bool cur = (pfx.active_preset == i);
            if (cur) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.77f, 0.12f, 0.18f, 0.88f));
            if (ImGui::Button(kPresetNames[i], ImVec2(col_w, 0)) && pm.postfx_supported) {
                dod3_photomode_apply_preset(i);
                dod3_photomode_get_postfx(&pfx);
            }
            if (cur) ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        bool pfx_dirty = false;

        g_tabs.clear();
        if (ImGui::BeginTabBar("##PhotoTabs")) {
            /* ---- Camera & Framing --------------------------------------- */
            if (tab_item("Camera")) {
                float fov = fc.fov;
                float roll = fc.roll;
                float spd = fc.speed;
                bool cam_changed = false;

                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("FOV", &fov, 20.0f, 140.0f, "%.1f\xC2\xB0")) cam_changed = true;
                ImGui::SetNextItemWidth(-px(145));
                if (ImGui::SliderFloat("Roll", &roll, -180.0f, 180.0f, "%+.1f\xC2\xB0")) cam_changed = true;
                ImGui::SameLine();
                if (ImGui::Button("Level")) {
                    roll = 0.0f;
                    cam_changed = true;
                }
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Fly Speed", &spd, 5.0f, 40000.0f, "%.0f", ImGuiSliderFlags_Logarithmic))
                    cam_changed = true;
                if (cam_changed) dod3_freecam_set_camera_params(fov, roll, spd);

                bool frozen = fc.frozen;
                if (ImGui::Checkbox("Freeze World (F8)", &frozen)) dod3_freecam_set_frozen(frozen);
                ImGui::SameLine();
                bool pctrl = fc.player_control;
                if (ImGui::Checkbox("Player Control", &pctrl)) dod3_freecam_set_player_control(pctrl);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                    ImGui::SetTooltip("Unfreezes the world and routes keyboard/pad input to your character while "
                                      "keeping the camera fixed.");

                if (ImGui::Button("Reset Camera (R)")) dod3_freecam_reset_camera();

                ImGui::Separator();
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::Combo("Grid", &pfx.grid_mode, "Off\0Rule of Thirds\0Golden Ratio\0Crosshair\0"))
                    pfx_dirty = true;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::Combo("Letterbox", &pfx.letterbox_mode,
                                 "Off\0"
                                 "2.35:1 Cinema\0"
                                 "1.85:1 Wide\0"
                                 "1:1 Square\0"
                                 "4:5 Portrait\0"))
                    pfx_dirty = true;
                if (ImGui::Checkbox("Hide Screen Blood", &pfx.hide_blood)) pfx_dirty = true;
                ImGui::EndTabItem();
            }

            /* ---- Pose (Character Animation) ----------------------------- */
            if (tab_item("Pose")) {
                if (!pose.supported) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.69f, 0.31f, 1.0f));
                    ImGui::TextWrapped("Pose controls require EBOOT 1.01.");
                    ImGui::PopStyleColor();
                } else if (!pose.available || g_pose_catalog.anims.empty()) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.70f, 0.69f, 0.74f, 1.0f));
                    ImGui::TextWrapped("No character animations available in this view.");
                    ImGui::PopStyleColor();
                    if (ImGui::Button("Refresh##PoseEmptyRefresh")) dod3_photomode_pose_refresh();
                } else {
                    /* Current animation status + Restore / Refresh */
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.70f, 0.69f, 0.74f, 1.0f));
                    ImGui::TextUnformatted("Current:");
                    ImGui::PopStyleColor();
                    ImGui::SameLine();
                    ImGui::TextColored(pose.active ? ImVec4(0.36f, 0.88f, 0.88f, 1.0f)
                                                   : ImVec4(0.88f, 0.87f, 0.92f, 1.0f),
                                       "%s", pose.current_name[0] ? pose.current_name : "(none)");

                    ImGui::BeginDisabled(!pose.active);
                    if (ImGui::Button("Restore Game Pose")) dod3_photomode_pose_restore();
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (ImGui::Button("Refresh##PoseRefresh")) dod3_photomode_pose_refresh();

                    ImGui::Spacing();
                    ImGui::Separator();

                    /* Playback & timeline controls */
                    ImGui::BeginDisabled(!pose.active);
                    if (ImGui::Button(pose.playing ? "Pause##PosePlay" : "Play##PosePlay", ImVec2(px(58), 0)))
                        dod3_photomode_pose_set_playing(!pose.playing);
                    ImGui::SameLine(0, px(5));
                    if (ImGui::Button("-1f##PoseStepBack")) {
                        dod3_photomode_pose_set_playing(false);
                        dod3_photomode_pose_set_time(std::max(0.0f, pose.time - (1.0f / 30.0f)));
                    }
                    ImGui::SameLine(0, px(4));
                    if (ImGui::Button("+1f##PoseStepFwd")) {
                        dod3_photomode_pose_set_playing(false);
                        const float max_t = pose.duration > 0.0f ? pose.duration : 0.0f;
                        dod3_photomode_pose_set_time(std::min(max_t, pose.time + (1.0f / 30.0f)));
                    }
                    ImGui::SameLine(0, px(8));
                    bool looping = pose.looping;
                    if (ImGui::Checkbox("Loop##PoseLoop", &looping)) dod3_photomode_pose_set_looping(looping);

                    const float max_dur = pose.duration > 0.001f ? pose.duration : 0.001f;
                    float cur_t = std::clamp(pose.time, 0.0f, max_dur);
                    char t_fmt[48];
                    snprintf(t_fmt, sizeof(t_fmt), "%.2fs / %.2fs", (double)cur_t, (double)pose.duration);
                    ImGui::SetNextItemWidth(-px(52));
                    if (ImGui::SliderFloat("Time##PoseTime", &cur_t, 0.0f, max_dur, t_fmt))
                        dod3_photomode_pose_set_time(cur_t);

                    float spd = pose.speed;
                    ImGui::SetNextItemWidth(-px(92));
                    if (ImGui::SliderFloat("Speed##PoseSpeed", &spd, 0.05f, 2.0f, "%.2fx"))
                        dod3_photomode_pose_set_speed(spd);
                    ImGui::SameLine();
                    if (ImGui::Button("1x##PoseSpeedReset")) dod3_photomode_pose_set_speed(1.0f);
                    ImGui::EndDisabled();

                    ImGui::Spacing();
                    ImGui::Separator();

                    /* AnimSet filter */
                    std::string filter_preview;
                    if (g_pose_set_filter < 0 || g_pose_set_filter >= (int)g_pose_catalog.sets.size()) {
                        filter_preview = "All (" + std::to_string(g_pose_catalog.anims.size()) + ")";
                    } else {
                        filter_preview = g_pose_catalog.sets[g_pose_set_filter];
                    }
                    ImGui::SetNextItemWidth(-px(62));
                    if (ImGui::BeginCombo("Anim Set", filter_preview.c_str())) {
                        const std::string all_lbl = "All (" + std::to_string(g_pose_catalog.anims.size()) + ")";
                        if (ImGui::Selectable(all_lbl.c_str(), g_pose_set_filter == -1)) g_pose_set_filter = -1;
                        for (int si = 0; si < (int)g_pose_catalog.sets.size(); si++) {
                            const bool sel = (g_pose_set_filter == si);
                            if (ImGui::Selectable(g_pose_catalog.sets[si].c_str(), sel)) g_pose_set_filter = si;
                            if (sel) ImGui::SetItemDefaultFocus();
                        }
                        ImGui::EndCombo();
                    }

                    /* Build filtered list & quick-cycle Prev / Next */
                    std::vector<int> filtered;
                    filtered.reserve(g_pose_catalog.anims.size());
                    int filtered_pos = -1;
                    for (int i = 0; i < (int)g_pose_catalog.anims.size(); i++) {
                        if (g_pose_set_filter >= 0 && g_pose_catalog.anims[i].set_index != g_pose_set_filter) continue;
                        if (pose.active && i == pose.selected_index) filtered_pos = (int)filtered.size();
                        filtered.push_back(i);
                    }

                    const int total_f = (int)filtered.size();
                    ImGui::BeginDisabled(total_f == 0);
                    if (ImGui::Button("< Prev##PosePrev", ImVec2(px(68), 0)) && total_f > 0) {
                        const int next_p = (filtered_pos <= 0) ? (total_f - 1) : (filtered_pos - 1);
                        dod3_photomode_pose_select(filtered[next_p]);
                    }
                    ImGui::SameLine(0, px(6));
                    if (ImGui::Button("Next >##PoseNext", ImVec2(px(68), 0)) && total_f > 0) {
                        const int next_p = (filtered_pos < 0 || filtered_pos + 1 >= total_f) ? 0 : (filtered_pos + 1);
                        dod3_photomode_pose_select(filtered[next_p]);
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (filtered_pos >= 0)
                        ImGui::TextColored(ImVec4(0.68f, 0.67f, 0.72f, 1.0f), "%d / %d", filtered_pos + 1, total_f);
                    else
                        ImGui::TextColored(ImVec4(0.68f, 0.67f, 0.72f, 1.0f), "%d anims", total_f);

                    /* Scrollable animation list */
                    if (ImGui::BeginChild("##PoseAnimList", ImVec2(0, px(185)), ImGuiChildFlags_Borders)) {
                        ImGuiListClipper clipper;
                        clipper.Begin(total_f);
                        while (clipper.Step()) {
                            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++) {
                                const int idx = filtered[row];
                                const Dod3PoseAnimEntry& e = g_pose_catalog.anims[idx];
                                const bool is_sel = pose.active && (pose.selected_index == idx);
                                ImGui::PushID(idx);
                                if (ImGui::Selectable(e.name, is_sel)) dod3_photomode_pose_select(idx);
                                if (e.duration > 0.0f) {
                                    char d_buf[24];
                                    snprintf(d_buf, sizeof(d_buf), "%.2fs", (double)e.duration);
                                    const float dw = ImGui::CalcTextSize(d_buf).x;
                                    const float avail_x = ImGui::GetContentRegionAvail().x;
                                    if (avail_x > dw + px(8)) {
                                        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - dw - px(4));
                                        ImGui::TextColored(ImVec4(0.56f, 0.55f, 0.60f, 1.0f), "%s", d_buf);
                                    }
                                }
                                ImGui::PopID();
                            }
                        }
                    }
                    ImGui::EndChild();
                }
                ImGui::EndTabItem();
            }

            /* ---- Face (Facial Expressions) ------------------------------ */
            if (tab_item("Face")) {
                if (!face.supported) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.69f, 0.31f, 1.0f));
                    ImGui::TextWrapped("Face controls require EBOOT 1.01.");
                    ImGui::PopStyleColor();
                } else if (!face.available) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.68f, 0.68f, 0.72f, 1.0f));
                    ImGui::TextWrapped("Not available%s%s.", face.why[0] ? ": " : "", face.why);
                    ImGui::PopStyleColor();
                    if (ImGui::Button("Refresh##FaceEmptyRefresh")) dod3_photomode_face_refresh();
                } else {
                    static const char* kFacePresetNames[DOD3_FACE_PRESET_COUNT] = { "Neutral",   "Smile 1",   "Smile 2",
                                                                                    "Laugh",     "Angry",     "Sad",
                                                                                    "Surprised", "Disgusted", "Shout",
                                                                                    "Serene" };
                    static const char* kEyePoseNames[DOD3_EYE_POSE_COUNT] = {
                        "(From Preset)", "Angry",      "Disgust",   "Sad",       "Surprise",
                        "Happy",         "Blink Both", "Wink Left", "Wink Right"
                    };
                    static const char* kMouthPoseNames[DOD3_MOUTH_POSE_COUNT] = {
                        "(From Preset)", "Smile 1", "Smile 2", "Smile 3", "Laugh 1",
                        "Laugh 2",       "Shout",   "Clench",  "Disgust"
                    };
                    Dod3FaceParams fp = face.params;
                    bool face_dirty = false;
                    const char* cur_label = (fp.preset >= 0 && fp.preset < DOD3_FACE_PRESET_COUNT)
                                                ? kFacePresetNames[fp.preset]
                                                : "Neutral";

                    ImGui::TextColored(ImVec4(0.66f, 0.65f, 0.70f, 1.0f), "Expression:");
                    ImGui::SameLine();
                    ImGui::TextColored(face.active ? ImVec4(0.95f, 0.56f, 0.72f, 1.0f)
                                                   : ImVec4(0.86f, 0.86f, 0.89f, 1.0f),
                                       "%s", cur_label);

                    ImGui::BeginDisabled(!face.active);
                    if (ImGui::Button("Restore Game Face")) dod3_photomode_face_restore();
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (ImGui::Button("Refresh##FaceRefresh")) dod3_photomode_face_refresh();

                    if (face.has_bones) {
                        ImGui::Spacing();
                        const float avail_w = ImGui::GetContentRegionAvail().x;
                        const float gap = px(6);
                        const float col_w = (avail_w - gap) * 0.5f;
                        for (int i = 0; i < DOD3_FACE_PRESET_COUNT; i++) {
                            if (i % 2 == 1) ImGui::SameLine(0.0f, gap);
                            const bool is_sel = (fp.preset == i);
                            if (is_sel) {
                                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.24f, 0.36f, 0.92f));
                                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.84f, 0.30f, 0.42f, 0.96f));
                            }
                            char id_buf[48];
                            snprintf(id_buf, sizeof(id_buf), "%s##FacePre%d", kFacePresetNames[i], i);
                            if (ImGui::Button(id_buf, ImVec2(col_w, px(24)))) { dod3_photomode_face_apply_preset(i); }
                            if (is_sel) ImGui::PopStyleColor(2);
                        }

                        ImGui::Spacing();
                        const bool has_pose = (fp.preset != DOD3_FACE_NEUTRAL || fp.eye_pose != DOD3_EYE_FROM_PRESET ||
                                               fp.mouth_pose != DOD3_MOUTH_FROM_PRESET);
                        float intensity_pct = fp.intensity * 100.0f;
                        ImGui::BeginDisabled(!has_pose);
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Intensity", &intensity_pct, 0.0f, 100.0f, "%.0f%%")) {
                            fp.intensity = intensity_pct / 100.0f;
                            face_dirty = true;
                        }
                        ImGui::EndDisabled();

                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::Combo("Eye Pose", &fp.eye_pose, kEyePoseNames, DOD3_EYE_POSE_COUNT)) {
                            if (fp.eye_pose != DOD3_EYE_FROM_PRESET && fp.intensity < 0.05f) fp.intensity = 1.0f;
                            face_dirty = true;
                        }
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::Combo("Mouth Pose", &fp.mouth_pose, kMouthPoseNames, DOD3_MOUTH_POSE_COUNT)) {
                            if (fp.mouth_pose != DOD3_MOUTH_FROM_PRESET && fp.intensity < 0.05f) fp.intensity = 1.0f;
                            face_dirty = true;
                        }
                    }

                    if (face.has_wink) {
                        float wink_pct = fp.wink * 100.0f;
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Wink / Blink", &wink_pct, 0.0f, 100.0f, "%.0f%%")) {
                            fp.wink = wink_pct / 100.0f;
                            face_dirty = true;
                        }
                    }

                    if (face.has_bones) {
                        ImGui::Spacing();
                        ImGui::Separator();
                        ImGui::TextColored(ImVec4(0.66f, 0.65f, 0.70f, 1.0f), "Fine Controls");

                        float mouth_pct = fp.mouth_open * 100.0f;
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Mouth Open", &mouth_pct, 0.0f, 100.0f, "%.0f%%")) {
                            fp.mouth_open = mouth_pct / 100.0f;
                            face_dirty = true;
                        }
                        float smile_pct = fp.smile * 100.0f;
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Smile / Frown", &smile_pct, -100.0f, 100.0f, "%+.0f%%")) {
                            fp.smile = smile_pct / 100.0f;
                            face_dirty = true;
                        }
                        float brow_pct = fp.brow * 100.0f;
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Brow Mood", &brow_pct, -100.0f, 100.0f, "%+.0f%%")) {
                            fp.brow = brow_pct / 100.0f;
                            face_dirty = true;
                        }

                        ImGui::Spacing();
                        ImGui::Separator();
                        ImGui::TextColored(ImVec4(0.66f, 0.65f, 0.70f, 1.0f), "Eyes & Head");

                        float ey_pct = fp.eye_yaw * 100.0f;
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Eye Gaze H", &ey_pct, -100.0f, 100.0f, "%+.0f%%")) {
                            fp.eye_yaw = ey_pct / 100.0f;
                            face_dirty = true;
                        }
                        float ep_pct = fp.eye_pitch * 100.0f;
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Eye Gaze V", &ep_pct, -100.0f, 100.0f, "%+.0f%%")) {
                            fp.eye_pitch = ep_pct / 100.0f;
                            face_dirty = true;
                        }
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Head Turn", &fp.head_yaw, -60.0f, 60.0f, "%+.0f deg"))
                            face_dirty = true;
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Head Pitch", &fp.head_pitch, -40.0f, 40.0f, "%+.0f deg"))
                            face_dirty = true;
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Head Tilt", &fp.head_roll, -35.0f, 35.0f, "%+.0f deg"))
                            face_dirty = true;
                    }

                    if (face_dirty) dod3_photomode_set_face_params(fp);
                }
                ImGui::EndTabItem();
            }

            /* ---- Depth of Field ----------------------------------------- */
            if (tab_item("DOF")) {
                ImGui::BeginDisabled(!pm.postfx_supported);
                const int old_mode = pfx.dof_mode;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::Combo("DOF Mode", &pfx.dof_mode, "Game Default\0Off\0Manual\0")) {
                    if (old_mode != 2 && pfx.dof_mode == 2) {
                        Dod3PhotoSceneSnapshot snap{};
                        const bool has_snap = dod3_photomode_scene_snapshot(&snap);
                        if (fc.pawn_distance > 0.0f)
                            pfx.dof_focus_dist = fc.pawn_distance;
                        else if (has_snap)
                            pfx.dof_focus_dist = snap.dof_focus_dist;
                        if (has_snap) {
                            pfx.dof_inner_radius = snap.dof_inner_radius;
                            pfx.dof_blur_kernel = snap.dof_blur_kernel;
                            pfx.dof_near_blur = snap.dof_near_blur > 0.01f ? snap.dof_near_blur : 0.65f;
                            pfx.dof_far_blur = snap.dof_far_blur > 0.01f ? snap.dof_far_blur : 0.85f;
                            pfx.dof_falloff = snap.dof_falloff;
                        }
                    }
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                if (pfx.dof_mode == 2) {
                    if (ImGui::Checkbox("Auto-Focus Character", &pfx.dof_auto_focus)) {
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Focus Now")) {
                        float d = 0.0f;
                        if (dod3_photomode_focus_character(&d)) pfx.dof_focus_dist = d;
                    }
                    if (fc.pawn_distance > 0.0f)
                        ImGui::TextColored(ImVec4(0.66f, 0.65f, 0.70f, 1.0f), "Character distance: %.0f u",
                                           (double)fc.pawn_distance);

                    ImGui::BeginDisabled(pfx.dof_auto_focus && fc.pawn_distance > 0.0f);
                    ImGui::SetNextItemWidth(-px(95));
                    if (ImGui::SliderFloat("Focus Dist", &pfx.dof_focus_dist, 10.0f, 15000.0f, "%.0f",
                                           ImGuiSliderFlags_Logarithmic)) {
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                    ImGui::EndDisabled();

                    ImGui::SetNextItemWidth(-px(95));
                    if (ImGui::SliderFloat("Focus Radius", &pfx.dof_inner_radius, 0.0f, 3000.0f, "%.0f",
                                           ImGuiSliderFlags_Logarithmic)) {
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                    ImGui::SetNextItemWidth(-px(95));
                    if (ImGui::SliderFloat("Blur Size", &pfx.dof_blur_kernel, 0.5f, 32.0f, "%.1f")) {
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                    float near_pct = pfx.dof_near_blur * 100.0f;
                    ImGui::SetNextItemWidth(-px(95));
                    if (ImGui::SliderFloat("Near Blur", &near_pct, 0.0f, 100.0f, "%.0f%%")) {
                        pfx.dof_near_blur = near_pct * 0.01f;
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                    float far_pct = pfx.dof_far_blur * 100.0f;
                    ImGui::SetNextItemWidth(-px(95));
                    if (ImGui::SliderFloat("Far Blur", &far_pct, 0.0f, 100.0f, "%.0f%%")) {
                        pfx.dof_far_blur = far_pct * 0.01f;
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                    ImGui::SetNextItemWidth(-px(95));
                    if (ImGui::SliderFloat("Falloff", &pfx.dof_falloff, 0.25f, 8.0f, "%.2f")) {
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                }
                ImGui::EndDisabled();
                ImGui::EndTabItem();
            }

            /* ---- Bloom -------------------------------------------------- */
            if (tab_item("Bloom")) {
                ImGui::BeginDisabled(!pm.postfx_supported);
                const int old_mode = pfx.bloom_mode;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::Combo("Bloom Mode", &pfx.bloom_mode, "Game Default\0Off\0Manual\0")) {
                    if (old_mode != 2 && pfx.bloom_mode == 2) {
                        Dod3PhotoSceneSnapshot snap{};
                        if (dod3_photomode_scene_snapshot(&snap)) {
                            pfx.bloom_scale = snap.bloom_scale;
                            pfx.bloom_threshold = snap.bloom_threshold;
                            pfx.bloom_kernel = snap.bloom_kernel;
                            for (int i = 0; i < 3; i++) pfx.bloom_tint[i] = snap.bloom_tint[i];
                        }
                    }
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                if (pfx.bloom_mode == 2) {
                    ImGui::SetNextItemWidth(-px(95));
                    if (ImGui::SliderFloat("Intensity", &pfx.bloom_scale, 0.0f, 4.0f, "%.2f")) {
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                    ImGui::SetNextItemWidth(-px(95));
                    if (ImGui::SliderFloat("Threshold", &pfx.bloom_threshold, 0.0f, 4.0f, "%.2f")) {
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                    ImGui::SetNextItemWidth(-px(95));
                    if (ImGui::SliderFloat("Spread", &pfx.bloom_kernel, 1.0f, 64.0f, "%.1f")) {
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                    ImGui::SetNextItemWidth(-px(95));
                    if (ImGui::ColorEdit3("Bloom Tint", pfx.bloom_tint)) {
                        pfx.active_preset = -1;
                        pfx_dirty = true;
                    }
                }
                ImGui::EndDisabled();
                ImGui::EndTabItem();
            }

            /* ---- Color & Tone ------------------------------------------- */
            if (tab_item("Color")) {
                ImGui::BeginDisabled(!pm.postfx_supported);
                if (ImGui::Checkbox("Override Color Grading", &pfx.color_override)) {
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                ImGui::BeginDisabled(!pfx.color_override);

                float lut_pct = pfx.lut_strength * 100.0f;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Game Grade", &lut_pct, 0.0f, 100.0f, "%.0f%%")) {
                    pfx.lut_strength = lut_pct * 0.01f;
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                    ImGui::SetTooltip(
                        "Blends the area's built-in color grading & LUT (100%% = original, 0%% = neutral).");
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Exposure", &pfx.exposure_ev, -2.0f, 2.0f, "%+.2f EV")) {
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Contrast", &pfx.contrast, 0.40f, 2.20f, "%.2f")) {
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Shadow Lift", &pfx.shadow_lift, -0.25f, 0.25f, "%+.3f")) {
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                float sat_pct = pfx.saturation * 100.0f;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Saturation", &sat_pct, 0.0f, 200.0f, "%.0f%%")) {
                    pfx.saturation = sat_pct * 0.01f;
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                float temp_pct = pfx.temperature * 100.0f;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Temperature", &temp_pct, -100.0f, 100.0f, "%+.0f%%")) {
                    pfx.temperature = temp_pct * 0.01f;
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                float tint_pct = pfx.tint * 100.0f;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Tint", &tint_pct, -100.0f, 100.0f, "%+.0f%%")) {
                    pfx.tint = tint_pct * 0.01f;
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                ImGui::EndDisabled();

                ImGui::Separator();
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::Combo("Motion Blur", &pfx.motion_blur_mode, "Game Default\0Off\0On\0")) {
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                if (ImGui::Button("Reset Color")) {
                    pfx.color_override = false;
                    pfx.lut_strength = 1.0f;
                    pfx.exposure_ev = 0.0f;
                    pfx.contrast = 1.0f;
                    pfx.shadow_lift = 0.0f;
                    pfx.saturation = 1.0f;
                    pfx.temperature = 0.0f;
                    pfx.tint = 0.0f;
                    pfx.motion_blur_mode = 0;
                    pfx.active_preset = -1;
                    pfx_dirty = true;
                }
                ImGui::EndDisabled();
                ImGui::EndTabItem();
            }

            /* ---- Logo --------------------------------------------------- */
            if (tab_item("Logo")) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.68f, 0.68f, 0.72f, 1.0f));
                if (!logo_ready()) {
                    ImGui::TextWrapped("No logo found. Put a PNG named photomode_logo.png beside dod3.ini, "
                                       "or name your own there: DOD3_PHOTOMODE_LOGO = mylogo.png");
                    pfx.logo_enabled = false;
                } else {
                    ImGui::TextWrapped("The game comes with a placeholder. To use your own logo, replace "
                                       "photomode_logo.png beside dod3.ini with your own PNG (keep the name), "
                                       "or name another file there: DOD3_PHOTOMODE_LOGO = mylogo.png");
                }
                ImGui::PopStyleColor();
                ImGui::BeginDisabled(!logo_ready());
                if (ImGui::Checkbox("Show Logo", &pfx.logo_enabled)) pfx_dirty = true;
                ImGui::EndDisabled();

                ImGui::BeginDisabled(!logo_ready());
                ImGui::Spacing();
                ImGui::PushFont(fonts.semibold, px(11.5f));
                ImGui::TextColored(ImVec4(0.68f, 0.66f, 0.70f, 1.0f), "TRANSFORM PRESETS");
                ImGui::PopFont();

                static constexpr const char* kLogoPresetNames[9] = {
                    "Top Left",     "Top Center",  "Top Right",   "Bottom Left",   "Bottom Center",
                    "Bottom Right", "Center Hero", "Tilted Left", "Vertical Edge",
                };
                const float lcol_w = (ImGui::GetContentRegionAvail().x - px(12)) / 3.0f;
                for (int i = 0; i < 9; i++) {
                    if (i % 3 != 0) ImGui::SameLine(0, px(6));
                    const bool cur = pfx.logo_enabled && (pfx.logo_preset == i);
                    if (cur) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.77f, 0.12f, 0.18f, 0.88f));
                    if (ImGui::Button(kLogoPresetNames[i], ImVec2(lcol_w, 0))) {
                        dod3_photomode_apply_logo_preset(i);
                        dod3_photomode_get_postfx(&pfx);
                    }
                    if (cur) ImGui::PopStyleColor();
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::BeginDisabled(!pfx.logo_enabled);

                float pos_x_pct = pfx.logo_x * 100.0f;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Position X", &pos_x_pct, 0.0f, 100.0f, "%.1f%%")) {
                    pfx.logo_x = pos_x_pct * 0.01f;
                    pfx.logo_preset = -1;
                    pfx_dirty = true;
                }
                float pos_y_pct = pfx.logo_y * 100.0f;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Position Y", &pos_y_pct, 0.0f, 100.0f, "%.1f%%")) {
                    pfx.logo_y = pos_y_pct * 0.01f;
                    pfx.logo_preset = -1;
                    pfx_dirty = true;
                }
                float scale_pct = pfx.logo_scale * 100.0f;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Scale", &scale_pct, 15.0f, 250.0f, "%.0f%%")) {
                    pfx.logo_scale = scale_pct * 0.01f;
                    pfx.logo_preset = -1;
                    pfx_dirty = true;
                }
                ImGui::SetNextItemWidth(-px(130));
                if (ImGui::SliderFloat("Rotation", &pfx.logo_rotation, -180.0f, 180.0f, "%+.1f\xC2\xB0")) {
                    pfx.logo_preset = -1;
                    pfx_dirty = true;
                }
                ImGui::SameLine();
                if (ImGui::Button("0\xC2\xB0##LogoRotZero")) {
                    pfx.logo_rotation = 0.0f;
                    pfx.logo_preset = -1;
                    pfx_dirty = true;
                }
                float opacity_pct = pfx.logo_opacity * 100.0f;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::SliderFloat("Opacity", &opacity_pct, 0.0f, 100.0f, "%.0f%%")) {
                    pfx.logo_opacity = opacity_pct * 0.01f;
                    pfx_dirty = true;
                }

                if (ImGui::Button("Center##LogoCenter")) {
                    pfx.logo_x = 0.5f;
                    pfx.logo_y = 0.5f;
                    pfx.logo_preset = -1;
                    pfx_dirty = true;
                }
                ImGui::SameLine();
                if (ImGui::Button("Reset Logo")) {
                    pfx.logo_x = 0.84f;
                    pfx.logo_y = 0.86f;
                    pfx.logo_scale = 0.52f;
                    pfx.logo_rotation = 0.0f;
                    pfx.logo_opacity = 1.0f;
                    pfx.logo_preset = 5;
                    pfx_dirty = true;
                }

                ImGui::EndDisabled();
                ImGui::EndDisabled();   /* no logo */
                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
            g_tab_want = nullptr;
        }

        draw_photomode_controls(fonts, s);

        if (pfx_dirty) dod3_photomode_set_postfx(pfx);
    }
    ImGui::End();

    ImGui::PopStyleColor(18);
    ImGui::PopStyleVar(7);
    ImGui::PopFont();
}

}  // namespace

bool dod3_photomode_ui_prepare()
{
    g_pm = Dod3PhotomodeStatus{};
    g_pfx = Dod3PhotoPostFx{};
    const bool pm_ok = dod3_photomode_status(&g_pm);
    if (pm_ok && g_pm.active) dod3_photomode_get_postfx(&g_pfx);
    if (!dod3photo::take_test_tab(g_test_tab, sizeof g_test_tab)) g_test_tab[0] = 0;

    g_show_panel = pm_ok && g_pm.active && g_pm.panel_open;
    g_show_letterbox = pm_ok && g_pm.active && g_pfx.letterbox_mode != 0;
    g_show_grid = pm_ok && g_pm.active && g_pm.panel_open && g_pfx.grid_mode != 0;
    g_show_logo = pm_ok && g_pm.active && g_pfx.logo_enabled;
    if (!g_show_panel) g_panel_valid.store(false, std::memory_order_release);
    return g_show_panel || g_show_letterbox || g_show_grid || g_show_logo;
}

void dod3_photomode_ui_idle(ImGuiContext* ctx)
{
    if (ctx && g_prev_interactive) {
        ImGui::SetCurrentContext(ctx);
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;   /* the pad's keys go too */
        io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
        io.MouseDrawCursor = false;
        io.AddMouseButtonEvent(0, false);
        io.AddMouseButtonEvent(1, false);
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
    g_prev_interactive = false;
    g_rmb_dragging = false;
    g_prev_rmb = false;
    g_pad_prev = 0;
    g_draw_cursor = false;
}

namespace {
/* The cursor over the frame, in its pixels, and the left and right buttons;
 * false while the game's window is not the one in front (on the Mac and
 * Linux, also while the cursor is not over it: rsx_metal_backend_cursor,
 * rsx_vulkan_engine_cursor; always on a console, which has no mouse). */
bool panel_mouse(const rsx_overlay_frame* f, float* mx, float* my, bool* lmb, bool* rmb)
{
#ifdef _WIN32
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    if (!fg || pid != GetCurrentProcessId()) return false;
    if (!g_prev_interactive) PostMessageA(fg, WM_SETCURSOR, (WPARAM)fg, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    POINT pt{};
    RECT rc{};
    GetCursorPos(&pt);
    ScreenToClient(fg, &pt);
    GetClientRect(fg, &rc);
    const float cw = (float)std::max<LONG>(1, rc.right - rc.left);
    const float ch = (float)std::max<LONG>(1, rc.bottom - rc.top);
    *mx = (float)pt.x * (float)f->width / cw;
    *my = (float)pt.y * (float)f->height / ch;
    *lmb = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    *rmb = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    return true;
#else
    float x = 0.0f, y = 0.0f;
    unsigned b = 0;
#ifdef __APPLE__
    if (!rsx_metal_backend_cursor(&x, &y, &b)) return false;
#else
    if (!rsx_vulkan_engine_cursor(&x, &y, &b)) return false;
    g_draw_cursor = true;   /* the window hides its own while it has the focus */
#endif
    *mx = x * (float)f->width;
    *my = y * (float)f->height;
    *lmb = (b & 1u) != 0;
    *rmb = (b & 2u) != 0;
    return true;
#endif
}

/* The pad to ImGui's navigation while the panel shows (on: false lets every
 * button go), and L1 or R1 to the tab before or after. */
void panel_pad(ImGuiIO& io, bool on)
{
    static const struct {
        uint16_t bit;
        ImGuiKey key;
    } kMap[] = {
        { kPadUp, ImGuiKey_GamepadDpadUp },       { kPadDown, ImGuiKey_GamepadDpadDown },
        { kPadLeft, ImGuiKey_GamepadDpadLeft },   { kPadRight, ImGuiKey_GamepadDpadRight },
        { kPadCross, ImGuiKey_GamepadFaceDown },  { kPadCircle, ImGuiKey_GamepadFaceRight },
    };
    const uint16_t b = on ? dod3_freecam_pad_buttons() : 0;
    const uint16_t changed = b ^ g_pad_prev, pressed = b & ~g_pad_prev;
    g_pad_prev = b;
    for (const auto& m : kMap)
        if (changed & m.bit) io.AddKeyEvent(m.key, (b & m.bit) != 0);
    if (pressed & (kPadUp | kPadDown | kPadLeft | kPadRight | kPadCross | kPadCircle | kPadL1 | kPadR1))
        g_pad_focus = true;
    if ((pressed & (kPadL1 | kPadR1)) && !g_tabs.empty()) {
        const int n = (int)g_tabs.size();
        int i = 0;
        while (i < n && !(g_tab_now && !strcmp(g_tabs[i], g_tab_now))) i++;
        if (i == n) i = 0;
        g_tab_want = g_tabs[(i + ((pressed & kPadR1) ? 1 : n - 1)) % n];
    }
}
}  // namespace

void dod3_photomode_ui_begin_frame(const rsx_overlay_frame* f, ImGuiIO& io)
{
    g_draw_cursor = false;
    if (g_show_panel) {
        io.ConfigFlags &= ~(ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard);   /* the pad's keys too */
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
        panel_pad(io, true);
        float mx = 0.0f, my = 0.0f;
        bool lmb = false, rmb = false;
        if (panel_mouse(f, &mx, &my, &lmb, &rmb)) {
            io.AddMousePosEvent(mx, my);
            io.AddMouseButtonEvent(0, lmb);
            io.AddMouseButtonEvent(1, rmb);
            const int wheel = dod3_freecam_take_ui_wheel();
            if (wheel != 0) io.AddMouseWheelEvent(0.0f, (float)wheel);

            if (rmb && !g_prev_rmb && !io.WantCaptureMouse) {
                g_rmb_dragging = true;
                g_rmb_last_x = mx;
                g_rmb_last_y = my;
            } else if (rmb && g_rmb_dragging) {
                dod3_freecam_add_drag_look(mx - g_rmb_last_x, my - g_rmb_last_y);
                g_rmb_last_x = mx;
                g_rmb_last_y = my;
            } else if (!rmb) {
                g_rmb_dragging = false;
            }
            g_prev_rmb = rmb;
        } else {
            io.AddMouseButtonEvent(0, false);
            io.AddMouseButtonEvent(1, false);
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
            g_rmb_dragging = false;
            g_prev_rmb = false;
        }
    } else {
        if (g_prev_interactive) {
            panel_pad(io, false);
            io.AddMouseButtonEvent(0, false);
            io.AddMouseButtonEvent(1, false);
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        }
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;
        io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
        g_rmb_dragging = false;
        g_prev_rmb = false;
        g_pad_prev = 0;
    }
    io.MouseDrawCursor = g_draw_cursor;
    g_prev_interactive = g_show_panel;
}

void dod3_photomode_ui_draw_background(ImDrawList* bg, float W, float H)
{
    if (g_show_letterbox) draw_letterbox(bg, W, H, g_pfx.letterbox_mode);
    if (g_show_logo) draw_logo(bg, W, H, g_pfx);
    if (g_show_grid) draw_composition_grid(bg, W, H, g_pfx.grid_mode);
}

void dod3_photomode_ui_draw_panel(const Fonts& fonts, float W, float H)
{
    if (g_show_panel) draw_photomode_panel(fonts, W, H, g_pm, g_pfx);
}

bool dod3_photomode_ui_panel_rect(float* x0, float* y0, float* x1, float* y1)
{
    if (!g_show_panel || !g_panel_valid.load(std::memory_order_acquire)) return false;
    if (x0) *x0 = g_panel_x0.load(std::memory_order_relaxed);
    if (y0) *y0 = g_panel_y0.load(std::memory_order_relaxed);
    if (x1) *x1 = g_panel_x1.load(std::memory_order_relaxed);
    if (y1) *y1 = g_panel_y1.load(std::memory_order_relaxed);
    return true;
}

#endif
