/*
 * patches/hud_aspect.cpp -- the HUD in a view of another shape than 16:9.
 *
 * With the Aspect Ratio setting (src/ui/settings_menu.cpp) the engine
 * letterboxes the view to the ratio -- 21:9 is 1280x540 in the 1280x720
 * frame, 16:10 is 1152x720 -- and the HUD's canvas is the view's:
 * UGameViewportClient pushes the move to the view's corner onto the
 * canvas's transform stack, and the canvas is the view's size. The HUD lays
 * itself out on 1280x720 whatever the canvas, so it ran off the view. Its
 * markers (enemy gauges, the lock-on, talk icons) are placed on the view
 * itself, by Canvas.Project and the native CalcTransformPosition, and were
 * right.
 *
 * Sqex03GameHUD.DrawHUD hands the port its canvas first and says when it is
 * done (tools/menu_patch.py, bridge 17). In between, the top of the canvas's
 * transform stack is a scale and a move that put the HUD's 1280x720 in the
 * middle of the view, as big as fits: on a wide screen the 16:9 HUD a 16:9
 * screen of the same height would show. The markers' positions are mapped
 * back through it, so that they land where they did. A full-screen
 * rectangle -- a fade, a dimming; the script marks each -- gets a transform
 * that stretches 1280x720 over the whole view. A batch of canvas elements
 * keeps the transform it was made with, matched by the entry's CRC, so each
 * change gives the entry a CRC of its own; the end puts the entry back.
 *
 * The radar is drawn another way: its map and icons are materials that mask
 * themselves to a circle at a fixed place on the screen (they read their own
 * screen position), the place the 16:9 HUD has the radar. It is drawn with
 * the 16:9 HUD's own transform, with a mark in the transform's depth term,
 * and the renderer moves the marked draws to the fitted HUD
 * (rsx_canvas_remap_set): the materials still find themselves where they
 * were made to be.
 *
 * The begin also tells the present the view's shape (the canvas's), so that
 * the frame the HUD is drawn into is shown as a view of that shape: a frame
 * without a scene in it -- the title's last screen once a game has begun, a
 * loading screen -- is one too, its HUD fitted into the view like any other.
 * (A movie is drawn over the whole frame: the present finds its picture
 * among the frame's draws and shows that frame whole.)
 */
#include <math.h>
#include <algorithm>
#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "ppu_recomp.h"
#include "cpu/eboot.h"   /* the EBOOT version's addresses */
#include "cpu/ppu.h"
#include "patches/hud_aspect.h"

extern "C" void rsx_present_set_content_aspect(float aspect);   /* rsx_draw_engine.h */
extern "C" int rsx_present_movie_active(void);
extern "C" int rsx_present_movie_band(float* top, float* bottom);
extern "C" void rsx_canvas_remap_set(uint32_t mark, float k, float x, float y);

namespace {

/* The fit the last HUD drawn had (its 1280x720 at ox, oy of the frame,
 * scaled by k), for dod3_hud_from_frame: k 1 and no move for a 16:9 view. */
std::atomic<float> s_fit_k{ 1.0f }, s_fit_ox{ 0.0f }, s_fit_oy{ 0.0f };

/* UCanvas (Engine.Canvas) */
constexpr uint32_t kCanvasClipX = 0x48, kCanvasClipY = 0x4C, kCanvasSizeX = 0x68, kCanvasSizeY = 0x6C,
                   kCanvasFCanvas = 0x70;

/* The canvas's width over its height when it is not 16:9; 0 when it is, or
 * is not a canvas yet. */
float canvas_aspect(uint32_t canvas, int* w, int* h)
{
    *w = canvas ? (int)vm_read32(canvas + kCanvasSizeX) : 0;
    *h = canvas ? (int)vm_read32(canvas + kCanvasSizeY) : 0;
    if (*w <= 0 || *h <= 0 || *w > 1280 || *h > 720) return 0.0f;
    const float ar = (float)*w / (float)*h;
    return fabsf(ar / (16.0f / 9.0f) - 1.0f) < 0.01f ? 0.0f : ar;
}

}  // namespace

#ifdef DOD3_FN_CANVAS_PROJECT
namespace {

/* FCanvas::FTransformEntry: an FMatrix (16-byte aligned) and its CRC */
constexpr uint32_t kEntrySize = 80, kEntryCrc = 64;
constexpr float kOffScreen = -10000.0f;   /* CalcTransformPosition's "not on the screen" */
constexpr uint32_t kRemapMark = 0x3A7EDA11u;   /* the radar's transform's depth (about 0.00097): its draws' mark */

float rdf(uint32_t a)
{
    const uint32_t w = vm_read32(a);
    float f;
    memcpy(&f, &w, 4);
    return f;
}

void wrf(uint32_t a, float f)
{
    uint32_t w;
    memcpy(&w, &f, 4);
    vm_write32(a, w);
}

struct Fit {
    bool on;                     /* between the HUD's begin and end, the top entry ours */
    bool full;                   /* a full-screen rectangle's transform */
    bool radar;                  /* the radar's: the 16:9 HUD's, marked */
    bool pause;                  /* the pause screen's: clipped at the HUD's sides */
    uint32_t canvas;             /* the HUD's UCanvas */
    uint32_t fc;                 /* its FCanvas */
    uint32_t stack;              /* its FCanvas's TransformStack: a TArray (data, num, max) */
    int num;                     /* the stack's depth at the begin */
    uint32_t orig[kEntrySize / 4];
    uint32_t clip[2], size[2];   /* the canvas's, put back at the end */
    float base[16];              /* the stack's bottom: the render target's projection */
    float bx, by, bw, bh;        /* the view, in the render target */
    float ox, oy, k;             /* where the HUD's 1280x720 goes, and its scale */
} s;
int s_stack_off = -1;            /* the TransformStack's offset in FCanvas, once found */

/* Each entry of the stack holds the whole transform, the render target's
 * projection included: the bottom one is that projection (a 2D one: 1280x720
 * to -1..1, y down), and UGameViewportClient's push of the move to the view's
 * corner (an absolute one) is that move times it. UE3's matrices take row
 * vectors: the move is the last row, and a = move x base is the base with
 * the move, through the base's scale, added to its last row. */
bool is_2d(const float* m)
{
    static const int zero[] = { 1, 2, 3, 4, 6, 7, 8, 9, 11, 14 };
    for (int i : zero)
        if (m[i] != 0.0f) return false;
    return m[0] != 0.0f && m[5] != 0.0f && m[10] == 1.0f && m[15] == 1.0f;
}

/* Is the top entry the base moved to a point of the render target? */
bool is_moved_base(uint32_t d, int n, float* base, float* x, float* y)
{
    float t[16];
    for (int i = 0; i < 16; i++) {
        base[i] = rdf(d + 4 * i);
        t[i] = rdf(d + (uint32_t)(n - 1) * kEntrySize + 4 * i);
    }
    if (!is_2d(base) || !is_2d(t) || t[0] != base[0] || t[5] != base[5]) return false;
    *x = (t[12] - base[12]) / base[0];
    *y = (t[13] - base[13]) / base[5];
    return *x > -0.5f && *x < 1280.0f && *y > -0.5f && *y < 720.0f;
}

/* The canvas's transform stack, found the first time by its top entry being
 * the move to the view's corner. */
bool find_stack(uint32_t fc, uint32_t* stack, int* num, float* base, float* x, float* y)
{
    auto at = [&](uint32_t off) {
        const uint32_t d = vm_read32(fc + off);
        const int n = (int)vm_read32(fc + off + 4), mx = (int)vm_read32(fc + off + 8);
        if (!d || (d & 3) || n < 2 || n > 32 || mx < n || mx > 4096) return false;
        if (!is_moved_base(d, n, base, x, y)) return false;
        *stack = fc + off;
        *num = n;
        return true;
    };
    if (s_stack_off >= 0) return at((uint32_t)s_stack_off);
    for (uint32_t off = 0; off < 0x100; off += 4)
        if (at(off)) {
            s_stack_off = (int)off;
            fprintf(stderr, "[hud] the canvas's transform stack: FCanvas +%#x\n", off);
            return true;
        }
    return false;
}

/* The top entry, if the stack is at the begin's depth (a push between two
 * statements of the script has been popped again). */
uint32_t top()
{
    const uint32_t d = vm_read32(s.stack);
    return (d && (int)vm_read32(s.stack + 4) == s.num) ? d + (uint32_t)(s.num - 1) * kEntrySize : 0;
}

/* The top entry: a scale by (sx, sy) and a move to (tx, ty), times the base. */
/* The top entry: a scale by (sx, sy) and a move to (tx, ty), times the base.
 * clip_y: the depth made y's place in the HUD's 720 lines (the 2D canvas is
 * drawn without a depth test), so that the hardware clips what is above or
 * below them -- what the HUD keeps parked out of sight there, such as a black
 * bar above the battle HUD. clip_x the same across: a wider view is clipped
 * at the HUD's sides only on the pause screen, which has no markers on the
 * view (in play they reach past the HUD's 1280), and parks a ring and an
 * arrow just outside it on its pages. DOD3_HUD_ZCLIP: 1 (the default) for a
 * depth of 0..1, 2 for -1..1, 0 not to clip. */
void set_top(float sx, float sy, float tx, float ty, uint32_t crc, bool clip_y, bool clip_x = false)
{
    const uint32_t e = top();
    if (!e) return;
    float m[16];
    memcpy(m, s.base, sizeof m);
    m[0] = sx * s.base[0];
    m[5] = sy * s.base[5];
    m[12] = tx * s.base[0] + s.base[12];
    m[13] = ty * s.base[5] + s.base[13];
    static const int zc = [] {
        const char* v = getenv("DOD3_HUD_ZCLIP");
        return v ? atoi(v) : 1;
    }();
    if (clip_y && zc == 1) {   /* z/w in 0..1 */
        m[6] = 1.0f / 720.0f;
        m[10] = 0.0f;
        m[14] = 0.0f;
    } else if (clip_y && zc == 2) {   /* z/w in -1..1 */
        m[6] = 2.0f / 720.0f;
        m[10] = 0.0f;
        m[14] = -1.0f;
    } else if (clip_x && zc == 1) {
        m[2] = 1.0f / 1280.0f;
        m[10] = 0.0f;
        m[14] = 0.0f;
    } else if (clip_x && zc == 2) {
        m[2] = 2.0f / 1280.0f;
        m[10] = 0.0f;
        m[14] = -1.0f;
    }
    for (uint32_t i = 0; i < 16; i++) wrf(e + 4 * i, m[i]);
    vm_write32(e + kEntryCrc, crc);
}

/* The fit; a view narrower than 16:9 leaves room above and below the HUD,
 * which is clipped, a wider one room at the sides, clipped on the pause
 * screen (s.pause). A transform of its own, a CRC of its own. */
void set_fit()
{
    const bool cx = s.pause && s.ox > s.bx + 0.5f;
    set_top(s.k, s.k, s.ox, s.oy, s.orig[kEntryCrc / 4] ^ (cx ? 0x48554432u : 0x48554431u), s.oy > s.by + 0.5f, cx);
}

/* The 16:9 HUD's own transform (the base: the canvas is the target), with the
 * mark for its depth in place of the canvas's z, which the HUD does not use. */
void set_radar()
{
    const uint32_t e = top();
    if (!e) return;
    for (uint32_t i = 0; i < 16; i++) wrf(e + 4 * i, s.base[i]);
    wrf(e + 40, 0.0f);
    vm_write32(e + 56, kRemapMark);
    vm_write32(e + kEntryCrc, s.orig[kEntryCrc / 4] ^ 0x52414452u);
    rsx_canvas_remap_set(kRemapMark, s.k, s.ox, s.oy);
}
void set_fill() { set_top(s.bw / 1280.0f, s.bh / 720.0f, s.bx, s.by, s.orig[kEntryCrc / 4] ^ 0x46554C4Cu, false); }

void begin(uint32_t canvas)
{
    s.on = s.full = s.radar = s.pause = false;
    const uint32_t fc = canvas ? vm_read32(canvas + kCanvasFCanvas) : 0;
    int w, h;
    const float ar = canvas_aspect(canvas, &w, &h), hd = 16.0f / 9.0f;
    if (!fc || ar == 0.0f) return;   /* a 16:9 view: the HUD fits as it is */
    float bx, by;
    if (!find_stack(fc, &s.stack, &s.num, s.base, &bx, &by)) {
        static bool told;
        if (!told) fprintf(stderr, "[hud] a %dx%d view, but no move at the top of its canvas's transforms\n", w, h);
        told = true;
        return;
    }
    s.canvas = canvas;
    s.fc = fc;
    const uint32_t e = top();
    for (uint32_t i = 0; i < kEntrySize / 4; i++) s.orig[i] = vm_read32(e + 4 * i);
    s.bx = bx;
    s.by = by;
    s.bw = (float)w;
    s.bh = (float)h;
    if (ar > hd) {   /* wider: the HUD as tall as the view, in its middle */
        if (rsx_present_movie_active()) {
            s.k = 1.0f;
            s.ox = 0.0f;
            s.oy = 0.0f;
            s.bx = 0.0f;
            s.by = 0.0f;
            s.bw = 1280.0f;
            s.bh = 720.0f;
        } else {
            s.k = s.bh / 720.0f;
            s.ox = bx + (s.bw - 1280.0f * s.k) / 2;
            s.oy = by;
            /* A movie with its baked bars cut is shown as its picture alone:
             * fit the HUD cleanly inside the visible [top, bottom] band so
             * neither top nor bottom of any HUD element is clipped outside it. */
            float top, bottom;
            if (rsx_present_movie_band(&top, &bottom)) {
                const float mh = bottom - top;
                if (mh > 64.0f && mh < s.bh) {
                    s.k = mh / 720.0f;
                    s.oy = top;
                    s.ox = s.bx + (s.bw - 1280.0f * s.k) * 0.5f;
                } else if (mh > 64.0f) {
                    if (s.oy < top) s.oy = top;
                    if (s.oy + s.bh > bottom) s.oy = bottom - s.bh;
                }
            }
        }
    } else {         /* narrower: as wide */
        s.k = s.bw / 1280.0f;
        s.ox = bx;
        s.oy = by + (s.bh - 720.0f * s.k) / 2;
    }
    /* The HUD's own code (the native part of it) places some things by the
     * canvas's size; it is told the 1280x720 it was made for. */
    for (uint32_t i = 0; i < 2; i++) {
        s.clip[i] = vm_read32(canvas + kCanvasClipX + 4 * i);
        s.size[i] = vm_read32(canvas + kCanvasSizeX + 4 * i);
    }
    wrf(canvas + kCanvasClipX, 1280.0f);
    wrf(canvas + kCanvasClipY, 720.0f);
    vm_write32(canvas + kCanvasSizeX, 1280);
    vm_write32(canvas + kCanvasSizeY, 720);
    set_fit();
    s.on = true;
    s_fit_k.store(s.k, std::memory_order_relaxed);
    s_fit_ox.store(s.ox, std::memory_order_relaxed);
    s_fit_oy.store(s.oy, std::memory_order_relaxed);
    static float told_k;
    if (told_k != s.k)
        fprintf(stderr, "[hud] a %dx%d view at %g,%g: the HUD at %g,%g, x%.4f\n", w, h, bx, by, s.ox, s.oy, s.k);
    told_k = s.k;
}

/* Full-width overlays in the fitted HUD: a cinematic bar, a mission-end
 * fade, a banner across the screen are 0..1280 wide in the HUD's space, and
 * the fit leaves the view's sides outside them. The elements are already in
 * FCanvas's sorted lists (+0x44: key, items, count, room; 16 bytes; an item:
 * vtable, batch -- see decomp/src/d3/canvas.h): in the batches whose
 * transform is the fit's (or the fit's with a translation pushed on top, as
 * USqex03Menu::DrawTile draws its material tiles through push_transform --
 * the pushed matrix's CRC is the real one, not the fit entry's mark, so the
 * matrix itself is what tells), a quad or tile that spans 0..1280 gets its x
 * extent moved to the view's edges, seen through the batch's own transform
 * (m[0] over the base's, and m[12]'s move: the fit's, or a menu tile's push
 * of it). y and the texture's place stay. */
constexpr uint32_t kTrianglesVt = 0x016C70B0, kTilesVt = 0x016C70E8;

bool guest_ok(uint32_t p) { return p >= 0x10000u && p < 0xF0000000u && !(p & 3u); }

/* Is the transform at m the fit's (possibly with a translation and/or 180°
 * or axis flip pushed on top, as menu tiles push their place and turn):
 * x and y scale magnitudes k times the base's, no 90° rotation or skew? */
bool fit_transform(uint32_t m)
{
    const float b0 = s.base[0], b5 = s.base[5], k = s.k;
    if (!(b0 != 0.0f && b5 != 0.0f && k > 0.0f)) return false;
    const float mx = rdf(m), my = rdf(m + 20);
    if (!(mx != 0.0f && my != 0.0f)) return false;
    if (!(fabsf(fabsf(mx / (b0 * k)) - 1.0f) < 0.01f) ||
        !(fabsf(fabsf(my / (b5 * k)) - 1.0f) < 0.01f)) return false;
    return fabsf(rdf(m + 4)) <= 0.02f * fabsf(mx) && fabsf(rdf(m + 16)) <= 0.02f * fabsf(my);
}

struct BatchXform {
    float ax, tx;
    float ay, ty;
    float l, r;   /* view left/right edges in batch local x */
    float hud_x(float lx) const { return (ax * lx + tx - s.ox) / s.k; }
    float hud_y(float ly) const { return (ay * ly + ty - s.oy) / s.k; }
    float remap_hud_x(float hx) const { return l + (hx / 1280.0f) * (r - l); }
};

/* The view's edges in the local x of the batch whose transform is at m,
 * plus the batch-local <-> HUD mapping (supporting pushed moves and
 * 180°-flipped/mirrored transforms). */
bool view_edges(uint32_t m, BatchXform* xf)
{
    if (!fit_transform(m)) return false;
    const float b0 = s.base[0], b5 = s.base[5];
    const float ax = rdf(m) / b0, tx = (rdf(m + 48) - s.base[12]) / b0;
    const float ay = rdf(m + 20) / b5, ty = (rdf(m + 52) - s.base[13]) / b5;
    if (ax == 0.0f || ay == 0.0f) return false;
    const float hl = (s.bx - s.ox) / s.k;
    const float hr = (s.bx + s.bw - s.ox) / s.k;
    if (!(hl < 0.0f && hr > 1280.0f)) return false;
    xf->ax = ax;
    xf->tx = tx;
    xf->ay = ay;
    xf->ty = ty;
    xf->l = (s.bx - tx) / ax;
    xf->r = (s.bx + s.bw - tx) / ax;
    return true;
}

/* The pause screen's fit clips at the HUD's own sides through the depth term
 * (x/1280, set_top's clip_x) to hide a ring and an arrow parked outside it,
 * but a full-screen rectangle widened past those sides would be clipped away
 * there too. A batch with a widened element drops the x clip: its matrix is
 * the batch's own copy, so the other batches keep it. */
void unclip_x(uint32_t m)
{
    if (rdf(m + 8) == s.base[2] && rdf(m + 40) == s.base[10]) return;
    wrf(m + 8, s.base[2]);
    wrf(m + 24, s.base[6]);
    wrf(m + 40, s.base[10]);
    wrf(m + 56, s.base[14]);
}

struct StripPrim {
    enum Kind : uint8_t { QUAD, TILE } kind;
    uint32_t addr;
    uint32_t mat;
    BatchXform xf;
    float hx0, hx1;   /* HUD x of endpoint 0 and endpoint 1 */
    float hy0, hy1;   /* sorted HUD y interval [hy0, hy1] */
    float w;          /* quad homogeneous w */
    bool widened;
};

void write_prim_x(const StripPrim& p, float lx0, float lx1)
{
    if (p.kind == StripPrim::QUAD) {
        wrf(p.addr, lx0 * p.w);
        wrf(p.addr + 96, lx0 * p.w);
        wrf(p.addr + 48, lx1 * p.w);
        wrf(p.addr + 144, lx1 * p.w);
    } else {
        wrf(p.addr, lx0);
        wrf(p.addr + 8, lx1 - lx0);
    }
    unclip_x(p.mat);
}

/* Check a quad or tile: if it already spans 0..1280 in HUD x, widen it
 * directly; otherwise collect partial primitives overlapping (0, 1280) so
 * multi-primitive strips at matching [y0, y1] can be widened together. */
bool handle_or_collect(const StripPrim& p, std::vector<StripPrim>& partials)
{
    const float lo = fminf(p.hx0, p.hx1), hi = fmaxf(p.hx0, p.hx1);
    if (lo <= 0.5f && hi >= 1279.5f) {
        const bool forward = p.hx0 < p.hx1;
        write_prim_x(p, forward ? p.xf.l : p.xf.r, forward ? p.xf.r : p.xf.l);
        return true;
    }
    if (hi > 0.0f && lo < 1280.0f) partials.push_back(p);
    return false;
}

/* Quads of four vertices (48 bytes: x*w, y*w, 0, w, ...) in a triangle batch. */
unsigned widen_triangles(uint32_t b, std::vector<StripPrim>& partials)
{
    if (!guest_ok(b) || vm_read32(b + 0x19C) != 1) return 0;
    const uint32_t n = vm_read32(b + 0x170), p = vm_read32(b + 0x160);
    if (n < 4 || n > 0x10000u || (n & 3u)) return 0;
    const uint32_t v = p ? p : b + 0xA0;
    if (p ? (!guest_ok(p) || n > (0xF0000000u - p) / 48u) : n != 4) return 0;
    const uint32_t mat = b + 0x1A0;
    BatchXform xf;
    if (!view_edges(mat, &xf)) return 0;
    unsigned widened = 0;
    for (uint32_t q = 0; q < n; q += 4) {
        const uint32_t a = v + q * 48;
        const float w = rdf(a + 12), x0 = rdf(a), x1 = rdf(a + 48), y0 = rdf(a + 4), y1 = rdf(a + 96 + 4);
        if (!(w > 0.0f) || rdf(a + 48 + 12) != w || rdf(a + 96 + 12) != w || rdf(a + 144 + 12) != w) continue;
        if (rdf(a + 96) != x0 || rdf(a + 144) != x1 || rdf(a + 52) != y0 || rdf(a + 144 + 4) != y1) continue;
        const float hx0 = xf.hud_x(x0 / w), hx1 = xf.hud_x(x1 / w);
        const float hya = xf.hud_y(y0 / w), hyb = xf.hud_y(y1 / w);
        const float hy0 = fminf(hya, hyb), hy1 = fmaxf(hya, hyb);
        if (!(fabsf(hx1 - hx0) > 0.0f && hy1 > hy0)) continue;
        const StripPrim prim{ StripPrim::QUAD, a, mat, xf, hx0, hx1, hy0, hy1, w, false };
        if (handle_or_collect(prim, partials)) widened++;
    }
    return widened;
}

/* Tiles of a material (36 bytes: x, y, sx, sy, u, v, su, sv, hit). */
unsigned widen_tiles(uint32_t b, std::vector<StripPrim>& partials)
{
    if (!guest_ok(b)) return 0;
    const uint32_t n = vm_read32(b + 0x64), p = vm_read32(b + 0x60);
    if (!n || n > 0x10000u || !guest_ok(p) || n > (0xF0000000u - p) / 36u) return 0;
    const uint32_t mat = b + 0x10;
    BatchXform xf;
    if (!view_edges(mat, &xf)) return 0;
    unsigned widened = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t t = p + i * 36;
        const float lx0 = rdf(t), ly0 = rdf(t + 4), sx = rdf(t + 8), sy = rdf(t + 12);
        if (sx == 0.0f || sy == 0.0f) continue;
        const float hx0 = xf.hud_x(lx0), hx1 = xf.hud_x(lx0 + sx);
        const float hya = xf.hud_y(ly0), hyb = xf.hud_y(ly0 + sy);
        const float hy0 = fminf(hya, hyb), hy1 = fmaxf(hya, hyb);
        if (!(fabsf(hx1 - hx0) > 0.0f && hy1 > hy0)) continue;
        const StripPrim prim{ StripPrim::TILE, t, mat, xf, hx0, hx1, hy0, hy1, 0.0f, false };
        if (handle_or_collect(prim, partials)) widened++;
    }
    return widened;
}

void widen_fullwidth()
{
    if (!guest_ok(s.fc)) return;
    const uint32_t data = vm_read32(s.fc + 0x44), n = vm_read32(s.fc + 0x48);
    if (!n || n > 4096u || !guest_ok(data) || n > (0xF0000000u - data) / 16u) return;
    unsigned tri = 0, tiles = 0, batches = 0;
    std::vector<StripPrim> partials;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t list = data + i * 16, items = vm_read32(list + 4), cnt = vm_read32(list + 8);
        if (!cnt || cnt > 0x10000u || !guest_ok(items) || cnt > (0xF0000000u - items) / 4u) continue;
        for (uint32_t j = 0; j < cnt; j++) {
            const uint32_t item = vm_read32(items + j * 4);
            if (!guest_ok(item)) continue;
            const uint32_t vt = vm_read32(item), b = vm_read32(item + 4);
            const unsigned got = vt == kTrianglesVt ? widen_triangles(b, partials)
                               : vt == kTilesVt     ? widen_tiles(b, partials)
                                                    : 0;
            if (got) { batches++; if (vt == kTrianglesVt) tri += got; else tiles += got; }
        }
    }
    /* Multi-primitive horizontal strips at matching [hy0, hy1] (<= 2.5f
     * tolerance: end tiles of composite ornamental borders like the title
     * screen and DrawYesNo differ by ~1 HUD pixel + float rounding) whose
     * union spans 0..1280 continuously (e.g. split [0..640]+[640..1280] or
     * tiled ornamental borders): linearly remap x from [0, 1280] to [l, r],
     * keeping y and uv untouched. */
    std::vector<size_t> band, strip;
    for (size_t i = 0; i < partials.size(); i++) {
        /* Only a left-edge primitive can start a strip. Other pieces can
         * occur earlier in draw order, especially on mirrored borders. */
        if (partials[i].widened || fminf(partials[i].hx0, partials[i].hx1) > 0.5f ||
            fmaxf(partials[i].hx0, partials[i].hx1) <= 0.5f) continue;
        band.clear();
        for (size_t j = 0; j < partials.size(); j++) {
            if (partials[j].widened) continue;
            if (fabsf(partials[j].hy0 - partials[i].hy0) <= 2.5f &&
                fabsf(partials[j].hy1 - partials[i].hy1) <= 2.5f) {
                band.push_back(j);
            }
        }
        if (band.size() < 2) continue;
        std::sort(band.begin(), band.end(), [&](size_t a, size_t b) {
            return fminf(partials[a].hx0, partials[a].hx1) < fminf(partials[b].hx0, partials[b].hx1);
        });
        bool started = false;
        float reach = 0.0f;
        strip.clear();
        for (size_t idx : band) {
            const float lo = fminf(partials[idx].hx0, partials[idx].hx1);
            const float hi = fmaxf(partials[idx].hx0, partials[idx].hx1);
            if (!started) {
                if (lo <= 0.5f && hi > 0.5f) {
                    started = true;
                    reach = hi;
                    strip.push_back(idx);
                }
            } else if (lo <= reach + 1.0f) {
                if (hi > reach) reach = hi;
                strip.push_back(idx);
            }
        }
        if (!started || reach < 1279.5f || strip.size() < 2) continue;
        for (size_t idx : strip) {
            StripPrim& p = partials[idx];
            write_prim_x(p, p.xf.remap_hud_x(p.hx0), p.xf.remap_hud_x(p.hx1));
            p.widened = true;
            if (p.kind == StripPrim::QUAD) tri++; else tiles++;
            batches++;
        }
    }
    static const bool log = getenv("DOD3_HUD_WIDEN_LOG") != nullptr;
    static unsigned last_t, last_b;
    if (log && (tri != last_t || batches != last_b)) {
        last_t = tri; last_b = batches;
        fprintf(stderr, "[hud] widened %u quads, %u tiles in %u batches\n", tri, tiles, batches);
    }
}

void end()
{
    if (!s.on) return;
    if (s.ox > s.bx + 0.5f) widen_fullwidth();
    s.on = s.full = s.radar = s.pause = false;
    if (const uint32_t e = top())
        for (uint32_t i = 0; i < kEntrySize / 4; i++) vm_write32(e + 4 * i, s.orig[i]);
    for (uint32_t i = 0; i < 2; i++) {
        vm_write32(s.canvas + kCanvasClipX + 4 * i, s.clip[i]);
        vm_write32(s.canvas + kCanvasSizeX + 4 * i, s.size[i]);
    }
}

/* A point projected onto the canvas's clip rectangle -- the view's place
 * for it, spread over (cx, cy) -> the one that lands on that place of the
 * view under the fit. */
void map_back(uint32_t a)
{
    const float cx = rdf(s.canvas + kCanvasClipX), cy = rdf(s.canvas + kCanvasClipY);
    if (!(cx > 0.0f && cy > 0.0f)) return;
    const float x = s.bx + rdf(a) * s.bw / cx, y = s.by + rdf(a + 4) * s.bh / cy;
    wrf(a, (x - s.ox) / s.k);
    wrf(a + 4, (y - s.oy) / s.k);
}

/* UCanvas::execProject(FFrame&, RESULT_DECL): the FVector it returns. */
void hook_canvas_project(ppu_context* ctx)
{
    const uint32_t self = (uint32_t)ctx->gpr[3], result = (uint32_t)ctx->gpr[5];
    DOD3_FN_CANVAS_PROJECT(ctx);
    dod3_drain(ctx);
    if (s.on && !s.full && !s.radar && self == s.canvas && result) map_back(result);
}

/* ASqex03GameHUD::CalcTransformPosition: the screen positions of the points
 * registered this frame, a TArray of (x, y). */
void hook_hud_calc_transform(ppu_context* ctx)
{
    const uint32_t hud = (uint32_t)ctx->gpr[3];
    DOD3_FN_HUD_CALC_TRANSFORM(ctx);
    dod3_drain(ctx);
    if (!s.on || s.full || s.radar || vm_read32(hud + DOD3_O_HUD_CANVAS) != s.canvas) return;
    const uint32_t d = vm_read32(hud + DOD3_O_HUD_SCREEN_POS);
    const int n = (int)vm_read32(hud + DOD3_O_HUD_SCREEN_POS + 4);
    for (int i = 0; d && i < n && i < 1024; i++) {
        const uint32_t a = d + 8u * (uint32_t)i;
        if (rdf(a) == kOffScreen && rdf(a + 4) == kOffScreen) continue;
        map_back(a);
    }
}

}  // namespace

void dod3_hud_aspect(int phase, uint32_t canvas, bool on)
{
    switch (phase) {
    case 1: {
        int w, h;
        const float ar = on ? canvas_aspect(canvas, &w, &h) : 0.0f;
        rsx_present_set_content_aspect(ar);
        static float told = -1.0f;
        static const bool log = getenv("DOD3_ASPECT_LOG") != nullptr;
        if (log && ar != told) fprintf(stderr, "[hud] the view: %.4f (%dx%d canvas)\n", ar, w, h);
        told = ar;
        begin(ar != 0.0f ? canvas : 0);
        if (!s.on) {   /* the HUD as the title draws it */
            s_fit_k.store(1.0f, std::memory_order_relaxed);
            s_fit_ox.store(0.0f, std::memory_order_relaxed);
            s_fit_oy.store(0.0f, std::memory_order_relaxed);
        }
        break;
    }
    case 0: end(); break;
    case 2:
        if (s.on && !s.full) {
            set_fill();
            s.full = true;
        }
        break;
    case 3:
        if (s.on && s.full) {
            set_fit();
            s.full = false;
        }
        break;
    case 4:
        if (s.on && !s.full && !s.radar) {
            set_radar();
            s.radar = true;
        }
        break;
    case 5:
        if (s.on && s.radar) {
            set_fit();
            s.radar = false;
        }
        break;
    case 7:
    case 8:
        s.pause = phase == 7;
        if (s.on && !s.full && !s.radar) set_fit();
        break;
    }
}

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));

void dod3_hud_aspect_install()
{
    ppu_register_function(DOD3_A_CANVAS_PROJECT, hook_canvas_project);
    ppu_register_function(DOD3_A_HUD_CALC_TRANSFORM, hook_hud_calc_transform);
}
#else
/* 1.00: the present is told the view's shape; the HUD is left as it is (its
 * markers' hooks are 1.01's). */
void dod3_hud_aspect(int phase, uint32_t canvas, bool on)
{
    int w, h;
    if (phase == 1) rsx_present_set_content_aspect(on ? canvas_aspect(canvas, &w, &h) : 0.0f);
}
void dod3_hud_aspect_install() {}
#endif

void dod3_hud_from_frame(float fx, float fy, float* hx, float* hy)
{
    const float k = s_fit_k.load(std::memory_order_relaxed);
    *hx = (fx - s_fit_ox.load(std::memory_order_relaxed)) / k;
    *hy = (fy - s_fit_oy.load(std::memory_order_relaxed)) / k;
}
