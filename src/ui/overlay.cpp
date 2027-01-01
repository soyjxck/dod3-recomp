/* The in-game layer, the trophy pop-up and the game's message dialogs (ui/overlay.h). */
#ifndef NOMINMAX
#define NOMINMAX   /* windows.h (through the renderer's headers) would make max() a macro */
#endif
#include "ui/overlay.h"
#include "patches/song_chart.h"    /* where a note sits on the final song's lane */
#include "patches/song_prompts.h"  /* the lane's notes this frame */
#include "photomode/photomode.h"
#include "kernel/achievements.h"

#include "trophy_host.h"     /* ps3recomp: the unlocks, as the game makes them */
#include "msgdialog_host.h"  /* ps3recomp: the message dialogs the game opens */
#include "lang.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(__linux__) && !defined(PS3RECOMP_HOST_CONSOLE)
#include <SDL3/SDL.h>   /* the message box, where the layer cannot draw a dialog */
#endif
#include "ui/overlay_vulkan.h"   /* DOD3_OVERLAY_VK: the layer over the Vulkan engine (every platform but macOS) */
#include "input/kbm.h"   /* Esc for the shader bar */

/* The layer itself: Direct3D 12 on Windows, Metal on macOS (overlay_metal.mm),
 * Vulkan on Linux, Android, the consoles and Windows' Vulkan renderer
 * (overlay_vulkan.cpp). */
#if defined(_WIN32) || defined(__APPLE__) || defined(DOD3_OVERLAY_VK)
#define DOD3_OVERLAY_LAYER 1
#include "ui/look.h"
#ifdef __ANDROID__
#include "os/android/touchpad/touchpad_bridge.h"   /* the drawer's text, in the port's fonts */
#endif
#include "ui/warmup_bar.h"
#include "rsx_draw_engine.h"   /* rsx_overlay_set */
#include "util.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <map>

namespace dod3setup {
bool png_rgba(const std::vector<uint8_t>& file, std::vector<uint8_t>* rgba, int* w, int* h);   /* ui/png.cpp */
}
#endif
#include "ui/photomode_ui.h"
#ifdef DOD3_PHOTOMODE_PANEL
#define DOD3_OVERLAY_PHOTOMODE 1   /* the photo mode's panel: every layer, worked by the mouse or the pad */
#endif
#ifdef _WIN32
#include "backends/imgui_impl_dx12.h"
#include <d3d12.h>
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
    dod3_achievements_trophy(e->id, e->preview != 0);   /* RecompLauncher, when it started the game */
    /* RecompLauncher shows its own pop-up for the trophies in its list (all
     * but the platinum) */
    if (!popups || (e->id != 0 && dod3_achievements_quiet())) return;
    Toast t;
    t.key = std::string(e->np_comm_id) + ":" + std::to_string(e->id);
    t.name = e->name;
    t.detail = e->detail;
    t.grade = e->grade;
#ifdef DOD3_OVERLAY_LAYER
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

/* ---- the game's message dialogs (ps3recomp msgdialog_host.h) ----------------
 * The console's system software draws them over the game; the HLE draws
 * nothing and answers them in the player's place. Each is logged here
 * ([msgdialog]) and drawn by the layer: one without buttons that the player
 * cannot cancel -- what the game opens when it stops, on a disc read error --
 * stays until the game takes it down, which for an error it never does, as on
 * the console; so does one with a progress bar; any other shows for a few
 * seconds, with the answer the HLE gave under it. Where the layer does not
 * draw one that stays (the Vulkan layer with DOD3_VULKAN_LAYER=0, or no frame
 * yet), it goes into the system's message box three seconds after
 * it opened, on Windows, Linux and Android (DOD3_MSGDIALOG_BOX=0 leaves the
 * box out: tests); on the consoles the log alone has it then. The layer draws
 * on Direct3D 12, Metal and Vulkan. */

/* cellMsgDialog.h's type bits and buttons */
constexpr uint32_t kDlgButtons = 0x30, kDlgYesNo = 0x10, kDlgOk = 0x20, kDlgNoCancel = 0x80, kDlgBars = 0x3000;
constexpr int32_t kAnsNone = -1, kAnsWaits = 0, kAnsNo = 2;   /* (1 is yes, or OK) */

struct Dialog {
    uint64_t serial = 0;   /* the dialogs opened so far */
    bool up = false;       /* opened and not taken down */
    bool drawn = false;    /* the layer has drawn it */
    uint32_t type = 0;
    int32_t answered = kAnsWaits;
    std::string text;
    std::string bar_text[2];
    uint32_t bar_pct[2] = {};
};
std::mutex g_dlg_mu;
Dialog g_dlg;

/* Does it stay until the game takes it down: it waits for the game (a
 * progress bar), or it has no buttons and the player could not cancel it. */
bool dialog_stays(uint32_t type, int32_t answered)
{
    return answered == kAnsWaits || (answered == kAnsNone && (type & kDlgNoCancel));
}

/* For the log: what kind of dialog, and what became of it. */
const char* dialog_kind(uint32_t type, int32_t answered)
{
    if (answered == kAnsWaits)
        return (type & kDlgBars) ? "a progress bar, up until the game closes it"
                                 : "no buttons, up until the game closes it";
    if ((type & kDlgButtons) == kDlgYesNo) return answered == kAnsNo ? "yes/no, answered no" : "yes/no, answered yes";
    if ((type & kDlgButtons) == kDlgOk) return "OK, answered OK";
    return (type & kDlgNoCancel) ? "no buttons and no cancel: kept on the screen until the game takes it down"
                                 : "no buttons, answered at once";
}

/* The dialog in the system's message box, if it is still up and the layer has
 * not drawn it three seconds after it opened. */
void dialog_box_later(uint64_t serial)
{
#if defined(_WIN32) || (defined(__linux__) && !defined(PS3RECOMP_HOST_CONSOLE))
    const char* e = getenv("DOD3_MSGDIALOG_BOX");
    const bool box = !(e && e[0] == '0');
    std::thread([serial, box] {
        std::this_thread::sleep_for(std::chrono::seconds(3));
        std::string text;
        {
            std::lock_guard<std::mutex> lk(g_dlg_mu);
            if (!g_dlg.up || g_dlg.serial != serial || g_dlg.drawn) return;
            text = g_dlg.text;
        }
        fprintf(stderr, "[msgdialog] the in-game layer has not drawn it (none yet, or DOD3_VULKAN_LAYER=0): %s\n",
                box ? "shown in a message box" : "no message box (DOD3_MSGDIALOG_BOX=0)");
        fflush(stderr);
        if (!box) return;
#ifdef _WIN32
        /* over the game's window: owned by it */
        struct Find {
            HWND hwnd = nullptr;
            static BOOL CALLBACK each(HWND h, LPARAM p)
            {
                DWORD pid = 0;
                char cls[64] = "";
                GetWindowThreadProcessId(h, &pid);
                if (pid != GetCurrentProcessId() || !IsWindowVisible(h)) return TRUE;
                if (GetClassNameA(h, cls, sizeof cls) && !strcmp(cls, "ConsoleWindowClass")) return TRUE;
                ((Find*)p)->hwnd = h;
                return FALSE;
            }
        } find;
        EnumWindows(Find::each, (LPARAM)&find);
        const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
        std::wstring w(n > 0 ? (size_t)n : 1, L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, w.data(), n);
        MessageBoxW(find.hwnd, w.c_str(), L"Drakengard 3 Recompiled", MB_OK | MB_ICONERROR);
#else
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Drakengard 3 Recompiled", text.c_str(), nullptr);
#endif
    }).detach();
#else
    (void)serial;
#endif
}

void on_dialog(const MsgDialogHostEvent* e, void*)
{
    uint64_t box = 0;
    {
        std::lock_guard<std::mutex> lk(g_dlg_mu);
        if (e->event == MSGDIALOG_HOST_OPEN) {
            const uint64_t serial = g_dlg.serial + 1;
            g_dlg = Dialog();
            g_dlg.serial = serial;
            g_dlg.up = true;
            g_dlg.type = e->type;
            g_dlg.answered = e->answered;
            g_dlg.text = e->text ? e->text : "";
            fprintf(stderr, "[msgdialog] the game shows: \"%s\" (type 0x%02X: %s)\n", g_dlg.text.c_str(),
                    (unsigned)e->type, dialog_kind(e->type, e->answered));
            if (dialog_stays(e->type, e->answered)) box = serial;
        } else if (e->event == MSGDIALOG_HOST_PROGRESS) {
            if (!g_dlg.up || e->bar > 1) return;
            if (e->text && g_dlg.bar_text[e->bar] != e->text) {
                g_dlg.bar_text[e->bar] = e->text;
                fprintf(stderr, "[msgdialog] its progress bar %u: \"%s\"\n", e->bar, e->text);
            }
            g_dlg.bar_pct[e->bar] = e->percent;
        } else if (e->event == MSGDIALOG_HOST_CLOSE) {
            if (!g_dlg.up) return;
            g_dlg.up = false;
            fprintf(stderr, "[msgdialog] %s\n",
                    e->by_title ? "the game took its dialog down" : "the dialog was dismissed after its grace period");
        }
    }
    if (box) dialog_box_later(box);
}

#ifdef DOD3_OVERLAY_LAYER
using namespace dod3setup::look;

/* ---- the layer: ImGui on the renderer's thread ---------------------------- */

/* the trophies' icons kept as textures, never freed, at most: over Vulkan its
 * descriptor pool's 64 less the font atlas's (overlay_vulkan.cpp); over
 * Direct3D 12 the heap's less a few for the atlas */
#ifdef _WIN32
constexpr int kSrvHeapSize = 160;   /* (Direct3D 12) the font atlas and every icon */
#endif
bool g_vk;   /* the Vulkan layer is the one drawing (Windows has both) */
size_t icons_max()
{
#ifdef _WIN32
    if (!g_vk) return kSrvHeapSize - 8;
#endif
    return 48;
}
/* Over Vulkan, DOD3_VULKAN_LAYER=0 keeps the bar alone, and the layer goes
 * once it is over (dod3_overlay_install). */
bool g_bar_only;

ImGuiContext* g_ctx;
Fonts g_fonts;
#ifdef _WIN32
ID3D12DescriptorHeap* g_heap;
UINT g_inc;
std::vector<int> g_free;
DXGI_FORMAT g_fmt = DXGI_FORMAT_UNKNOWN;
#endif
bool g_failed;
std::chrono::steady_clock::time_point g_last;

/* the showing pop-up */
bool g_showing;
Toast g_cur;
ImTextureData* g_cur_tex;
double g_cur_at;
double g_clock;
std::map<std::string, ImTextureData*> g_icons;

const float kIn = 0.35f, kHold = 5.6f, kOut = 0.40f;

/* ---- the performance read-out (DOD3_PERF_OVERLAY) ---- */

std::atomic<int> g_perf{ 0 };               /* 0 off, 1 the frame rate, 2 with the frame times and their graph */
float g_times[180];       /* the last frames' times, in ms, as a ring */
int g_time_next, g_time_count;
double g_stats_at = -1;   /* when the numbers shown were worked out */
float g_fps, g_ms, g_worst;

/* a frame presented `ms` after the one before */
void perf_frame(float ms)
{
    g_times[g_time_next] = ms;
    g_time_next = (g_time_next + 1) % (int)(sizeof g_times / sizeof g_times[0]);
    if (g_time_count < (int)(sizeof g_times / sizeof g_times[0])) g_time_count++;
    if (g_clock - g_stats_at < 0.25) return;   /* the numbers change four times a second: readable */
    g_stats_at = g_clock;
    /* the mean of the last half second's frames, and the longest of all kept */
    const int cap = (int)(sizeof g_times / sizeof g_times[0]);
    float sum = 0, worst = 0;
    int n = 0;
    for (int i = 1; i <= g_time_count; i++) {
        const float t = g_times[(g_time_next - i + cap) % cap];
        worst = std::max(worst, t);
        if (sum < 500.0f) {
            sum += t;
            n++;
        }
    }
    g_ms = n ? sum / (float)n : 0;
    g_fps = g_ms > 0 ? 1000.0f / g_ms : 0;
    g_worst = worst;
}

void draw_perf(ImDrawList* dl, float H)
{
    /* one strip at the top left, 34 design units high: the game's HUD starts
     * below it (the health bars at about 60), and its menus' hint line is at
     * the bottom */
    const float s = H / 720.0f;
    auto px = [s](float v) { return v * s; };
    char fps[32], ms[48];
    snprintf(fps, sizeof fps, "%.0f", g_fps);
    snprintf(ms, sizeof ms, "%.1f ms  \xC2\xB7  max %.1f", g_ms, g_worst);
    const bool full = g_perf > 1;
    const ImVec2 fs = g_fonts.display->CalcTextSizeA(px(20), FLT_MAX, 0, fps);
    const ImVec2 us = g_fonts.semibold->CalcTextSizeA(px(10.5f), FLT_MAX, 0, "FPS");
    const ImVec2 ts = g_fonts.regular->CalcTextSizeA(px(11.5f), FLT_MAX, 0, ms);
    const float pad = px(10), gap = px(12), gw = px(110), gh = px(20), h = px(34);
    const float w = pad + fs.x + px(5) + us.x + (full ? gap + ts.x + gap + gw : 0) + pad;
    const ImVec2 p0(px(14), px(12)), p1(p0.x + w, p0.y + h);
    dl->AddRectFilled(p0, p1, IM_COL32(12, 12, 16, 170), px(9));
    float x = p0.x + pad;
    const float cy = p0.y + h / 2;
    dl->AddText(g_fonts.display, px(20), ImVec2(x, cy - fs.y / 2), kText, fps);
    x += fs.x + px(5);
    dl->AddText(g_fonts.semibold, px(10.5f), ImVec2(x, cy + fs.y / 2 - us.y - px(3)), kDim, "FPS");
    if (!full) return;
    x += us.x + gap;
    dl->AddText(g_fonts.regular, px(11.5f), ImVec2(x, cy - ts.y / 2), kDim, ms);
    x += ts.x + gap;
    /* the frame times, the newest at the right; the scale holds 33.3 ms, or the longest kept if more */
    const ImVec2 g0(x, cy - gh / 2), g1(x + gw, cy + gh / 2);
    dl->AddRectFilled(g0, g1, IM_COL32(255, 255, 255, 12), px(4));
    const int cap = (int)(sizeof g_times / sizeof g_times[0]);
    const float top = std::max(33.4f, g_worst);
    const float line16 = g1.y - gh * (16.67f / top);
    dl->AddLine(ImVec2(g0.x, line16), ImVec2(g1.x, line16), IM_COL32(255, 255, 255, 40));   /* 60 fps */
    const float step = gw / (float)(cap - 1);
    ImVec2 prev;
    for (int i = 0; i < g_time_count; i++) {
        const float t = g_times[(g_time_next - 1 - i + 2 * cap) % cap];
        const ImVec2 pt(g1.x - step * (float)i, g1.y - gh * std::min(1.0f, t / top));
        if (i) dl->AddLine(prev, pt, kAccentHi, std::max(1.0f, px(1.2f)));
        prev = pt;
    }
}

/* The ImGui context, its look and fonts, the first time; made current. Every
 * renderer's layer. */
bool context_ready()
{
    if (g_failed) return false;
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
        g_last = std::chrono::steady_clock::now();
    }
    ImGui::SetCurrentContext(g_ctx);
    return true;
}

#ifdef _WIN32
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
    if (!g_heap) {
        if (!context_ready()) return false;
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
#endif   /* _WIN32: the Direct3D 12 heap and backend */

/* `t` cut to at most `lines` lines of `wrap` pixels, an ellipsis at the end if it was cut */
std::string fit(ImFont* font, float size, const std::string& t, float wrap, int lines)
{
    const char* s = t.c_str();
    const char* end = s + t.size();
    const char* p = s;
    for (int l = 0; l < lines && p < end; l++) {
        const char* e = font->CalcWordWrapPosition(size, p, end, wrap);
        if (e == p) e = p + 1;
        while (e < end && ((unsigned char)*e & 0xc0) == 0x80) ++e;
        if (l == lines - 1 && e < end) {   /* the last line, with more after it */
            std::string last(p, e);
            while (!last.empty() && font->CalcTextSizeA(size, FLT_MAX, 0, (last + "\xE2\x80\xA6").c_str()).x > wrap)
            {
                size_t cut = last.size() - 1;
                while (cut && ((unsigned char)last[cut] & 0xc0) == 0x80) --cut;
                last.resize(cut);
            }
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
    const char* kind = g_cur.grade == 'P' ? dod3::tr("PLATINUM TROPHY")
                       : g_cur.grade == 'G' ? dod3::tr("GOLD TROPHY")
                       : g_cur.grade == 'S' ? dod3::tr("SILVER TROPHY")
                                            : dod3::tr("BRONZE TROPHY");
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
    for (const char* c = kind; *c;) {   /* space UTF-8 characters, not bytes */
        const char* end = c + 1;
        while (((unsigned char)*end & 0xc0) == 0x80) ++end;
        dl->AddText(g_fonts.semibold, px(11.5f), ImVec2(kx, ty + px(1.5f)), alpha(gc, a), c, end);
        kx += g_fonts.semibold->CalcTextSizeA(px(11.5f), FLT_MAX, 0, c, end).x + px(1.1f);
        c = end;
    }
    ty += px(15) + px(4);
    dl->AddText(g_fonts.semibold, px(17), ImVec2(tx, ty), alpha(kText, a), name.c_str(), nullptr, tx_w);
    ty += ns.y + px(3);
    if (!detail.empty()) dl->AddText(g_fonts.regular, px(13), ImVec2(tx, ty), alpha(kDim, a), detail.c_str(), nullptr, tx_w);
}

/* ---- the game's message dialog, as the console draws one ---- */

const float kDlgIn = 0.25f, kDlgHold = 6.0f, kDlgOut = 0.4f;
uint64_t g_dlg_serial;     /* the dialog being drawn */
uint64_t g_dlg_done;       /* a dialog whose time on the screen is over */
double g_dlg_at;           /* when the layer first drew it */

/* `t` in lines of at most `wrap` pixels: its own line breaks, then the words that fit */
std::vector<std::string> wrap_lines(ImFont* font, float size, const std::string& t, float wrap)
{
    std::vector<std::string> out;
    size_t at = 0;
    while (at <= t.size()) {
        size_t nl = t.find('\n', at);
        if (nl == std::string::npos) nl = t.size();
        const char* p = t.c_str() + at;
        const char* end = t.c_str() + nl;
        if (p == end) out.emplace_back();
        while (p < end) {
            const char* e = font->CalcWordWrapPosition(size, p, end, wrap);
            if (e == p) e = p + 1;
        while (e < end && ((unsigned char)*e & 0xc0) == 0x80) ++e;
            std::string line(p, e);
            while (!line.empty() && line.back() == ' ') line.pop_back();
            out.push_back(line);
            p = e;
            while (p < end && *p == ' ') p++;
        }
        at = nl + 1;
    }
    while (!out.empty() && out.back().empty()) out.pop_back();
    return out;
}

/* Is there a dialog to draw (any thread but the game's is fine) */
bool dialog_pending()
{
    std::lock_guard<std::mutex> lk(g_dlg_mu);
    return g_dlg.up && g_dlg.serial != g_dlg_done;
}

/* The dialog to draw this frame and how far it is faded in; false when there is none. */
bool dialog_now(Dialog* d, float* in)
{
    std::lock_guard<std::mutex> lk(g_dlg_mu);
    if (!g_dlg.up || g_dlg.serial == g_dlg_done) return false;
    if (g_dlg.serial != g_dlg_serial) {
        g_dlg_serial = g_dlg.serial;
        g_dlg_at = g_clock;
    }
    const float t = (float)(g_clock - g_dlg_at);
    *in = t < kDlgIn ? ease_out(t / kDlgIn) : 1.0f;
    if (!dialog_stays(g_dlg.type, g_dlg.answered)) {
        if (t >= kDlgIn + kDlgHold + kDlgOut) {
            g_dlg_done = g_dlg.serial;
            return false;
        }
        if (t > kDlgIn + kDlgHold) *in = 1.0f - ease_out((t - kDlgIn - kDlgHold) / kDlgOut);
    }
    if (!g_dlg.drawn) {
        g_dlg.drawn = true;
        fprintf(stderr, "[msgdialog] drawn in the in-game layer\n");
    }
    *d = g_dlg;
    return true;
}

void draw_dialog(ImDrawList* dl, float W, float H, const Dialog& d, float a)
{
    const float s = H / 720.0f;
    auto px = [s](float v) { return v * s; };
    const bool stays = dialog_stays(d.type, d.answered);
    /* the game dimmed under a dialog that stays, as the console does */
    if (stays) dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, (int)(120 * a)));
    const float w = std::min(W - px(60), px(620)), pad = px(30), fs = px(19), lh = fs * 1.38f;
    const float tw = w - pad * 2;
    const std::vector<std::string> lines = wrap_lines(g_fonts.regular, fs, d.text, tw);
    const int bars = (d.type & kDlgBars) == 0x2000 ? 2 : (d.type & kDlgBars) == 0x1000 ? 1 : 0;
    std::string note;   /* the answer the HLE gave in the player's place */
    if ((d.type & kDlgButtons) == kDlgYesNo && d.answered != kAnsWaits)
        note = dod3::trf("Answered for you: {1}", d.answered == kAnsNo ? dod3::tr("No") : dod3::tr("Yes"));
    else if ((d.type & kDlgButtons) == kDlgOk && d.answered != kAnsWaits)
        note = dod3::trf("Answered for you: {1}", dod3::tr("OK"));
    const float bar_h = px(6), bar_gap = px(16), note_fs = px(14);
    float h = pad * 2 + lh * (float)lines.size();
    for (int i = 0; i < bars; i++) h += bar_gap + note_fs * 1.4f + px(6) + bar_h;
    if (!note.empty()) h += px(14) + note_fs * 1.3f;
    const ImVec2 p0(std::floor((W - w) / 2), std::floor((H - h) / 2)), p1(p0.x + w, p0.y + h);
    for (int i = 3; i >= 1; i--)
        dl->AddRectFilled(p0 + ImVec2(0, px(3)) - ImVec2(px(2) * i, px(2) * i), p1 + ImVec2(0, px(3)) + ImVec2(px(2) * i, px(2) * i),
                          IM_COL32(0, 0, 0, (int)(26 * a)), px(14) + px(2) * i);
    dl->AddRectFilled(p0, p1, alpha(IM_COL32(16, 16, 21, 255), 0.95f * a), px(14));
    dl->AddRect(p0, p1, alpha(IM_COL32(255, 255, 255, 34), a), px(14), 0, std::max(1.0f, px(1)));
    float y = p0.y + pad;
    for (const std::string& l : lines) {   /* each line centred, as the console has them */
        const float lw = g_fonts.regular->CalcTextSizeA(fs, FLT_MAX, 0, l.c_str()).x;
        dl->AddText(g_fonts.regular, fs, ImVec2(std::floor((W - lw) / 2), y), alpha(kText, a), l.c_str());
        y += lh;
    }
    for (int i = 0; i < bars; i++) {
        y += bar_gap;
        char pct[16];
        snprintf(pct, sizeof pct, "%u%%", std::min(d.bar_pct[i], 100u));
        const std::string bt = fit(g_fonts.regular, note_fs, d.bar_text[i], tw - px(60), 1);
        dl->AddText(g_fonts.regular, note_fs, ImVec2(p0.x + pad, y), alpha(kDim, a), bt.c_str());
        const float pw = g_fonts.regular->CalcTextSizeA(note_fs, FLT_MAX, 0, pct).x;
        dl->AddText(g_fonts.regular, note_fs, ImVec2(p1.x - pad - pw, y), alpha(kDim, a), pct);
        y += note_fs * 1.4f + px(6);
        const ImVec2 b0(p0.x + pad, y), b1(p1.x - pad, y + bar_h);
        dl->AddRectFilled(b0, b1, alpha(IM_COL32(255, 255, 255, 22), a), bar_h / 2);
        const float f = (float)std::min(d.bar_pct[i], 100u) / 100.0f;
        if (f > 0) dl->AddRectFilled(b0, ImVec2(b0.x + (b1.x - b0.x) * f, b1.y), alpha(kAccentHi, a), bar_h / 2);
        y += bar_h;
    }
    if (!note.empty()) {
        y += px(14);
        const float nw = g_fonts.regular->CalcTextSizeA(note_fs, FLT_MAX, 0, note.c_str()).x;
        dl->AddText(g_fonts.regular, note_fs, ImVec2(std::floor((W - nw) / 2), y), alpha(kDim, a), note.c_str());
    }
}

#ifdef DOD3_OVERLAY_PHOTOMODE
std::atomic<uint64_t> g_live_at{ 0 };   /* the last frame the layer could have drawn on */
#endif

/* What this frame has to show. The one dod3_warmup_bar_wanted() of the
 * frame; with nothing showing, nothing waiting and no read-out, false: no
 * frame of ours at all (photo mode told it is idle). */
struct Wants {
    bool photo = false, toast = false, dialog = false, shaders = false;
    Dod3SongPromptView song{};
#ifdef __ANDROID__
    bool pad = false;   /* the drawer's text, which the on-screen pad queued */
#endif
};

/* Branch D's final song: notes falling to a line, on the note's own time.
 * One lane, and any of the song's buttons still counts. */
void draw_song_prompts(ImDrawList* dl, float W, float H, const Dod3SongPromptView& v)
{
    const float s = H / 720.0f;
    auto px = [s](float x) { return x * s; };
    const float lane_w = px(58), lane_h = px(292), margin = px(20);
    const ImVec2 p0(std::floor(W - margin - lane_w), std::floor((H - lane_h) * 0.58f));
    const ImVec2 p1(p0.x + lane_w, p0.y + lane_h);
    dl->AddRectFilled(p0, p1, IM_COL32(8, 8, 12, 176), px(10));
    dl->AddRect(p0, p1, IM_COL32(255, 255, 255, 32), px(10), 0, std::max(1.0f, px(1)));
    const float travel = lane_h - px(48);
    const float hit_y = p1.y - px(30);
    const float cx = (p0.x + p1.x) * 0.5f;
    dl->AddLine(ImVec2(cx, p0.y + px(14)), ImVec2(cx, hit_y), IM_COL32(255, 255, 255, 22), std::max(1.0f, px(1)));
    for (float sec = 0.5f; sec < v.lead - 0.05f; sec += 0.5f) {
        const float y = hit_y - chart_approach(sec, v.lead) * travel;
        dl->AddLine(ImVec2(cx - px(7), y), ImVec2(cx + px(7), y), IM_COL32(255, 255, 255, 32), std::max(1.0f, px(1)));
    }
    const bool now = v.next_dt >= 0.f && v.next_dt < 0.08f;
    const float hit_w = px(now ? 3.0f : 2.0f);
    dl->AddLine(ImVec2(p0.x + px(8), hit_y), ImVec2(p1.x - px(8), hit_y), now ? kAccentHi : kText, hit_w);
    for (int i = v.count - 1; i >= 0; --i) {
        const float dt = v.dt[i];
        const float y = hit_y - chart_approach(dt, v.lead) * travel;
        const bool close = dt < 0.12f;
        const float r = px(close ? 9.0f : 6.5f);
        const ImU32 col = close ? kAccentHi : kText;
        const ImVec2 c(cx, y);
        dl->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r * 0.82f, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r * 0.82f, c.y), col);
    }
    if (v.next_dt >= -0.12f && v.next_dt <= 8.f) {
        char buf[16];
        if (v.next_dt < 0.08f) snprintf(buf, sizeof buf, "%s", dod3::tr("NOW"));
        else snprintf(buf, sizeof buf, "%.1f", v.next_dt);
        const float fs = px(v.next_dt < 0.08f ? 16.0f : 18.0f);
        const ImVec2 ts = g_fonts.display->CalcTextSizeA(fs, FLT_MAX, 0, buf);
        const float tx = std::floor(cx - ts.x / 2);
        const float ty = std::floor(p0.y - px(8) - ts.y);
        dl->AddText(g_fonts.display, fs, ImVec2(tx, ty), now ? kAccentHi : kText, buf);
    }
    const char* cap = dod3::tr("HIT");
    const float cfs = px(11);
    const ImVec2 cs = g_fonts.semibold->CalcTextSizeA(cfs, FLT_MAX, 0, cap);
    dl->AddText(g_fonts.semibold, cfs, ImVec2(std::floor(cx - cs.x / 2), hit_y + px(6)), kDim, cap);
}
bool overlay_wants(Wants* w)
{
#ifdef __ANDROID__
    /* the pad's own ASCII font cannot spell the translations: its text is
     * this layer's when it runs; with the bar alone, it keeps its font */
    if (g_bar_only || g_failed) tp_pad_text_layer_set(0);
    w->pad = !g_bar_only && !g_failed && tp_pad_text_count() > 0;
#endif
#ifdef DOD3_OVERLAY_PHOTOMODE
    /* with the bar alone (DOD3_VULKAN_LAYER=0) there is no panel: F6 says so */
    if (!g_failed && !g_bar_only) g_live_at.store(dod3_now_us(), std::memory_order_relaxed);
    w->photo = !g_bar_only && dod3_photomode_ui_prepare();
#endif
    w->toast = g_showing;
    if (!w->toast) {
        std::lock_guard<std::mutex> lk(g_mu);
        w->toast = !g_queue.empty();
    }
    w->dialog = !g_bar_only && dialog_pending();
    w->song = Dod3SongPromptView{};
    if (!g_bar_only && !g_failed) dod3_song_prompts_view(&w->song);
    w->shaders = dod3_warmup_bar_wanted();
    if (w->shaders) dod3_kbm_bar_poll();   /* Esc to skip, also before the game reads its pad */
    if (!w->toast && !w->photo && !g_perf && !w->dialog && !w->shaders && !w->song.show
#ifdef __ANDROID__
        && !w->pad
#endif
    ) {
#ifdef DOD3_OVERLAY_PHOTOMODE
        dod3_photomode_ui_idle(g_ctx);
#endif
        return false;
    }
    return true;
}

/* The frame's ImGui, from its clock to ImGui::Render: the renderer's own
 * NewFrame (new_frame) just before ImGui's; then the backend draws
 * ImGui::GetDrawData(). The context is current (context_ready). */
void overlay_compose(const rsx_overlay_frame* f, const Wants& w, void (*new_frame)(void*), void* arg)
{
    ImGuiIO& io = ImGui::GetIO();
    const auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - g_last).count();
    g_last = now;
    /* The first frame's time runs from the layer's set-up, not from a frame:
     * counted, the read-out began at thousands of frames a second. */
    static bool timed;
    if (g_perf && timed) perf_frame(dt * 1000.0f);
    timed = true;
    dt = std::clamp(dt, 1.0f / 1000, 0.25f);   /* a long load does not skip the slide */
    g_clock += dt;
    io.DeltaTime = dt;
    io.DisplaySize = ImVec2((float)f->width, (float)f->height);
#ifdef DOD3_OVERLAY_PHOTOMODE
    dod3_photomode_ui_begin_frame(f, io);
#endif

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
    new_frame(arg);
    ImGui::NewFrame();
#ifdef DOD3_OVERLAY_PHOTOMODE
    /* the photo mode's letterbox, grid and logo under everything else */
    dod3_photomode_ui_draw_background(ImGui::GetBackgroundDrawList(), io.DisplaySize.x, io.DisplaySize.y);
#endif
    if (g_perf) draw_perf(ImGui::GetForegroundDrawList(), io.DisplaySize.y);
    if (w.song.show) draw_song_prompts(ImGui::GetForegroundDrawList(), io.DisplaySize.x, io.DisplaySize.y, w.song);
    /* the start's "Preparing shaders" under the rest */
    if (w.shaders) dod3_warmup_bar_draw(g_fonts, io.DisplaySize.x, io.DisplaySize.y);
    /* the game's dialog over the game, a pop-up over it */
    Dialog dlg;
    float dlg_in = 0;
    if (w.dialog && dialog_now(&dlg, &dlg_in)) draw_dialog(ImGui::GetForegroundDrawList(), io.DisplaySize.x, io.DisplaySize.y, dlg, dlg_in);
    if (g_showing) {
        if (!g_cur.rgba.empty() && !g_cur_tex) {
            auto it = g_icons.find(g_cur.key);
            if (it == g_icons.end() && g_icons.size() < icons_max())
                it = g_icons.emplace(g_cur.key, art_texture(g_cur.rgba, g_cur.w, g_cur.h)).first;
            if (it != g_icons.end()) g_cur_tex = it->second;
        }
        const float t = (float)(g_clock - g_cur_at);
        float in = 1.0f;
        if (t < kIn) in = ease_out(t / kIn);
        else if (t > kIn + kHold) in = 1.0f - ease_out((t - kIn - kHold) / kOut);
        draw_toast(ImGui::GetForegroundDrawList(), io.DisplaySize.x, io.DisplaySize.y, std::clamp(in, 0.0f, 1.0f));
        if (t >= kIn + kHold + kOut) g_showing = false;   /* the next one, if any, from the next frame */
    }
#ifdef DOD3_OVERLAY_PHOTOMODE
    dod3_photomode_ui_draw_panel(g_fonts, io.DisplaySize.x, io.DisplaySize.y);
#endif
#ifdef __ANDROID__
    /* the on-screen pad's drawer: on top of its shapes, in the port's fonts */
    if (w.pad) tp_pad_text_draw(&g_fonts, io.DisplaySize.x, io.DisplaySize.y);
    tp_pad_text_layer_set(1);
#endif
    ImGui::Render();
}

#ifdef _WIN32
void dx12_new_frame(void*) { ImGui_ImplDX12_NewFrame(); }
void overlay_frame(const rsx_overlay_frame* f, void* user)
{
#ifdef DOD3_OVERLAY_VK
    if (f->api == RSX_OVERLAY_VULKAN) {   /* RSX_BACKEND=vulkan */
        dod3_overlay_vulkan_frame(f, user);
        return;
    }
#endif
    (void)user;
    if (f->api != RSX_OVERLAY_D3D12 || !f->width || !f->height) return;
    Wants w;
    if (!overlay_wants(&w)) return;
    if (!layer_ready(f)) return;
    overlay_compose(f, w, dx12_new_frame, nullptr);
    ID3D12GraphicsCommandList* list = (ID3D12GraphicsCommandList*)f->list;
    list->SetDescriptorHeaps(1, &g_heap);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), list);
}
#endif
#endif   /* DOD3_OVERLAY_LAYER */

}  // namespace

#ifdef __APPLE__
/* For overlay_metal.mm, on the presenting thread (one a process): the same
 * steps as Direct3D 12's overlay_frame, the Metal backend's calls around them
 * there. begin: is there anything to draw (and the context ready)? compose:
 * the frame's ImGui, up to ImGui::Render. */
namespace {
Wants g_metal_wants;
}
bool dod3_overlay_metal_begin()
{
    g_metal_wants = Wants();
    return overlay_wants(&g_metal_wants) && context_ready();
}
void dod3_overlay_metal_compose(const rsx_overlay_frame* f, void (*new_frame)(void*), void* arg)
{
    overlay_compose(f, g_metal_wants, new_frame, arg);
}
void dod3_overlay_metal_failed()
{
    g_failed = true;
}
void dod3_overlay_metal_frame(const rsx_overlay_frame* f, void* user);   /* overlay_metal.mm */
#endif

#ifdef DOD3_OVERLAY_VK
/* For overlay_vulkan.cpp, on the presenting thread, as for Metal above.
 * begin: 1, draw (the context ready); 0, nothing this frame; -1, the bar
 * alone (DOD3_VULKAN_LAYER=0) and it is over for the run: the layer is to
 * go (end). */
namespace {
Wants g_vk_wants;
}
int dod3_overlay_vulkan_begin()
{
    g_vk = true;
    g_vk_wants = Wants();
    const bool any = overlay_wants(&g_vk_wants);
    if (g_bar_only && dod3_warmup_bar_finished()) return -1;
    return any && context_ready() ? 1 : 0;
}
void dod3_overlay_vulkan_compose(const rsx_overlay_frame* f, void (*new_frame)(void*), void* arg)
{
    overlay_compose(f, g_vk_wants, new_frame, arg);
}
void dod3_overlay_vulkan_failed()
{
    g_failed = true;
#ifndef __ANDROID__   /* there the frames stay for the on-screen pad (overlay_vulkan.cpp); begin says 0 from now on */
    rsx_overlay_set(nullptr, nullptr);   /* a dialog that stays goes to the message box (Linux) */
#endif
}
/* The layer gone for good: its context, fonts and atlas freed, after the
 * backend's own objects (shutdown, with the context current), if it was made. */
void dod3_overlay_vulkan_end(void (*shutdown)())
{
    if (g_ctx) {
        ImGui::SetCurrentContext(g_ctx);
        if (shutdown) shutdown();
        ImGui::DestroyContext(g_ctx);
        g_ctx = nullptr;
        g_fonts = Fonts();
    }
    g_failed = true;
#ifndef __ANDROID__   /* as above: the pad's */
    rsx_overlay_set(nullptr, nullptr);
#endif
}
#endif

void dod3_overlay_performance(const char* value)
{
#ifdef DOD3_OVERLAY_LAYER
    g_perf = !value || g_bar_only ? 0 : !strcmp(value, "full") ? 2
            : !strcmp(value, "fps") || !strcmp(value, "1") ? 1 : 0;
#else
    (void)value;
#endif
}

void dod3_overlay_install()
{
    const char* e = getenv("DOD3_TROPHY_POPUPS");
    bool popups = !(e && e[0] == '0');
#if defined(DOD3_OVERLAY_VK) && !defined(_WIN32)
    /* Over Vulkan the bar alone with DOD3_VULKAN_LAYER=0: no pop-ups queued
     * (nor their icons decoded) for a layer that does not show them. (Windows'
     * Vulkan renderer has the whole layer, as Direct3D 12 has.) */
    {
        const char* v = getenv("DOD3_VULKAN_LAYER");
        g_bar_only = v && v[0] == '0';
        if (g_bar_only) popups = false;
    }
#endif
    trophy_host_set_listener(on_unlock, popups ? (void*)1 : nullptr);
    msgdialog_host_set_listener(on_dialog, nullptr);
#ifdef DOD3_OVERLAY_LAYER
    dod3_overlay_performance(getenv("DOD3_PERF_OVERLAY"));
    /* always: a dialog of the game's may come at any time (a frame with
     * nothing to draw returns at once) */
#ifdef _WIN32
    rsx_overlay_set(overlay_frame, nullptr);   /* Direct3D 12's frames, and Vulkan's (RSX_BACKEND=vulkan) */
#elif defined(__APPLE__)
    rsx_overlay_set(dod3_overlay_metal_frame, nullptr);
#else
    /* the Vulkan engine (Linux, Android, the consoles): with the bar alone and
     * the bar left out (DOD3_SHADER_BAR=0) there is nothing to draw -- but on
     * Android the on-screen pad, which the layer's frames draw */
#ifndef __ANDROID__
    if (g_bar_only && dod3_warmup_bar_finished()) return;
#endif
    fprintf(stderr, "[overlay] the Vulkan layer: %s\n",
            g_bar_only ? "the \"Preparing shaders\" bar alone (DOD3_VULKAN_LAYER=0)"
                       : "the bar, the trophy pop-ups, the game's dialogs and the read-out");
    dod3_overlay_vulkan_install();
#endif
#endif
}

bool dod3_overlay_live()
{
#ifdef DOD3_OVERLAY_PHOTOMODE
    const uint64_t at = g_live_at.load(std::memory_order_relaxed);
    return at && dod3_now_us() - at < 1000000;
#else
    return false;
#endif
}
