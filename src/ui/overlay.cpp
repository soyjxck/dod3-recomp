/* The in-game layer and the trophy pop-up (ui/overlay.h). */
#ifndef NOMINMAX
#define NOMINMAX   /* windows.h (through the renderer's headers) would make max() a macro */
#endif
#include "ui/overlay.h"
#include "input/freecam.h"

#include "trophy_host.h"   /* ps3recomp: the unlocks, as the game makes them */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "ui/look.h"
#include "photomode_logo.h"
#include "backends/imgui_impl_dx12.h"
#include "rsx_draw_engine.h"   /* rsx_overlay_set */

#include <windows.h>
#include <d3d12.h>
#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <map>

namespace dod3setup {
bool png_rgba(const std::vector<uint8_t>& file, std::vector<uint8_t>* rgba, int* w, int* h);   /* ui/png.cpp */
}
#endif

namespace {

/* A pop-up waiting to be shown (the game's thread made it). */
struct Toast {
    std::string key;   /* "NPWR04682_00:5": its icon's texture */
    std::string name, detail;
    char grade = 'B';
    std::vector<uint8_t> rgba;   /* the icon */
    int w = 0, h = 0;
};

std::mutex g_mu;
std::deque<Toast> g_queue;

/* a 240x240 icon at half its size: the pop-up shows it at 64 design units */
void halve(Toast& t)
{
    if (t.w < 160 || t.h < 160) return;
    const int w = t.w / 2, h = t.h / 2;
    std::vector<uint8_t> o((size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            for (int c = 0; c < 4; c++) {
                const uint8_t* p = &t.rgba[((size_t)(2 * y) * t.w + 2 * x) * 4 + c];
                const size_t row = (size_t)t.w * 4;
                o[((size_t)y * w + x) * 4 + c] = (uint8_t)((p[0] + p[4] + p[row] + p[row + 4] + 2) / 4);
            }
    t.rgba.swap(o);
    t.w = w;
    t.h = h;
}

void on_unlock(const TrophyUnlockEvent* e, void* user)
{
    const bool popups = user != nullptr;
    fprintf(stderr, "[trophy] %s%s: %s -- %s\n", e->preview ? "(preview) " : "", trophy_grade_name(e->grade), e->name,
            e->detail);
    if (!popups) return;
    Toast t;
    t.key = std::string(e->np_comm_id) + ":" + std::to_string(e->id);
    t.name = e->name;
    t.detail = e->detail;
    t.grade = e->grade;
#ifdef _WIN32
    if (e->icon_png && e->icon_size) {
        const std::vector<uint8_t> file(e->icon_png, e->icon_png + e->icon_size);
        if (dod3setup::png_rgba(file, &t.rgba, &t.w, &t.h)) halve(t);
        else t.rgba.clear();
    }
#endif
    std::lock_guard<std::mutex> lk(g_mu);
    g_queue.push_back(std::move(t));
    while (g_queue.size() > 16) g_queue.pop_front();
}

#ifdef _WIN32
using namespace dod3setup::look;

/* ---- the layer: ImGui on the renderer's thread ---------------------------- */

constexpr int kSrvHeapSize = 160;   /* the font atlas and every icon, never freed */

ImGuiContext* g_ctx;
Fonts g_fonts;
ID3D12DescriptorHeap* g_heap;
UINT g_inc;
std::vector<int> g_free;
DXGI_FORMAT g_fmt = DXGI_FORMAT_UNKNOWN;
bool g_failed;
std::chrono::steady_clock::time_point g_last;

/* the showing pop-up */
bool g_showing;
Toast g_cur;
ImTextureData* g_cur_tex;
double g_cur_at;
double g_clock;
std::map<std::string, ImTextureData*> g_icons;

/* Photomode panel cursor & RMB drag state */
bool g_prev_interactive;
bool g_rmb_dragging;
bool g_prev_rmb;
float g_rmb_last_x, g_rmb_last_y;

/* Photomode Logo texture (lazy-loaded on first use) */
ImTextureData* g_logo_tex;
int g_logo_w, g_logo_h;
bool g_logo_tried;

/* Photomode Pose catalog cache (render thread) */
Dod3PoseCatalog g_pose_catalog;
int g_pose_set_filter = -1; /* -1 = All AnimSets */

const float kIn = 0.35f, kHold = 5.6f, kOut = 0.40f;

void srv_alloc(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* c, D3D12_GPU_DESCRIPTOR_HANDLE* g)
{
    IM_ASSERT(!g_free.empty());
    const int i = g_free.back();
    g_free.pop_back();
    c->ptr = g_heap->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T)i * g_inc;
    g->ptr = g_heap->GetGPUDescriptorHandleForHeapStart().ptr + (UINT64)i * g_inc;
}
void srv_free(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE c, D3D12_GPU_DESCRIPTOR_HANDLE)
{
    g_free.push_back((int)((c.ptr - g_heap->GetCPUDescriptorHandleForHeapStart().ptr) / g_inc));
}

/* The context and the backend, the first time (and again if the window's
 * format changes). */
bool layer_ready(const rsx_overlay_frame* f)
{
    if (g_failed) return false;
    ID3D12Device* dev = (ID3D12Device*)f->device;
    if (!g_ctx) {
        IMGUI_CHECKVERSION();
        g_ctx = ImGui::CreateContext();
        ImGui::SetCurrentContext(g_ctx);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;   /* shows, takes nothing */
        style();
        load_fonts(g_fonts);
        D3D12_DESCRIPTOR_HEAP_DESC hd = {};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = kSrvHeapSize;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_heap)))) {
            fprintf(stderr, "[overlay] no descriptor heap: the in-game layer is off\n");
            g_failed = true;
            return false;
        }
        g_inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        for (int n = kSrvHeapSize; n > 0; n--) g_free.push_back(n - 1);
        g_last = std::chrono::steady_clock::now();
    }
    ImGui::SetCurrentContext(g_ctx);
    if (g_fmt != (DXGI_FORMAT)f->format) {
        if (g_fmt != DXGI_FORMAT_UNKNOWN) ImGui_ImplDX12_Shutdown();
        ImGui_ImplDX12_InitInfo ii;
        ii.Device = dev;
        ii.CommandQueue = (ID3D12CommandQueue*)f->queue;
        ii.NumFramesInFlight = (int)std::max<u32>(f->frames_in_flight, 2) + 1;
        ii.RTVFormat = (DXGI_FORMAT)f->format;
        ii.DSVFormat = DXGI_FORMAT_UNKNOWN;
        ii.SrvDescriptorHeap = g_heap;
        ii.SrvDescriptorAllocFn = srv_alloc;
        ii.SrvDescriptorFreeFn = srv_free;
        if (!ImGui_ImplDX12_Init(&ii)) {
            fprintf(stderr, "[overlay] the Direct3D 12 backend did not start: the in-game layer is off\n");
            g_failed = true;
            return false;
        }
        g_fmt = (DXGI_FORMAT)f->format;
        fprintf(stderr, "[overlay] in-game layer on (Direct3D 12, format %u)\n", f->format);
    }
    return true;
}

/* `t` cut to at most `lines` lines of `wrap` pixels, an ellipsis at the end if it was cut */
std::string fit(ImFont* font, float size, const std::string& t, float wrap, int lines)
{
    const char* s = t.c_str();
    const char* end = s + t.size();
    const char* p = s;
    for (int l = 0; l < lines && p < end; l++) {
        const char* e = font->CalcWordWrapPosition(size, p, end, wrap);
        if (e == p) e = p + 1;
        if (l == lines - 1 && e < end) {   /* the last line, with more after it */
            std::string last(p, e);
            while (!last.empty() && font->CalcTextSizeA(size, FLT_MAX, 0, (last + "\xE2\x80\xA6").c_str()).x > wrap)
                last.pop_back();
            while (!last.empty() && last.back() == ' ') last.pop_back();
            return std::string(s, p) + last + "\xE2\x80\xA6";
        }
        p = e;
        while (p < end && (*p == ' ' || *p == '\n')) p++;
    }
    return t;
}

void draw_toast(ImDrawList* dl, float W, float H, float in)
{
    const float s = H / 720.0f;
    auto px = [s](float v) { return v * s; };
    const ImU32 gc = grade_colour(g_cur.grade);
    const float w = px(392), pad = px(14), icon = px(64);
    const float tx_w = w - pad * 3 - icon;
    const char* kinds[] = { "PLATINUM TROPHY", "GOLD TROPHY", "SILVER TROPHY", "BRONZE TROPHY" };
    const char* kind = kinds[g_cur.grade == 'P' ? 0 : g_cur.grade == 'G' ? 1 : g_cur.grade == 'S' ? 2 : 3];
    const std::string name = fit(g_fonts.semibold, px(17), g_cur.name, tx_w, 2);
    const std::string detail = fit(g_fonts.regular, px(13), g_cur.detail, tx_w, 2);
    const ImVec2 ns = g_fonts.semibold->CalcTextSizeA(px(17), FLT_MAX, tx_w, name.c_str());
    const ImVec2 ds = detail.empty() ? ImVec2(0, 0) : g_fonts.regular->CalcTextSizeA(px(13), FLT_MAX, tx_w, detail.c_str());
    const float text_h = px(15) + px(4) + ns.y + (detail.empty() ? 0 : px(3) + ds.y);
    const float h = std::max(icon, text_h) + pad * 2;

    /* slid in from beyond the right edge */
    const float margin = px(26);
    const float x0 = W - margin - w + (1.0f - in) * (w + margin + px(10));
    const float y0 = margin + px(8);
    const float a = std::clamp(in * 1.4f, 0.0f, 1.0f);
    const ImVec2 p0(x0, y0), p1(x0 + w, y0 + h);
    /* a soft shadow, the panel, its edge, the grade's bar */
    for (int i = 3; i >= 1; i--)
        dl->AddRectFilled(p0 + ImVec2(0, px(3)) - ImVec2(px(2) * i, px(2) * i), p1 + ImVec2(0, px(3)) + ImVec2(px(2) * i, px(2) * i),
                          IM_COL32(0, 0, 0, (int)(22 * a)), px(14) + px(2) * i);
    dl->AddRectFilled(p0, p1, alpha(IM_COL32(16, 16, 21, 255), 0.94f * a), px(14));
    dl->AddRect(p0, p1, alpha(IM_COL32(255, 255, 255, 30), a), px(14), 0, std::max(1.0f, px(1)));
    dl->AddRectFilled(ImVec2(x0, y0 + px(14)), ImVec2(x0 + px(3), y0 + h - px(14)), alpha(gc, a), px(2));

    /* the icon */
    const ImVec2 i0(x0 + pad + px(2), y0 + (h - icon) / 2), i1 = i0 + ImVec2(icon, icon);
    if (g_cur_tex)
        dl->AddImageRounded(g_cur_tex->GetTexRef(), i0, i1, ImVec2(0, 0), ImVec2(1, 1), alpha(IM_COL32_WHITE, a), px(9));
    else {
        dl->AddRectFilled(i0, i1, alpha(IM_COL32(255, 255, 255, 14), a), px(9));
        trophy_cup(dl, (i0 + i1) * 0.5f, icon * 0.55f, alpha(gc, a));
    }
    dl->AddRect(i0, i1, alpha(IM_COL32(255, 255, 255, 24), a), px(9));

    /* the grade's line, the name, what it was for */
    float tx = i1.x + pad, ty = y0 + (h - text_h) / 2;
    trophy_cup(dl, ImVec2(tx + px(6), ty + px(7.5f)), px(13), alpha(gc, a));
    float kx = tx + px(17);
    for (const char* c = kind; *c; c++) {   /* letter-spaced */
        const char ch[2] = { *c, 0 };
        dl->AddText(g_fonts.semibold, px(11.5f), ImVec2(kx, ty + px(1.5f)), alpha(gc, a), ch);
        kx += g_fonts.semibold->CalcTextSizeA(px(11.5f), FLT_MAX, 0, ch).x + px(1.1f);
    }
    ty += px(15) + px(4);
    dl->AddText(g_fonts.semibold, px(17), ImVec2(tx, ty), alpha(kText, a), name.c_str(), nullptr, tx_w);
    ty += ns.y + px(3);
    if (!detail.empty()) dl->AddText(g_fonts.regular, px(13), ImVec2(tx, ty), alpha(kDim, a), detail.c_str(), nullptr, tx_w);
}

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

bool ensure_logo_texture()
{
    if (g_logo_tex) return true;
    if (g_logo_tried) return false;
    g_logo_tried = true;
    const std::vector<uint8_t> png(kPhotomodeLogoPng, kPhotomodeLogoPng + sizeof(kPhotomodeLogoPng));
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (!dod3setup::png_rgba(png, &rgba, &w, &h) || w <= 0 || h <= 0) {
        fprintf(stderr, "[overlay] failed to decode photomode logo PNG\n");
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
    auto rot = [&](float dx, float dy) {
        return ImVec2(cx + dx * cs - dy * sn, cy + dx * sn + dy * cs);
    };
    const ImVec2 p1 = rot(-hw, -hh);
    const ImVec2 p2 = rot(hw, -hh);
    const ImVec2 p3 = rot(hw, hh);
    const ImVec2 p4 = rot(-hw, hh);
    const ImU32 col = alpha(IM_COL32_WHITE, std::clamp(pfx.logo_opacity, 0.0f, 1.0f));
    dl->AddImageQuad(g_logo_tex->GetTexRef(), p1, p2, p3, p4,
                     ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1), col);
}

void draw_photomode_controls(float s)
{
    auto px = [s](float v) { return v * s; };

    ImGui::Spacing();
    ImGui::Separator();

    ImGui::PushFont(g_fonts.semibold, px(11.0f));
    ImGui::TextColored(ImVec4(0.68f, 0.66f, 0.70f, 1.0f), "CONTROLS");
    ImGui::PopFont();

    ImGui::PushFont(g_fonts.regular, px(11.5f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.68f, 0.66f, 0.72f, 1.0f));
    ImGui::TextWrapped("Move: WASD, E/Q   Look: Mouse (RMB drag)");
    ImGui::TextWrapped("Speed: Shift/Ctrl/Wheel   Roll: Z/X   FOV: -/=");
    ImGui::TextWrapped("F5 Exit  \xC2\xB7  Tab Panel  \xC2\xB7  F6 Freeze  \xC2\xB7  F7 HUD  \xC2\xB7  R Reset");
    ImGui::PopStyleColor();

    if (ImGui::CollapsingHeader("All Controls (KB/M & Pad)")) {
        struct BindingRow {
            const char* action;
            const char* keys;
        };
        static constexpr BindingRow kKbmRows[] = {
            { "Toggle Free Cam", "F5" },
            { "Toggle Panel", "Tab" },
            { "Freeze World", "F6" },
            { "Hide Game HUD", "F7" },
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
            { "Toggle Free Cam", "L1 + D-Pad Left" },
            { "Toggle Panel", "Triangle" },
            { "Move", "Left Stick" },
            { "Look Around", "Right Stick" },
            { "Up / Down", "R2 / L2" },
            { "Faster / Slower", "R1 / L1" },
            { "Roll Left / Right", "D-Pad Left / Right" },
            { "Zoom FOV", "D-Pad Up / Down" },
        };

        auto draw_table = [&](const char* title, const char* id, const BindingRow* rows, int count) {
            ImGui::PushFont(g_fonts.semibold, px(11.5f));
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
        ImGui::PopStyleVar();
    }
    ImGui::PopFont();
}

void draw_photomode_panel(float W, float H, const Dod3FreeCamStatus& fc, Dod3PhotoPostFx& pfx)
{
    const float s = H / 720.0f;
    auto px = [s](float v) { return v * s; };

    const float margin = px(18);
    const float panel_w = px(332);
    const float max_h = std::max(px(260), H - margin * 2.0f);

    ImGui::SetNextWindowPos(ImVec2(W - panel_w - margin, margin), ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(panel_w, px(120)), ImVec2(panel_w, max_h));

    ImGui::PushFont(g_fonts.regular, px(13.0f));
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

    const ImGuiWindowFlags wf = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize;

    if (ImGui::Begin("##PhotomodePanel", nullptr, wf)) {
        Dod3PoseState pose{};
        dod3_freecam_get_pose_state(&pose);
        if (pose.catalog_generation != g_pose_catalog.generation) {
            if (dod3_freecam_get_pose_catalog(&g_pose_catalog, g_pose_catalog.generation)) {
                if (g_pose_set_filter >= (int)g_pose_catalog.sets.size()) g_pose_set_filter = -1;
            }
        }
        Dod3FaceState face{};
        dod3_freecam_get_face_state(&face);

        /* Header row */
        ImGui::PushFont(g_fonts.semibold, px(15.0f));
        ImGui::TextColored(ImVec4(0.94f, 0.30f, 0.34f, 1.0f), "PHOTOMODE");
        ImGui::PopFont();

        const float btn_close_w = px(26);
        const float btn_reset_w = px(72);
        ImGui::SameLine(ImGui::GetWindowWidth() - px(14) - btn_reset_w - btn_close_w - px(6));
        if (ImGui::Button("Reset All", ImVec2(btn_reset_w, 0))) {
            dod3_freecam_reset_postfx();
            dod3_freecam_reset_camera();
            dod3_freecam_pose_restore();
            dod3_freecam_face_restore();
            dod3_freecam_get_postfx(&pfx);
        }
        ImGui::SameLine();
        if (ImGui::Button("X", ImVec2(btn_close_w, 0))) dod3_freecam_set_panel_open(false);

        const bool has_pfx =
            pfx.dof_mode != 0 || pfx.bloom_mode != 0 || pfx.color_override || pfx.motion_blur_mode != 0;
        if (fc.frozen || fc.player_control || fc.cutscene || pose.active || face.active || has_pfx || pfx.logo_enabled) {
            ImDrawList* pdl = ImGui::GetWindowDrawList();
            const float f_pill = px(10.5f), ppx = px(6), ppy = px(2);
            auto status_pill = [&](const char* label, ImU32 bg, ImU32 fg, bool first) {
                if (!first) ImGui::SameLine(0, px(5));
                const ImVec2 sz = g_fonts.semibold->CalcTextSizeA(f_pill, FLT_MAX, 0, label);
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                const ImVec2 bsz(sz.x + ppx * 2, sz.y + ppy * 2);
                pdl->AddRectFilled(pos, pos + bsz, bg, px(4));
                pdl->AddText(g_fonts.semibold, f_pill, pos + ImVec2(ppx, ppy), fg, label);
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
            if (pfx.logo_enabled)
                status_pill("LOGO", IM_COL32(196, 30, 45, 220), IM_COL32(255, 255, 255, 245), first);
        }

        if (!fc.postfx_supported) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.69f, 0.31f, 1.0f));
            ImGui::TextWrapped("Post-FX controls require EBOOT 1.01.");
            ImGui::PopStyleColor();
        } else if (fc.postfx_globally_disabled) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.69f, 0.31f, 1.0f));
            ImGui::TextWrapped("Post-Processing is Off in Graphics Settings.");
            ImGui::PopStyleColor();
        }

        /* Presets grid */
        ImGui::Spacing();
        ImGui::PushFont(g_fonts.semibold, px(12.0f));
        ImGui::TextColored(ImVec4(0.68f, 0.66f, 0.70f, 1.0f), "PRESETS");
        ImGui::PopFont();

        const char* kPresetNames[6] = { "Default", "Clean", "Portrait", "Noir", "Dreamy", "Vibrant" };
        const float col_w = (ImGui::GetContentRegionAvail().x - px(12)) / 3.0f;
        for (int i = 0; i < 6; i++) {
            if (i % 3 != 0) ImGui::SameLine(0, px(6));
            const bool cur = (pfx.active_preset == i);
            if (cur) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.77f, 0.12f, 0.18f, 0.88f));
            if (ImGui::Button(kPresetNames[i], ImVec2(col_w, 0)) && fc.postfx_supported) {
                dod3_freecam_apply_preset(i);
                dod3_freecam_get_postfx(&pfx);
            }
            if (cur) ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        bool pfx_dirty = false;

        if (ImGui::BeginTabBar("##PhotoTabs")) {
            /* ---- Camera & Framing --------------------------------------- */
            if (ImGui::BeginTabItem("Camera")) {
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
                if (ImGui::Checkbox("Freeze World (F6)", &frozen)) dod3_freecam_set_frozen(frozen);
                ImGui::SameLine();
                bool pctrl = fc.player_control;
                if (ImGui::Checkbox("Player Control", &pctrl)) dod3_freecam_set_player_control(pctrl);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                    ImGui::SetTooltip("Unfreezes the world and routes keyboard/pad input to your character while keeping the camera fixed.");

                bool hud_hidden = fc.hud_hidden;
                if (ImGui::Checkbox("Hide Game HUD (F7)", &hud_hidden)) dod3_freecam_set_hud_hidden(hud_hidden);
                ImGui::SameLine();
                if (ImGui::Button("Reset Camera (R)")) dod3_freecam_reset_camera();

                ImGui::Separator();
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::Combo("Grid", &pfx.grid_mode, "Off\0Rule of Thirds\0Golden Ratio\0Crosshair\0"))
                    pfx_dirty = true;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::Combo("Letterbox", &pfx.letterbox_mode,
                                 "Off\0" "2.35:1 Cinema\0" "1.85:1 Wide\0" "1:1 Square\0" "4:5 Portrait\0"))
                    pfx_dirty = true;
                if (ImGui::Checkbox("Hide Screen Blood", &pfx.hide_blood)) pfx_dirty = true;
                ImGui::EndTabItem();
            }

            /* ---- Pose (Character Animation) ----------------------------- */
            if (ImGui::BeginTabItem("Pose")) {
                if (!pose.supported) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.69f, 0.31f, 1.0f));
                    ImGui::TextWrapped("Pose controls require EBOOT 1.01.");
                    ImGui::PopStyleColor();
                } else if (!pose.available || g_pose_catalog.anims.empty()) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.70f, 0.69f, 0.74f, 1.0f));
                    ImGui::TextWrapped("No character animations available in this view.");
                    ImGui::PopStyleColor();
                    if (ImGui::Button("Refresh##PoseEmptyRefresh")) dod3_freecam_pose_refresh();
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
                    if (ImGui::Button("Restore Game Pose")) dod3_freecam_pose_restore();
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (ImGui::Button("Refresh##PoseRefresh")) dod3_freecam_pose_refresh();

                    ImGui::Spacing();
                    ImGui::Separator();

                    /* Playback & timeline controls */
                    ImGui::BeginDisabled(!pose.active);
                    if (ImGui::Button(pose.playing ? "Pause##PosePlay" : "Play##PosePlay", ImVec2(px(58), 0)))
                        dod3_freecam_pose_set_playing(!pose.playing);
                    ImGui::SameLine(0, px(5));
                    if (ImGui::Button("-1f##PoseStepBack")) {
                        dod3_freecam_pose_set_playing(false);
                        dod3_freecam_pose_set_time(std::max(0.0f, pose.time - (1.0f / 30.0f)));
                    }
                    ImGui::SameLine(0, px(4));
                    if (ImGui::Button("+1f##PoseStepFwd")) {
                        dod3_freecam_pose_set_playing(false);
                        const float max_t = pose.duration > 0.0f ? pose.duration : 0.0f;
                        dod3_freecam_pose_set_time(std::min(max_t, pose.time + (1.0f / 30.0f)));
                    }
                    ImGui::SameLine(0, px(8));
                    bool looping = pose.looping;
                    if (ImGui::Checkbox("Loop##PoseLoop", &looping)) dod3_freecam_pose_set_looping(looping);

                    const float max_dur = pose.duration > 0.001f ? pose.duration : 0.001f;
                    float cur_t = std::clamp(pose.time, 0.0f, max_dur);
                    char t_fmt[48];
                    snprintf(t_fmt, sizeof(t_fmt), "%.2fs / %.2fs", (double)cur_t, (double)pose.duration);
                    ImGui::SetNextItemWidth(-px(52));
                    if (ImGui::SliderFloat("Time##PoseTime", &cur_t, 0.0f, max_dur, t_fmt))
                        dod3_freecam_pose_set_time(cur_t);

                    float spd = pose.speed;
                    ImGui::SetNextItemWidth(-px(92));
                    if (ImGui::SliderFloat("Speed##PoseSpeed", &spd, 0.05f, 2.0f, "%.2fx"))
                        dod3_freecam_pose_set_speed(spd);
                    ImGui::SameLine();
                    if (ImGui::Button("1x##PoseSpeedReset")) dod3_freecam_pose_set_speed(1.0f);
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
                        dod3_freecam_pose_select(filtered[next_p]);
                    }
                    ImGui::SameLine(0, px(6));
                    if (ImGui::Button("Next >##PoseNext", ImVec2(px(68), 0)) && total_f > 0) {
                        const int next_p = (filtered_pos < 0 || filtered_pos + 1 >= total_f) ? 0 : (filtered_pos + 1);
                        dod3_freecam_pose_select(filtered[next_p]);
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
                                if (ImGui::Selectable(e.name, is_sel)) dod3_freecam_pose_select(idx);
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
            if (ImGui::BeginTabItem("Face")) {
                if (!face.supported) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.69f, 0.31f, 1.0f));
                    ImGui::TextWrapped("Face controls require EBOOT 1.01.");
                    ImGui::PopStyleColor();
                } else if (!face.available) {
                    ImGui::TextColored(ImVec4(0.68f, 0.68f, 0.72f, 1.0f),
                                       "No facial rig or morph targets loaded for the current character.");
                    if (ImGui::Button("Refresh##FaceEmptyRefresh")) dod3_freecam_face_refresh();
                } else {
                    static const char* kFacePresetNames[DOD3_FACE_PRESET_COUNT] = {
                        "Neutral", "Smile", "Smirk", "Happy", "Angry",
                        "Sad", "Surprised", "Disgusted", "Shout", "Serene"
                    };
                    Dod3FaceParams fp = face.params;
                    bool face_dirty = false;
                    const char* cur_label =
                        (fp.preset >= 0 && fp.preset < DOD3_FACE_PRESET_COUNT) ? kFacePresetNames[fp.preset] : "Neutral";

                    ImGui::TextColored(ImVec4(0.66f, 0.65f, 0.70f, 1.0f), "Expression:");
                    ImGui::SameLine();
                    ImGui::TextColored(face.active ? ImVec4(0.95f, 0.56f, 0.72f, 1.0f)
                                                   : ImVec4(0.86f, 0.86f, 0.89f, 1.0f),
                                       "%s", cur_label);

                    ImGui::BeginDisabled(!face.active);
                    if (ImGui::Button("Restore Game Face")) dod3_freecam_face_restore();
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (ImGui::Button("Refresh##FaceRefresh")) dod3_freecam_face_refresh();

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
                            if (ImGui::Button(id_buf, ImVec2(col_w, px(24)))) {
                                dod3_freecam_face_apply_preset(i);
                            }
                            if (is_sel) ImGui::PopStyleColor(2);
                        }

                        ImGui::Spacing();
                        float intensity_pct = fp.intensity * 100.0f;
                        ImGui::BeginDisabled(fp.preset == DOD3_FACE_NEUTRAL);
                        ImGui::SetNextItemWidth(-px(95));
                        if (ImGui::SliderFloat("Intensity", &intensity_pct, 0.0f, 100.0f, "%.0f%%")) {
                            fp.intensity = intensity_pct / 100.0f;
                            face_dirty = true;
                        }
                        ImGui::EndDisabled();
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

                    if (face_dirty) dod3_freecam_set_face_params(fp);
                }
                ImGui::EndTabItem();
            }

            /* ---- Depth of Field ----------------------------------------- */
            if (ImGui::BeginTabItem("DOF")) {
                ImGui::BeginDisabled(!fc.postfx_supported);
                const int old_mode = pfx.dof_mode;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::Combo("DOF Mode", &pfx.dof_mode, "Game Default\0Off\0Manual\0")) {
                    if (old_mode != 2 && pfx.dof_mode == 2) {
                        Dod3PhotoSceneSnapshot snap{};
                        const bool has_snap = dod3_freecam_scene_snapshot(&snap);
                        if (fc.pawn_distance > 0.0f) pfx.dof_focus_dist = fc.pawn_distance;
                        else if (has_snap) pfx.dof_focus_dist = snap.dof_focus_dist;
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
                        if (dod3_freecam_focus_character(&d)) pfx.dof_focus_dist = d;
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
            if (ImGui::BeginTabItem("Bloom")) {
                ImGui::BeginDisabled(!fc.postfx_supported);
                const int old_mode = pfx.bloom_mode;
                ImGui::SetNextItemWidth(-px(95));
                if (ImGui::Combo("Bloom Mode", &pfx.bloom_mode, "Game Default\0Off\0Manual\0")) {
                    if (old_mode != 2 && pfx.bloom_mode == 2) {
                        Dod3PhotoSceneSnapshot snap{};
                        if (dod3_freecam_scene_snapshot(&snap)) {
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
            if (ImGui::BeginTabItem("Color")) {
                ImGui::BeginDisabled(!fc.postfx_supported);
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
                    ImGui::SetTooltip("Blends the area's built-in color grading & LUT (100%% = original, 0%% = neutral).");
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
            if (ImGui::BeginTabItem("Logo")) {
                if (ImGui::Checkbox("Show Logo", &pfx.logo_enabled)) pfx_dirty = true;

                ImGui::Spacing();
                ImGui::PushFont(g_fonts.semibold, px(11.5f));
                ImGui::TextColored(ImVec4(0.68f, 0.66f, 0.70f, 1.0f), "TRANSFORM PRESETS");
                ImGui::PopFont();

                static constexpr const char* kLogoPresetNames[9] = {
                    "Top Left",     "Top Center",    "Top Right",
                    "Bottom Left",  "Bottom Center", "Bottom Right",
                    "Center Hero",  "Tilted Left",   "Vertical Edge",
                };
                const float lcol_w = (ImGui::GetContentRegionAvail().x - px(12)) / 3.0f;
                for (int i = 0; i < 9; i++) {
                    if (i % 3 != 0) ImGui::SameLine(0, px(6));
                    const bool cur = pfx.logo_enabled && (pfx.logo_preset == i);
                    if (cur) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.77f, 0.12f, 0.18f, 0.88f));
                    if (ImGui::Button(kLogoPresetNames[i], ImVec2(lcol_w, 0))) {
                        dod3_freecam_apply_logo_preset(i);
                        dod3_freecam_get_postfx(&pfx);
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
                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
        }

        draw_photomode_controls(s);

        if (pfx_dirty) dod3_freecam_set_postfx(pfx);
    }
    ImGui::End();

    ImGui::PopStyleColor(17);
    ImGui::PopStyleVar(7);
    ImGui::PopFont();
}

void overlay_frame(const rsx_overlay_frame* f, void*)
{
    if (f->api != RSX_OVERLAY_D3D12 || !f->width || !f->height) return;
    Dod3FreeCamStatus fc{};
    const bool fc_ok = dod3_freecam_status(&fc);
    Dod3PhotoPostFx pfx{};
    if (fc_ok && fc.active) dod3_freecam_get_postfx(&pfx);

    const bool show_panel = fc_ok && fc.active && fc.overlay_enabled && fc.panel_open;
    const bool show_letterbox = fc_ok && fc.active && pfx.letterbox_mode != 0;
    const bool show_grid = fc_ok && fc.active && fc.panel_open && pfx.grid_mode != 0;
    const bool show_logo = fc_ok && fc.active && pfx.logo_enabled;

    bool has_toast = g_showing;
    if (!has_toast) {
        std::lock_guard<std::mutex> lk(g_mu);
        has_toast = !g_queue.empty();
    }
    /* nothing showing and nothing waiting: no frame of ours at all */
    if (!has_toast && !show_panel && !show_letterbox && !show_grid && !show_logo) {
        if (g_ctx && g_prev_interactive) {
            ImGui::SetCurrentContext(g_ctx);
            ImGuiIO& io = ImGui::GetIO();
            io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
            io.AddMouseButtonEvent(0, false);
            io.AddMouseButtonEvent(1, false);
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        }
        g_prev_interactive = false;
        g_rmb_dragging = false;
        g_prev_rmb = false;
        return;
    }
    if (!layer_ready(f)) return;
    ImGuiIO& io = ImGui::GetIO();
    const auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - g_last).count();
    g_last = now;
    dt = std::clamp(dt, 1.0f / 1000, 0.25f);   /* a long load does not skip the slide */
    g_clock += dt;
    io.DeltaTime = dt;
    io.DisplaySize = ImVec2((float)f->width, (float)f->height);

    if (show_panel) {
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        if (fg) GetWindowThreadProcessId(fg, &pid);
        if (fg && pid == GetCurrentProcessId()) {
            if (!g_prev_interactive) PostMessageA(fg, WM_SETCURSOR, (WPARAM)fg, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
            POINT pt{};
            RECT rc{};
            GetCursorPos(&pt);
            ScreenToClient(fg, &pt);
            GetClientRect(fg, &rc);
            const float cw = (float)std::max<LONG>(1, rc.right - rc.left);
            const float ch = (float)std::max<LONG>(1, rc.bottom - rc.top);
            const float mx = (float)pt.x * (float)f->width / cw;
            const float my = (float)pt.y * (float)f->height / ch;
            io.AddMousePosEvent(mx, my);
            const bool lmb = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
            const bool rmb = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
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
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
        if (g_prev_interactive) {
            io.AddMouseButtonEvent(0, false);
            io.AddMouseButtonEvent(1, false);
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        }
        g_rmb_dragging = false;
        g_prev_rmb = false;
    }
    g_prev_interactive = show_panel;

    if (!g_showing) {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_queue.empty()) {
            g_cur = std::move(g_queue.front());
            g_queue.pop_front();
            g_showing = true;
            g_cur_at = g_clock;
            g_cur_tex = nullptr;
        }
    }
    ImGui_ImplDX12_NewFrame();
    ImGui::NewFrame();
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    if (show_letterbox) draw_letterbox(bg, io.DisplaySize.x, io.DisplaySize.y, pfx.letterbox_mode);
    if (show_logo) draw_logo(bg, io.DisplaySize.x, io.DisplaySize.y, pfx);
    if (show_grid) draw_composition_grid(bg, io.DisplaySize.x, io.DisplaySize.y, pfx.grid_mode);

    ImDrawList* dl = ImGui::GetForegroundDrawList();
    if (g_showing) {
        if (!g_cur.rgba.empty() && !g_cur_tex) {
            auto it = g_icons.find(g_cur.key);
            if (it == g_icons.end() && g_icons.size() < (size_t)kSrvHeapSize - 8)
                it = g_icons.emplace(g_cur.key, art_texture(g_cur.rgba, g_cur.w, g_cur.h)).first;
            if (it != g_icons.end()) g_cur_tex = it->second;
        }
        const float t = (float)(g_clock - g_cur_at);
        float in = 1.0f;
        if (t < kIn) in = ease_out(t / kIn);
        else if (t > kIn + kHold) in = 1.0f - ease_out((t - kIn - kHold) / kOut);
        draw_toast(dl, io.DisplaySize.x, io.DisplaySize.y, std::clamp(in, 0.0f, 1.0f));
        if (t >= kIn + kHold + kOut) g_showing = false;   /* the next one, if any, from the next frame */
    }
    if (show_panel) draw_photomode_panel(io.DisplaySize.x, io.DisplaySize.y, fc, pfx);

    ImGui::Render();
    ID3D12GraphicsCommandList* list = (ID3D12GraphicsCommandList*)f->list;
    list->SetDescriptorHeaps(1, &g_heap);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), list);
}
#endif

}  // namespace

void dod3_overlay_install()
{
    const char* e = getenv("DOD3_TROPHY_POPUPS");
    const bool popups = !(e && e[0] == '0');
    const char* fe = getenv("DOD3_FREECAM");
    const bool fc = !(fe && strcmp(fe, "0") == 0);
    trophy_host_set_listener(on_unlock, popups ? (void*)1 : nullptr);
#ifdef _WIN32
    if (popups || fc) rsx_overlay_set(overlay_frame, nullptr);
#endif
}
