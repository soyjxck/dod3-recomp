/* The "Preparing shaders" bar (ui/warmup_bar.h). */
#include "ui/warmup_bar.h"
#include "ui/look.h"
#include "input/kbm.h"
#include "lang.h"
#include "patches/shader_precache.h"   /* a mission's wait draws the centre panel again */
#include "util.h"

#include "rsx_warmup.h"   /* ps3recomp: the renderer's warm-up */
extern "C" int rsx_draw_engine_shader_pending(void);

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cstdio>
#include <cstdlib>

using namespace dod3setup::look;

namespace {

const double kShowAfter = 0.75;   /* seconds of warm-up before there is a bar */
const double kLeastLeft = 1.0;    /* ... and none for less than this left at its pace */
const double kPaceOver = 0.25;    /* the time its pace is measured over, from its count's first move */
const double kNoPaceYet = 2.0;    /* a count not moved after this long: a bar (a backend may read files first) */
const double kNoneAfter = 10.0;   /* seconds of frames without a warm-up: there is none */
const float kIn = 0.3f, kHold = 0.5f, kOut = 0.5f;   /* its fade in; full, then its fade out */

enum Phase { kWaiting, kShowing, kEnding, kDone };
Phase g_phase = kWaiting;
double g_first = -1;       /* the first frame that asked */
double g_seen = -1;        /* when the warm-up was first seen going */
uint32_t g_seen_done;      /* and how far it had got then */
double g_moved = -1;       /* when its count first moved after that */
uint32_t g_moved_done;     /* and to what */
int g_log = -1;            /* DOD3_SHADER_BAR_LOG=1: a line a frame while there is a bar or one may come */
double g_shown, g_ended;   /* when the bar came, and when the warm-up was seen over */
rsx_warmup_state g_st;     /* as last read */
float g_fill;              /* the bar's fill as drawn: it follows the count */
float g_alpha;             /* the fades, at the last dod3_warmup_bar_wanted */
std::atomic<uint64_t> g_drawn_at{ 0 };   /* the last frame the panel was drawn on, while it goes */
std::atomic<bool> g_skipped{ false };

bool enabled()
{
    static const bool on = [] {
        const char* e = getenv("DOD3_SHADER_BAR");
        return !(e && e[0] == '0');
    }();
    return on;
}

double seconds() { return (double)dod3_now_us() / 1e6; }

uint32_t done_of(const rsx_warmup_state& st) { return std::min(st.total, st.built + st.failed); }

/* 2031 -> "2,031": the digits in groups of three, as the language writes them */
std::string count_text(uint32_t n)
{
    const std::string digits = std::to_string(n);
    /* TRANSLATORS: the mark between groups of three digits in a count ("2,031"): a comma in English, a full stop
       or a space in many languages. */
    const char* mark = dod3::trc("digit grouping", ",");
    std::string out;
    for (size_t i = 0; i < digits.size(); i++) {
        if (i && (digits.size() - i) % 3 == 0) out += mark;
        out += digits[i];
    }
    return out;
}

/* the fades at `now` */
float fade(double now)
{
    float a = ease_out((float)(now - g_shown) / kIn);
    if (g_phase == kEnding) {
        const float t = (float)(now - g_ended) - (g_skipped.load() ? 0.0f : kHold);
        if (t > 0) a *= 1.0f - ease_out(t / kOut);
    }
    return std::clamp(a, 0.0f, 1.0f);
}

/* the fill moved on towards the count, by the frame's time */
void follow()
{
    const float to = g_st.total ? (float)done_of(g_st) / (float)g_st.total : 1.0f;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    g_fill = to < g_fill ? to : g_fill + (to - g_fill) * std::min(1.0f, dt * 12.0f);
}

/* a thin bar from (x0, y) to x1, g_fill of it filled */
void bar(ImDrawList* dl, float x0, float y, float x1, float h, float a)
{
    dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + h), alpha(IM_COL32(255, 255, 255, 28), a), h / 2);
    if (g_fill > 0)
        dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + (x1 - x0) * g_fill, y + h), alpha(kAccentHi, a), h / 2);
}

/* DOD3_SHADER_BAR_LOG=1: a line a frame from the warm-up's first sighting until the bar is over */
void trace(double now)
{
    if (g_log < 0) {
        const char* e = getenv("DOD3_SHADER_BAR_LOG");
        g_log = e && e[0] == '1';
    }
    if (g_log)
        fprintf(stderr, "[shaders] frame: %.3f s, phase %d, alpha %.2f, %u of %u\n", now - g_seen, (int)g_phase,
                g_phase == kShowing || g_phase == kEnding ? g_alpha : 0.0f, done_of(g_st), g_st.total);
}

}  // namespace

bool dod3_warmup_bar_wanted()
{
    if (!enabled()) return false;
    const double now = seconds();
    /* A mission's load is held for shaders (patches/shader_precache.cpp). The
     * start's bar may already have faded; this one is the centre panel until
     * the wait ends. */
    if (dod3_shader_precache_holding()) {
        if (!rsx_warmup_progress(&g_st) || !g_st.running) {
            const int pending = rsx_draw_engine_shader_pending();
            g_st.total = pending > 0 ? (uint32_t)pending : 1u;
            g_st.built = 0;
            g_st.failed = 0;
            g_st.running = 1;
        }
        if (g_phase != kShowing) g_shown = now;
        g_phase = kShowing;
        g_alpha = 1.0f;
        return true;
    }
    if (g_phase == kDone) return false;
    const bool have = rsx_warmup_progress(&g_st) != 0;
    if (g_first < 0) g_first = now;
    switch (g_phase) {
    case kWaiting:
        if (!have) {   /* none yet, or none at all: a backend registers its warm-up before it presents */
            if (g_seen < 0 && now - g_first > kNoneAfter) g_phase = kDone;
            return false;
        }
        if (!g_st.running) {       /* over before it was worth a bar */
            g_phase = kDone;
            if (g_seen >= 0)
                fprintf(stderr, "[shaders] the warm-up was over %.2f s after the first frame that saw it: no bar\n",
                        now - g_seen);
            return false;
        }
        if (g_seen < 0) {
            g_seen = now;
            g_seen_done = done_of(g_st);
        }
        if (g_moved < 0 && done_of(g_st) > g_seen_done) {
            g_moved = now;
            g_moved_done = done_of(g_st);
        }
        if (now - g_seen < kShowAfter) {
            trace(now);
            return false;
        }
        /* Nearly done at its pace: no bar that would fade in only to fade out
         * again (a warm driver cache takes about as long as the wait above).
         * The pace is measured from when the count first moved -- the D3D12
         * builders read the cache's files first, a second on a first start --
         * over a quarter of a second; a count that has not moved after two
         * seconds is a slow warm-up. */
        if (g_moved < 0 ? now - g_seen < kNoPaceYet : now - g_moved < kPaceOver) {
            trace(now);
            return false;
        }
        if (g_moved >= 0) {
            const uint32_t done = done_of(g_st);
            const double rate = (double)(done - std::min(done, g_moved_done)) / (now - g_moved);
            const double left = rate > 0 ? (double)(g_st.total - done) / rate : 1e9;
            if (left < kLeastLeft) {
                static bool said;
                if (!said)
                    fprintf(stderr, "[shaders] %u of %u after %.2f s, %.2f s left at its pace: no bar\n", done,
                            g_st.total, now - g_seen, left);
                said = true;
                trace(now);
                return false;
            }
        }
        g_phase = kShowing;
        g_shown = now;
        g_fill = g_st.total ? (float)done_of(g_st) / (float)g_st.total : 0.0f;
        fprintf(stderr, "[shaders] preparing shaders: %u of %u, the bar shown\n", done_of(g_st), g_st.total);
        break;
    case kShowing:
        if (!have || !g_st.running) {
            g_phase = kEnding;
            g_ended = now;
            fprintf(stderr, "[shaders] %s at %u of %u (%u failed); the bar was up %.1f s\n",
                    g_skipped.load() ? "skipped" : "done", done_of(g_st), g_st.total, g_st.failed, now - g_shown);
        }
        break;
    case kEnding:
        if (now - g_ended >= (g_skipped.load() ? 0.0f : kHold) + kOut) {
            g_phase = kDone;
            g_alpha = 0;
            return false;
        }
        break;
    case kDone: return false;
    }
    g_alpha = fade(now);
    trace(now);
    return true;
}

/* The title waits for the warm-up (DOD3_SHADER_WAIT, src/main.cpp): the bar
 * is all there is on the screen, a panel in its middle, with a line that
 * says the game starts after it; nothing skips it. */
static void draw_held(const Fonts& F, float W, float H, float a)
{
    const float s = H / 720.0f;
    auto px = [s](float v) { return v * s; };
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float w = std::min(px(440), W - px(48)), pad_x = px(20), pad_y = px(16), title_fs = px(17),
                count_fs = px(14.5f), bar_h = px(4), note_fs = px(12.5f);
    const std::string count = count_text(done_of(g_st)) + " / " + count_text(g_st.total);
    const ImVec2 cs = F.regular->CalcTextSizeA(count_fs, FLT_MAX, 0, count.c_str());
    const std::string title =
        fit_line(F.semibold, title_fs, dod3::tr("Preparing shaders"), w - pad_x * 2 - cs.x - px(12));
    const ImVec2 ts = F.semibold->CalcTextSizeA(title_fs, FLT_MAX, 0, title.c_str());
    const char* note_en = dod3_shader_precache_holding() ? dod3::tr("The mission starts when they are ready.")
                                                         : dod3::tr("The game starts when they are ready.");
    const std::string note = fit_line(F.regular, note_fs, note_en, w - pad_x * 2);
    const ImVec2 ns = F.regular->CalcTextSizeA(note_fs, FLT_MAX, 0, note.c_str());
    const float line_h = std::max(ts.y, cs.y);
    const float h = pad_y + line_h + px(10) + bar_h + px(10) + ns.y + pad_y;
    const ImVec2 p0((W - w) / 2, (H - h) / 2), p1(p0.x + w, p0.y + h);

    dl->AddRectFilled(p0, p1, alpha(IM_COL32(12, 12, 16, 255), 0.85f * a), px(10));
    dl->AddRect(p0, p1, alpha(IM_COL32(255, 255, 255, 22), a), px(10), 0, std::max(1.0f, px(1)));
    float y = p0.y + pad_y;
    dl->AddText(F.semibold, title_fs, ImVec2(p0.x + pad_x, y + (line_h - ts.y) / 2), alpha(kText, a), title.c_str());
    dl->AddText(F.regular, count_fs, ImVec2(p1.x - pad_x - cs.x, y + (line_h - cs.y) / 2), alpha(kDim, a),
                count.c_str());
    y += line_h + px(10);
    bar(dl, p0.x + pad_x, y, p1.x - pad_x, bar_h, a);
    y += bar_h + px(10);
    dl->AddText(F.regular, note_fs, ImVec2(p0.x + pad_x, y), alpha(kFaint, a), note.c_str());
}

void dod3_warmup_bar_draw(const Fonts& F, float W, float H)
{
    if ((g_phase != kShowing && g_phase != kEnding) || g_alpha <= 0.0f) return;
    const float a = g_alpha;
    if (g_phase == kShowing) g_drawn_at.store(dod3_now_us(), std::memory_order_relaxed);
    follow();
    if (rsx_warmup_blocking() || dod3_shader_precache_holding()) {
        draw_held(F, W, H, a);
        return;
    }

    /* a panel at the bottom left, in design units (1/720 of the height): the
     * game's "Now Loading..." is at the bottom right, its other words at the
     * boot in the middle */
    const float s = H / 720.0f;
    auto px = [s](float v) { return v * s; };
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const bool keys = dod3_kbm_present() && g_phase == kShowing && !g_skipped.load();
    const float w = std::min(px(300), W - px(48)), pad_x = px(14), pad_y = px(11), title_fs = px(13.5f),
                count_fs = px(12.5f);
    const float bar_h = px(3), hint_fs = px(11.5f);
    const std::string count = count_text(done_of(g_st)) + " / " + count_text(g_st.total);
    const ImVec2 cs = F.regular->CalcTextSizeA(count_fs, FLT_MAX, 0, count.c_str());
    const std::string title =
        fit_line(F.semibold, title_fs, dod3::tr("Preparing shaders"), w - pad_x * 2 - cs.x - px(12));
    const ImVec2 ts = F.semibold->CalcTextSizeA(title_fs, FLT_MAX, 0, title.c_str());
    const float line_h = std::max(ts.y, cs.y);
    /* the panel keeps its height when the hint goes */
    const float h = pad_y + line_h + px(8) + bar_h + (dod3_kbm_present() ? px(7) + hint_fs * 1.2f : 0.0f) + pad_y;
    const ImVec2 p0(px(24), H - px(22) - h), p1(p0.x + w, H - px(22));

    dl->AddRectFilled(p0, p1, alpha(IM_COL32(12, 12, 16, 255), 0.72f * a), px(9));
    dl->AddRect(p0, p1, alpha(IM_COL32(255, 255, 255, 22), a), px(9), 0, std::max(1.0f, px(1)));
    float y = p0.y + pad_y;
    dl->AddText(F.semibold, title_fs, ImVec2(p0.x + pad_x, y + (line_h - ts.y) / 2), alpha(kText, a), title.c_str());
    dl->AddText(F.regular, count_fs, ImVec2(p1.x - pad_x - cs.x, y + (line_h - cs.y) / 2), alpha(kDim, a),
                count.c_str());
    y += line_h + px(8);
    bar(dl, p0.x + pad_x, y, p1.x - pad_x, bar_h, a);
    if (keys) {
        const std::string hint = fit_line(F.regular, hint_fs, dod3::tr("Esc to skip"), w - pad_x * 2);
        dl->AddText(F.regular, hint_fs, ImVec2(p0.x + pad_x, y + bar_h + px(7)), alpha(kFaint, a), hint.c_str());
    }
}

float dod3_warmup_bar_draw_compact(ImDrawList* dl, const Fonts& F, float x0, float y0, float x1, float scale)
{
    if ((g_phase != kShowing && g_phase != kEnding) || g_alpha <= 0.0f) return 0;
    const float a = g_alpha;
    follow();
    auto px = [scale](float v) { return v * scale; };
    const float title_fs = px(12.5f), count_fs = px(12), bar_h = px(3);
    const std::string count = count_text(done_of(g_st)) + " / " + count_text(g_st.total);
    const ImVec2 cs = F.regular->CalcTextSizeA(count_fs, FLT_MAX, 0, count.c_str());
    const std::string title = fit_line(F.medium, title_fs, dod3::tr("Preparing shaders"), x1 - x0 - cs.x - px(12));
    const ImVec2 ts = F.medium->CalcTextSizeA(title_fs, FLT_MAX, 0, title.c_str());
    const float line_h = std::max(ts.y, cs.y);
    dl->AddText(F.medium, title_fs, ImVec2(x0, y0 + (line_h - ts.y) / 2), alpha(kDim, a), title.c_str());
    dl->AddText(F.regular, count_fs, ImVec2(x1 - cs.x, y0 + (line_h - cs.y) / 2), alpha(kFaint, a), count.c_str());
    bar(dl, x0, y0 + line_h + px(5), x1, bar_h, a);
    return line_h + px(5) + bar_h;
}

std::string dod3_warmup_status_text()
{
    if ((g_phase != kShowing && g_phase != kEnding) || g_alpha <= 0.0f) return std::string();
    return dod3::trf("Preparing shaders: {1} / {2}", count_text(done_of(g_st)), count_text(g_st.total));
}

float dod3_warmup_bar_fraction() { return g_st.total ? (float)done_of(g_st) / (float)g_st.total : 0.0f; }

float dod3_warmup_bar_alpha() { return g_phase == kShowing || g_phase == kEnding ? g_alpha : 0.0f; }

bool dod3_warmup_bar_finished()
{
    return !enabled() || (g_phase == kDone && !dod3_shader_precache_holding());
}

bool dod3_warmup_bar_escape()
{
    /* the title waiting for it (DOD3_SHADER_WAIT), or a mission's load: nothing skips it */
    if (!enabled() || g_skipped.load() || rsx_warmup_blocking() || dod3_shader_precache_holding()) return false;
    const uint64_t at = g_drawn_at.load(std::memory_order_relaxed);
    if (!at || dod3_now_us() - at > 250000) return false;   /* not on the screen */
    rsx_warmup_state st;
    if (!rsx_warmup_progress(&st) || !st.running) return false;
    g_skipped.store(true);
    rsx_warmup_skip();
    fprintf(stderr, "[shaders] Esc: the warm-up skipped at %u of %u; the rest are built when first drawn\n",
            done_of(st), st.total);
    return true;
}
