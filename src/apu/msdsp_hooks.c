/*
 * apu/msdsp_hooks.c -- native fast paths in MultiStream's DSP plugin.
 *
 * The MultiStream mixer (SPU task image 1) loads a block of DSP plugins at LS
 * 0x37000 (tools/make_spu_overlays.py lifts it as spu_ovl_msdsp_37000). Two
 * loops in it are half of that task's time, and the task runs at
 * user-interactive QoS in scenes that have every core busy. Both are the
 * same biquad over a 512-sample block,
 *
 *     y = c0*x + c1*x1 + c2*x2 + c3*y1 + c4*y2
 *
 * compiled without optimisation: every variable lives in the stack frame and
 * is reloaded each sample, so the lifted body is ~40 local-store accesses and
 * a trip through the dispatcher per sample.
 *
 *   0x39350 (count at sp+0x30, test at 0x3957C): the filter state is an array
 *            [x1, x2, y1, y2] at the pointer in sp+0x70
 *   0x39630 (count at sp+0x20, test at 0x397D8): the same filter with the
 *            state copied into the frame at sp+0xA0
 * Frame slots: sp+0x50 coefficients c0..c4, sp+0x80 out, sp+0x90 in.
 *
 * Each hook does every sample but the last natively -- the same reads and
 * writes of local store in the same order, so an in-place block (out == in)
 * comes out the same -- then falls through and the lifted body runs the last
 * one, which leaves every register as it always was. The arithmetic is the
 * lifted code's: single-precision multiplies and adds in its order, never
 * fused, with the SPU's rounding (plain C floats had been a few bits off on
 * almost every block): on x86-64 with FMA and on AArch64 (clang) the host's
 * own under round toward zero, as the SPU regions do, else the SPU helpers
 * (spu_fm/spu_fa).
 *
 * DOD3_MSDSP_NATIVE=0 turns the hooks off (as does DOD3_SPU_NATIVE=0).
 * DOD3_SPU_NATIVE_CHECK=1 runs each hooked loop from the same state with the
 * hook and without it, to its exit, compares every register, the whole local
 * store, the pc and the next transfer, and keeps the lifted result.
 */
#include "spu_context.h"
#include "spu_helpers.h"
#include "cpu/spu_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

void spu_ovl_msdsp_37000_spu_func_00039350(spu_context* ctx);
void spu_ovl_msdsp_37000_spu_func_00039630(spu_context* ctx);

/* DOD3_AB-style run-time switch; -1 undecided. */
int g_dod3_msdsp_hook = -1;

static _Thread_local int t_mode;   /* 0 normal, 1 check run with the hook, 2 check run without */

static int msdsp_on(void)
{
    if (g_dod3_msdsp_hook < 0) {
        const char* e = getenv("DOD3_MSDSP_NATIVE");
        const char* a = getenv("DOD3_SPU_NATIVE");
        g_dod3_msdsp_hook = !((e && e[0] == '0') || (a && a[0] == '0'));
    }
    /* A local-store watch or probe sees every access the lifted code makes. */
    return g_dod3_msdsp_hook && !g_spu_ls_watch_n && !g_spu_smc_watch && !g_spu_ls_probe;
}
static int msdsp_checking(void)
{
    static int on = -1;
    if (on < 0) on = getenv("DOD3_SPU_NATIVE_CHECK") ? 1 : 0;
    return on;
}

/* Local store is big-endian; a word at a 4-aligned address. One load and a byte swap (spu_context.h's, as its own
 * accessors do): clang on AArch64 left the byte-by-byte form as four loads, and the biquads make some twenty a sample. */
static inline uint32_t rd32(const uint8_t* ls, uint32_t a)
{
    const uint8_t* p = ls + (a & ~3u & SPU_LS_MASK);
#ifdef SPU_LS_FAST
    uint32_t w;
    memcpy(&w, p, 4);
    return SPU_BSWAP32(w);
#else
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
#endif
}
static inline void wr32(uint8_t* ls, uint32_t a, uint32_t w)
{
    uint8_t* p = ls + (a & ~3u & SPU_LS_MASK);
#ifdef SPU_LS_FAST
    w = SPU_BSWAP32(w);
    memcpy(p, &w, 4);
#else
    p[0] = (uint8_t)(w >> 24);
    p[1] = (uint8_t)(w >> 16);
    p[2] = (uint8_t)(w >> 8);
    p[3] = (uint8_t)w;
#endif
}

/* One lane of the SPU's own single-precision multiply and add (spu_helpers.h), which round as the SPU does: toward
 * zero, no denormals, an extended range instead of infinities -- plain C floats came out a few bits off on almost
 * every block. Ordinary operands with an ordinary result: the product (exact in a double), or the sum when the
 * exponents are within 29 of each other (exact too), cut to 24 bits; a zero sum is +0. Everything else is the
 * helper's. Silence takes the zero shortcuts. The same as the helpers on 50 million random and edge-case pairs
 * (their AVX2, SSE4.1 and scalar forms). */
static inline u128 lane0(uint32_t a)
{
    u128 v;
    memset(&v, 0, sizeof v);
    v._u32[0] = a;
    return v;
}
static inline int rz_word(double d, uint32_t* out)
{
    uint64_t u;
    memcpy(&u, &d, 8);
    const int e = (int)((u >> 52) & 0x7FF) - 1023;
    if (e < -126 || e > 127) return 0;
    u &= ~((1ull << 29) - 1);
    memcpy(&d, &u, 8);
    const float f = (float)d;
    memcpy(out, &f, 4);
    return 1;
}
static inline uint32_t sfm(uint32_t a, uint32_t b)
{
    const uint32_t ea = (a >> 23) & 0xFF, eb = (b >> 23) & 0xFF;
    if (!ea || !eb) return 0;   /* a zero factor (a denormal is one to the SPU): +0 */
    if (ea - 1u < 254u && eb - 1u < 254u) {
        float x, y;
        uint32_t r;
        memcpy(&x, &a, 4);
        memcpy(&y, &b, 4);
        if (rz_word((double)x * (double)y, &r)) return r;
    }
    return spu_fm(lane0(a), lane0(b))._u32[0];
}
static inline uint32_t sfa(uint32_t a, uint32_t b)
{
    const uint32_t ea = (a >> 23) & 0xFF, eb = (b >> 23) & 0xFF;
    if (!ea && !eb) return 0;                /* zero plus zero: +0 */
    if (!ea && eb - 1u < 254u) return b;     /* zero plus an ordinary number: that number */
    if (!eb && ea - 1u < 254u) return a;
    if (ea - 1u < 254u && eb - 1u < 254u && (ea > eb ? ea - eb : eb - ea) > 29) {
        /* far apart: the exact sum is within one unit of the larger, toward the smaller's sign */
        const uint32_t big = (a & 0x7FFFFFFF) > (b & 0x7FFFFFFF) ? a : b, small = big == a ? b : a;
        if (((big ^ small) & 0x80000000u) == 0) return big;               /* same signs: cut back to big */
        if ((big & 0x7FFFFFFF) != 0x00800000u) return big - 1;           /* one step toward zero */
    }
    if (ea - 1u < 254u && eb - 1u < 254u && (ea > eb ? ea - eb : eb - ea) <= 29) {
        float x, y;
        uint32_t r;
        memcpy(&x, &a, 4);
        memcpy(&y, &b, 4);
        const double sum = (double)x + (double)y;
        if (sum == 0.0) return 0;
        if (rz_word(sum, &r)) return r;
    }
    return spu_fa(lane0(a), lane0(b))._u32[0];
}

/* The same results in the host's own single precision, as the SPU regions do (ps3recomp runtime/spu/spu_region.h):
 * with the rounding mode toward zero, denormals read and made as zero (MXCSR 0xFFC0), a multiply, add or fused
 * multiply-add is the SPU's to the bit while the result is in range; a zero comes out +0, as the SPU's always is.
 * Where any lane's result is FLT_MAX or beyond (an overflow, or an operand the SPU reads as an ordinary number and the
 * host as an infinity or NaN), the exact helper gives that operation. A loop sets the mode before it and puts the
 * thread's own back after it; the exact helpers run under the thread's own. x86-64 with FMA (not the NoAVX2 build),
 * and AArch64 with clang or GCC 12+ through spu_region_neon.h: the same operations in NEON, MXCSR's mode as FPCR's
 * (RMode toward zero with FZ); elsewhere the helpers above. */
#if (defined(__x86_64__) || defined(_M_X64)) && defined(__FMA__)
#include <immintrin.h>
#define MSD_RZ 1
#define MSD_VREG "+x"
#elif defined(__aarch64__) && (defined(__clang__) || __GNUC__ >= 12) && !defined(SPU_SCALAR_HELPERS)
#include "spu_region_neon.h"
#define MSD_RZ 1
#define MSD_VREG "+w"
#endif
#if MSD_RZ
typedef __m128i v4;
static inline v4 rz_k(v4 v) { __asm__("" : MSD_VREG(v)); return v; }   /* nothing is folded or moved across the mode */
static inline v4 v_in(u128 a) { v4 v; memcpy(&v, &a, 16); return rz_k(v); }
static inline u128 v_out(v4 v) { u128 a; memcpy(&a, &v, 16); return a; }
static inline uint32_t rz_begin(void)
{
    const uint32_t csr = _mm_getcsr();
    __asm__ volatile("" ::: "memory");
    _mm_setcsr(0xFFC0u);
    __asm__ volatile("" ::: "memory");
    return csr;
}
static inline void rz_end(uint32_t csr)
{
    __asm__ volatile("" ::: "memory");
    _mm_setcsr(csr);
    __asm__ volatile("" ::: "memory");
}
/* any lane at FLT_MAX or beyond */
static inline int rz_bad(v4 r)
{
    const v4 m = _mm_add_epi32(r, r), k = _mm_set1_epi32((int)0xFEFFFFFEu);
    return _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(_mm_max_epu32(m, k), m)));
}
static inline v4 rz_canon(v4 r) { return _mm_andnot_si128(_mm_cmpeq_epi32(_mm_add_epi32(r, r), _mm_setzero_si128()), r); }
/* A lane at FLT_MAX or beyond. On x86-64 the thread's own mode goes back for the exact helper, which is cheap there.
 * An FPCR write is not (~20 ns a pair on an M1, more with work in flight), and the filters' vectors carry lanes the
 * SPU reads as ordinary numbers and the host as infinities often enough that the two-coefficient filter (0x37218)
 * spent three times its own time switching: on AArch64 those lanes come from the exact integer forms (spu__*_lane,
 * which do not depend on the mode, as the SPU regions' do), under the mode as it is, and the others are the host's. */
#if defined(__aarch64__)
#define MSD_LANES 1
#else
#define MSD_LANES 0
#endif
#define RZ_OP(name, expr, exact, lane, ...)                                        \
    static inline u128 name(__VA_ARGS__, uint32_t csr)                              \
    {                                                                               \
        const v4 r = rz_k(_mm_castps_si128(expr));                                  \
        const int m = rz_bad(r);                                                    \
        if (__builtin_expect(!m, 1)) return v_out(rz_canon(r));                     \
        if (MSD_LANES) {                                                            \
            u128 o = v_out(rz_canon(r));                                            \
            for (int i = 0; i < 4; i++)                                             \
                if (m >> i & 1) o._u32[i] = lane;                                   \
            return o;                                                               \
        }                                                                           \
        rz_end(csr);                                                                \
        const u128 x = exact;                                                       \
        (void)rz_begin();                                                           \
        return x;                                                                   \
    }
#define F(v) _mm_castsi128_ps(v_in(v))
RZ_OP(hfm, _mm_mul_ps(F(a), F(b)), spu_fm(a, b), spu__fm_lane(a._u32[i], b._u32[i]), u128 a, u128 b)
RZ_OP(hfa, _mm_add_ps(F(a), F(b)), spu_fa(a, b), spu__fa_lane(a._u32[i], b._u32[i]), u128 a, u128 b)
RZ_OP(hfma, _mm_fmadd_ps(F(a), F(b), F(c)), spu_fma(a, b, c),                                     /* a*b + c */
      spu__fma_lane(a._u32[i], b._u32[i], c._u32[i], 0, 0), u128 a, u128 b, u128 c)
RZ_OP(hfnms, _mm_fnmadd_ps(F(a), F(b), F(c)), spu_fnms(a, b, c),                                  /* c - a*b */
      spu__fma_lane(a._u32[i], b._u32[i], c._u32[i], 0x80000000u, 0), u128 a, u128 b, u128 c)
#undef F
/* the same in registers, for a chain of them */
static inline v4 vfma(v4 a, v4 b, v4 c, uint32_t csr)
{
    const v4 r = rz_k(_mm_castps_si128(_mm_fmadd_ps(_mm_castsi128_ps(a), _mm_castsi128_ps(b), _mm_castsi128_ps(c))));
    const int m = rz_bad(r);
    if (__builtin_expect(!m, 1)) return rz_canon(r);
    if (MSD_LANES) {
        const u128 x = v_out(a), y = v_out(b), z = v_out(c);
        u128 o = v_out(rz_canon(r));
        for (int i = 0; i < 4; i++)
            if (m >> i & 1) o._u32[i] = spu__fma_lane(x._u32[i], y._u32[i], z._u32[i], 0, 0);
        return v_in(o);
    }
    rz_end(csr);
    const u128 x = spu_fma(v_out(a), v_out(b), v_out(c));
    (void)rz_begin();
    return v_in(x);
}
/* one lane: the host's scalar multiply and add under the mode set */
#if defined(__aarch64__)
#define MSD_SCALAR(name, op)                                                        \
    static inline uint32_t name(uint32_t a, uint32_t b)                             \
    {                                                                               \
        float x, y, r;                                                              \
        memcpy(&x, &a, 4);                                                          \
        memcpy(&y, &b, 4);                                                          \
        __asm__("" : "+w"(x), "+w"(y));                                             \
        r = x op y;                                                                 \
        __asm__("" : "+w"(r));                                                      \
        uint32_t w;                                                                 \
        memcpy(&w, &r, 4);                                                          \
        return w;                                                                   \
    }
MSD_SCALAR(rz_smul, *)
MSD_SCALAR(rz_sadd, +)
#undef MSD_SCALAR
#else
static inline uint32_t rz_smul(uint32_t a, uint32_t b)
{
    return (uint32_t)_mm_cvtsi128_si32(
        rz_k(_mm_castps_si128(_mm_mul_ss(_mm_castsi128_ps(rz_k(_mm_cvtsi32_si128((int)a))),
                                         _mm_castsi128_ps(rz_k(_mm_cvtsi32_si128((int)b)))))));
}
static inline uint32_t rz_sadd(uint32_t a, uint32_t b)
{
    return (uint32_t)_mm_cvtsi128_si32(
        rz_k(_mm_castps_si128(_mm_add_ss(_mm_castsi128_ps(rz_k(_mm_cvtsi32_si128((int)a))),
                                         _mm_castsi128_ps(rz_k(_mm_cvtsi32_si128((int)b)))))));
}
#endif
static inline uint32_t hsfm(uint32_t a, uint32_t b, uint32_t csr)
{
    const uint32_t w = rz_smul(a, b);
    if (__builtin_expect((uint32_t)(w << 1) < 0xFEFFFFFEu, 1)) return w << 1 ? w : 0;
    if (MSD_LANES) return spu__fm_lane(a, b);
    rz_end(csr);
    const uint32_t x = sfm(a, b);
    (void)rz_begin();
    return x;
}
static inline uint32_t hsfa(uint32_t a, uint32_t b, uint32_t csr)
{
    const uint32_t w = rz_sadd(a, b);
    if (__builtin_expect((uint32_t)(w << 1) < 0xFEFFFFFEu, 1)) return w << 1 ? w : 0;
    if (MSD_LANES) return spu__fa_lane(a, b);
    rz_end(csr);
    const uint32_t x = sfa(a, b);
    (void)rz_begin();
    return x;
}
#else
static inline uint32_t rz_begin(void) { return 0; }
static inline void rz_end(uint32_t csr) { (void)csr; }
static inline u128 hfm(u128 a, u128 b, uint32_t csr) { (void)csr; return spu_fm(a, b); }
static inline u128 hfa(u128 a, u128 b, uint32_t csr) { (void)csr; return spu_fa(a, b); }
static inline u128 hfma(u128 a, u128 b, u128 c, uint32_t csr) { (void)csr; return spu_fma(a, b, c); }
static inline u128 hfnms(u128 a, u128 b, u128 c, uint32_t csr) { (void)csr; return spu_fnms(a, b, c); }
static inline uint32_t hsfm(uint32_t a, uint32_t b, uint32_t csr) { (void)csr; return sfm(a, b); }
static inline uint32_t hsfa(uint32_t a, uint32_t b, uint32_t csr) { (void)csr; return sfa(a, b); }
#endif

/* DOD3_MSDSP_FAST=1: the biquads in plain C floats, as they were before 2026-12: a few bits off the lifted code's on
 * almost every block (inaudible), and about a third of the exact form's time on a Steam Deck -- for a machine where
 * the mixer task is the bottleneck. The check mode then reports the biquads as differing, as it always did. */
static int biquad_fast(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("DOD3_MSDSP_FAST"); on = e && e[0] == '1'; }
    return on;
}
static inline uint32_t bq_mul(uint32_t a, uint32_t b, uint32_t csr)
{
    if (!biquad_fast()) return hsfm(a, b, csr);
    float x, y;
    memcpy(&x, &a, 4); memcpy(&y, &b, 4);
    const float r = x * y;
    uint32_t w; memcpy(&w, &r, 4);
    return w;
}
static inline uint32_t bq_add(uint32_t a, uint32_t b, uint32_t csr)
{
    if (!biquad_fast()) return hsfa(a, b, csr);
    float x, y;
    memcpy(&x, &a, 4); memcpy(&y, &b, 4);
    const float r = x + y;
    uint32_t w; memcpy(&w, &r, 4);
    return w;
}

/* 0x39350: state in the array at sp+0x70. Every sample before the last. */
static void biquad_a_forward(spu_context* ctx)
{
    uint8_t* ls = ctx->ls;
    const uint32_t sp = ctx->gpr[1]._u32[0] & SPU_LS_MASK;
    int32_t i = (int32_t)rd32(ls, sp + 0x30);
    if (i >= 511) return;
    const uint32_t c = rd32(ls, sp + 0x50), s = rd32(ls, sp + 0x70);
    uint32_t out = rd32(ls, sp + 0x80), in = rd32(ls, sp + 0x90);
    if ((c | s | out | in) & 3u) return;          /* the lifted code then */
    const uint32_t csr = biquad_fast() ? 0 : rz_begin();
    for (; i < 511; i++) {
        uint32_t t, y;
        y = bq_mul(rd32(ls, c), rd32(ls, in), csr);
        t = bq_mul(rd32(ls, c + 4), rd32(ls, s), csr);
        y = bq_add(y, t, csr);
        t = bq_mul(rd32(ls, c + 8), rd32(ls, s + 4), csr);
        y = bq_add(y, t, csr);
        t = bq_mul(rd32(ls, c + 12), rd32(ls, s + 8), csr);
        y = bq_add(y, t, csr);
        t = bq_mul(rd32(ls, c + 16), rd32(ls, s + 12), csr);
        y = bq_add(y, t, csr);
        wr32(ls, out, y);
        wr32(ls, s + 4, rd32(ls, s));             /* x2 = x1 */
        wr32(ls, s, rd32(ls, in));                /* x1 = x (re-read: out may be in) */
        in += 4;
        wr32(ls, s + 12, rd32(ls, s + 8));        /* y2 = y1 */
        wr32(ls, s + 8, rd32(ls, out));           /* y1 = y  */
        out += 4;
    }
    if (!biquad_fast()) rz_end(csr);
    wr32(ls, sp + 0x30, (uint32_t)i);
    wr32(ls, sp + 0x80, out);
    wr32(ls, sp + 0x90, in);
}

/* 0x39630: state in the frame at sp+0xA0. Every sample before the last. */
static void biquad_b_forward(spu_context* ctx)
{
    uint8_t* ls = ctx->ls;
    const uint32_t sp = ctx->gpr[1]._u32[0] & SPU_LS_MASK;
    int32_t j = (int32_t)rd32(ls, sp + 0x20);
    if (j >= 511) return;
    const uint32_t c = rd32(ls, sp + 0x50), st = sp + 0xA0;
    uint32_t out = rd32(ls, sp + 0x80), in = rd32(ls, sp + 0x90);
    if ((c | out | in) & 3u) return;
    const uint32_t csr = biquad_fast() ? 0 : rz_begin();
    for (; j < 511; j++) {
        uint32_t t, y;
        y = bq_mul(rd32(ls, c), rd32(ls, in), csr);
        t = bq_mul(rd32(ls, c + 4), rd32(ls, st), csr);
        y = bq_add(y, t, csr);
        t = bq_mul(rd32(ls, c + 8), rd32(ls, st + 4), csr);
        y = bq_add(y, t, csr);
        t = bq_mul(rd32(ls, c + 12), rd32(ls, st + 8), csr);
        y = bq_add(y, t, csr);
        t = bq_mul(rd32(ls, c + 16), rd32(ls, st + 12), csr);
        y = bq_add(y, t, csr);
        wr32(ls, out, y);
        wr32(ls, st + 4, rd32(ls, st));
        wr32(ls, st, rd32(ls, in));
        in += 4;
        wr32(ls, st + 12, rd32(ls, st + 8));
        wr32(ls, st + 8, rd32(ls, out));
        out += 4;
    }
    if (!biquad_fast()) rz_end(csr);
    wr32(ls, sp + 0x20, (uint32_t)j);
    wr32(ls, sp + 0x80, out);
    wr32(ls, sp + 0x90, in);
}

static int biquad_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("DOD3_MSDSP_BIQUAD"); on = !(e && e[0] == '0'); }
    return on;
}

static unsigned long long s_checked, s_bad;
/* Run a hooked loop from its body to `stop` both ways and compare. */
static int check(spu_context* ctx, void (*body)(spu_context*), uint32_t stop)
{
    const int bad = dod3_spu_check_both(ctx, body, stop, &t_mode, 1, 2);
    s_checked++;
    if ((s_checked % 4000) == 0 || (bad && s_bad < 8))
        fprintf(stderr, "[spu-native-check] msdsp biquads: %llu compared, %llu mismatched%s\n", s_checked,
                s_bad + (bad ? 1 : 0), bad ? " -- MISMATCH" : "");
    if (bad && s_bad < 4) {   /* what differs: registers and local-store words, native against lifted */
        dod3_spu_scratch* sc = dod3_spu_check_scratch();
        int shown = 0;
        for (int r = 0; r < 128 && shown < 12; r++)
            for (int l = 0; l < 4; l++)
                if (sc->ga[r]._u32[l] != ctx->gpr[r]._u32[l] && shown++ < 12)
                    fprintf(stderr, "[spu-native-check]   r%d.%d native %08X lifted %08X\n", r, l, sc->ga[r]._u32[l],
                            ctx->gpr[r]._u32[l]);
        for (uint32_t a = 0; a < SPU_LS_SIZE && shown < 24; a += 4)
            if (memcmp(sc->la + a, ctx->ls + a, 4) && shown++ < 24)
                fprintf(stderr, "[spu-native-check]   ls %05X native %08X lifted %08X\n", a, rd32(sc->la, a), rd32(ctx->ls, a));
    }
    if (bad) s_bad++;
    return 1;   /* the lifted result stands; the trampoline is set */
}

int dod3_msdsp_biquad_a_hook(spu_context* ctx)
{
    if (t_mode == 2 || !msdsp_on() || !biquad_on()) return 0;
    if (t_mode == 0 && msdsp_checking()) return check(ctx, spu_ovl_msdsp_37000_spu_func_00039350, 0x397D8u);
    biquad_a_forward(ctx);
    return 0;   /* the lifted body runs the last sample */
}

int dod3_msdsp_biquad_b_hook(spu_context* ctx)
{
    if (t_mode == 2 || !msdsp_on() || !biquad_on()) return 0;
    if (t_mode == 0 && msdsp_checking()) return check(ctx, spu_ovl_msdsp_37000_spu_func_00039630, 0x397ECu);
    biquad_b_forward(ctx);
    return 0;
}


/* 0x37C38: the plugin block's reverb, one 98-instruction loop over a 512-sample block in place. Four combs (delay
 * lines at base+0xC0, base+r33, base+r32, base+r31; their indices the lanes of r17, each wrapping past its lane of
 * r41) through one-pole damping in r23, and two more delay lines (base+r30, base+r29; indices lanes 0 and 1 of r34,
 * wrapping past r45) through r25:
 *     s1 = s1*k49 + [A B C D]*k47      written back: s1*k51 + x
 *     s2 = s2*k48 + [F E 0 0]*k46      written back: s2*k50 + x
 *     out = (A+F + C) + (B+E + D)
 * The masks that put the lanes together are checked against the values the plugin sets (else the lifted code), and
 * the arithmetic is the SPU helpers' on the same vectors, so every lane comes out as the lifted loop's. Reads and
 * writes go in the lifted order, words where it moves quadwords (the same bytes, also if lines overlap). Every
 * sample but the last; the lifted body runs that one and leaves the rest of the registers as ever. */
static int reverb_masks_ok(const spu_context* ctx)
{
    static const uint32_t m[5][4] = {
        { 0x10111213, 0x00010203, 0x18191A1B, 0x1C1D1E1F },   /* r38: [b0 a0 b2 b3] */
        { 0x00010203, 0x14151617, 0x18191A1B, 0x1C1D1E1F },   /* r39: [a0 b1 b2 b3] */
        { 0x00010203, 0x00010203, 0x00010203, 0x00010203 },   /* r40: a0 in every lane */
        { 0x10111213, 0x14151617, 0x00010203, 0x1C1D1E1F },   /* r43: [b0 b1 a0 b3] */
        { 0x10111213, 0x14151617, 0x18191A1B, 0x00010203 },   /* r44: [b0 b1 b2 a0] */
    };
    static const int reg[5] = { 38, 39, 40, 43, 44 };
    for (int k = 0; k < 5; k++)
        for (int l = 0; l < 4; l++)
            if (ctx->gpr[reg[k]]._u32[l] != m[k][l]) return 0;
    for (int l = 0; l < 4; l++)
        if (ctx->gpr[37]._u32[l]) return 0;
    return 1;
}
static inline u128 lanes4(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    u128 v;
    v._u32[0] = a; v._u32[1] = b; v._u32[2] = c; v._u32[3] = d;
    return v;
}
/* r = r + 1, and 0 where that is past the limit (signed): ai, cgt, andc */
static inline u128 step_wrap(u128 r, u128 lim)
{
    for (int l = 0; l < 4; l++) {
        const uint32_t n = r._u32[l] + 1;
        r._u32[l] = (int32_t)n > (int32_t)lim._u32[l] ? 0 : n;
    }
    return r;
}
static void reverb_forward(spu_context* ctx)
{
    uint8_t* ls = ctx->ls;
    u128* const g = ctx->gpr;
    const int32_t n = (int32_t)g[36]._u32[0], c = (int32_t)g[35]._u32[0];
    if (n - c < 2 || !reverb_masks_ok(ctx)) return;   /* one sample or none (or a count past n): the lifted code */
    const uint32_t base = g[28]._u32[0], oB = g[33]._u32[0], oC = g[32]._u32[0], oD = g[31]._u32[0];
    const uint32_t oF = g[30]._u32[0], oE = g[29]._u32[0];
    if ((base | oB | oC | oD | oF | oE | g[27]._u32[0]) & 3u) return;
    const u128 k46 = g[46], k47 = g[47], k48 = g[48], k49 = g[49], k50 = g[50], k51 = g[51], lim17 = g[41], lim34 = g[45];
    u128 s1 = g[23], s2 = g[25], i17 = g[17], i34 = g[34], out = g[27], cnt = g[35];
    const uint32_t csr = rz_begin();
    for (int32_t left = n - c - 1; left > 0; left--) {
        const uint32_t o = out._u32[0];
        const uint32_t aA = (i17._u32[0] << 2) + base + 0xC0, aB = (i17._u32[1] << 2) + base + oB;
        const uint32_t aC = (i17._u32[2] << 2) + base + oC, aD = (i17._u32[3] << 2) + base + oD;
        const uint32_t aF = (i34._u32[0] << 2) + base + oF, aE = (i34._u32[1] << 2) + base + oE;
        const uint32_t x = rd32(ls, o);
        const uint32_t A = rd32(ls, aA), B = rd32(ls, aB), C = rd32(ls, aC), D = rd32(ls, aD);
        const uint32_t E = rd32(ls, aE), F = rd32(ls, aF);
        const u128 xv = lanes4(x, x, x, x), v4 = lanes4(A, B, C, D), v3 = lanes4(F, E, 0, 0);
        s1 = hfm(s1, k49, csr);
        s2 = hfm(s2, k48, csr);
        s1 = hfma(v4, k47, s1, csr);
        const u128 w1 = hfma(s1, k51, xv, csr);
        const u128 sum = hfa(v4, v3, csr);
        s2 = hfma(v3, k46, s2, csr);
        const u128 w2 = hfma(s2, k50, xv, csr);
        const u128 half = hfa(sum, spu_rotqbyi(sum, 8), csr);
        const u128 all = hfa(half, spu_rotqbyi(half, 4), csr);
        wr32(ls, aA, w1._u32[0]);
        wr32(ls, aB, w1._u32[1]);
        wr32(ls, aC, w1._u32[2]);
        wr32(ls, aD, w1._u32[3]);
        wr32(ls, aF, w2._u32[0]);
        wr32(ls, aE, w2._u32[1]);
        wr32(ls, o, all._u32[0]);
        i17 = step_wrap(i17, lim17);
        i34 = step_wrap(i34, lim34);
        for (int l = 0; l < 4; l++) { out._u32[l] += 4; cnt._u32[l] += 1; }
    }
    rz_end(csr);
    g[23] = s1; g[25] = s2; g[17] = i17; g[34] = i34; g[27] = out; g[35] = cnt;
}

/* 0x37218: a two-coefficient recursive filter (k21, k20 in r21, r20; its state in r17 and r18), three samples a pass
 * at q (r15, 16 bytes a pass) and one at p (r16, the same), the count in r19 (+4 a pass) up to r22:
 *     y0 = k20*s18 + (k21*s17 + p)          -> p
 *     y1 = k20*s17 + (k21*y0 + q0)          -> q0
 *     y2 = k20*y0  + (k21*y1 + q1)          -> q1    (the next s18)
 *     y3 = k20*y1  + (k21*y2 + q2)          -> q2    (the next s17)
 * on the four words each read sees (its word and the rest of its quadword, as the SPU rotates them), through the SPU
 * helpers, so every lane of the state comes out as the lifted loop's; reads and writes in its order. Every pass but
 * the last. */
static inline u128 ls_at(spu_context* ctx, uint32_t a)   /* the quadword at a, rotated to a: its word first */
{
    return spu_rotqby(spu_ls_read128(ctx, a), lanes4(a, a, a, a));
}
#if MSD_RZ
static void filter2_forward(spu_context* ctx)   /* the state in registers through the pass */
{
    uint8_t* ls = ctx->ls;
    u128* const g = ctx->gpr;
    if ((g[15]._u32[0] | g[16]._u32[0]) & 3u) return;
    const v4 k20 = v_in(g[20]), k21 = v_in(g[21]);
    const int32_t lim = (int32_t)g[22]._u32[0];
    v4 s17 = v_in(g[17]), s18 = v_in(g[18]);
    u128 q = g[15], p = g[16], n = g[19];
    const uint32_t csr = rz_begin();
    while (lim > (int32_t)(n._u32[0] + 4)) {   /* the loop goes on after this pass: not the last */
        const uint32_t pa = p._u32[0], qa = q._u32[0];
        const v4 a = v_in(ls_at(ctx, pa)), x0 = v_in(ls_at(ctx, qa));
        const v4 y0 = vfma(k20, s18, vfma(k21, s17, a, csr), csr);
        wr32(ls, pa, (uint32_t)_mm_cvtsi128_si32(y0));
        const v4 x1 = v_in(ls_at(ctx, qa + 4));
        const v4 y1 = vfma(k20, s17, vfma(k21, y0, x0, csr), csr);
        wr32(ls, qa, (uint32_t)_mm_cvtsi128_si32(y1));
        const v4 x2 = v_in(ls_at(ctx, qa + 8));
        const v4 y2 = vfma(k20, y0, vfma(k21, y1, x1, csr), csr);
        wr32(ls, qa + 4, (uint32_t)_mm_cvtsi128_si32(y2));
        const v4 y3 = vfma(k20, y1, vfma(k21, y2, x2, csr), csr);
        wr32(ls, qa + 8, (uint32_t)_mm_cvtsi128_si32(y3));
        s17 = y3;
        s18 = y2;
        for (int l = 0; l < 4; l++) { p._u32[l] += 16; q._u32[l] += 16; n._u32[l] += 4; }
    }
    rz_end(csr);
    g[17] = v_out(s17); g[18] = v_out(s18); g[15] = q; g[16] = p; g[19] = n;
}
#else
static void filter2_forward(spu_context* ctx)
{
    uint8_t* ls = ctx->ls;
    u128* const g = ctx->gpr;
    if ((g[15]._u32[0] | g[16]._u32[0]) & 3u) return;
    const u128 k20 = g[20], k21 = g[21];
    const int32_t lim = (int32_t)g[22]._u32[0];
    u128 s17 = g[17], s18 = g[18], q = g[15], p = g[16], n = g[19];
    const uint32_t csr = rz_begin();
    while (lim > (int32_t)(n._u32[0] + 4)) {   /* the loop goes on after this pass: not the last */
        const uint32_t pa = p._u32[0], qa = q._u32[0];
        const u128 a = ls_at(ctx, pa), x0 = ls_at(ctx, qa);
        const u128 y0 = hfma(k20, s18, hfma(k21, s17, a, csr), csr);
        wr32(ls, pa, y0._u32[0]);
        const u128 x1 = ls_at(ctx, qa + 4);
        const u128 y1 = hfma(k20, s17, hfma(k21, y0, x0, csr), csr);
        wr32(ls, qa, y1._u32[0]);
        const u128 x2 = ls_at(ctx, qa + 8);
        const u128 y2 = hfma(k20, y0, hfma(k21, y1, x1, csr), csr);
        wr32(ls, qa + 4, y2._u32[0]);
        const u128 y3 = hfma(k20, y1, hfma(k21, y2, x2, csr), csr);
        wr32(ls, qa + 8, y3._u32[0]);
        s17 = y3;
        s18 = y2;
        for (int l = 0; l < 4; l++) { p._u32[l] += 16; q._u32[l] += 16; n._u32[l] += 4; }
    }
    rz_end(csr);
    g[17] = s17; g[18] = s18; g[15] = q; g[16] = p; g[19] = n;
}
#endif

void spu_ovl_msdsp_37000_spu_func_00037218(spu_context* ctx);
int dod3_msdsp_filter2_hook(spu_context* ctx)
{
    if (t_mode == 2 || !msdsp_on()) return 0;
    if (t_mode == 0 && msdsp_checking()) return check(ctx, spu_ovl_msdsp_37000_spu_func_00037218, 0x372C8u);
    filter2_forward(ctx);
    return 0;   /* the lifted body runs the last pass */
}

void spu_ovl_msdsp_37000_spu_func_00037C38(spu_context* ctx);
static int reverb_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("DOD3_MSDSP_REVERB"); on = !(e && e[0] == '0'); }
    return on;
}
int dod3_msdsp_reverb_hook(spu_context* ctx)
{
    if (t_mode == 2 || !msdsp_on() || !reverb_on()) return 0;
    if (t_mode == 0 && msdsp_checking()) return check(ctx, spu_ovl_msdsp_37000_spu_func_00037C38, 0x37DC0u);
    reverb_forward(ctx);
    return 0;   /* the lifted body runs the last sample */
}

/* 0x38940: the late reverb's diffuser, 512 samples in place, four at a time (128 passes; the count in r79 up to r86).
 * Four allpass stages in series on delay lines in local store. A stage's line is at base+12 (one word a sample), its
 * four read positions the lanes of an index vector, each +4 a pass and wrapping by the line's length:
 *
 *     stage   index  base  length  past     its previous reads
 *       A      r25   r82    r83    r89       r33
 *       B      r62   r66    r84    r87       r76
 *       C      r23   r65    r85    r88       r77
 *       D      r18   r64    r90    r81       r78
 *
 * Each stage reads its four delayed samples d, smooths them over the last eight it read (p, the previous pass's),
 *     s = k69*[p1 p2 p3 d0] + (k68*p + k70*d)
 * and with h = r61 (0.5) and x the stage's input (the first stage's is the buffer at r63)
 *     written back to the line:  h*s + x
 *     to the next stage:         s - h*x
 * The last stage's result times r91 plus the buffer at r67 goes back over r63's four samples; r63 and r67 move on 16.
 * The masks that put the lanes together (r72..r75, r80) are checked against the values the plugin sets, else the
 * lifted code runs it all. Every pass but the last, its reads and writes in the lifted loop's order, words where it
 * moves quadwords; the lifted body runs the last pass. */
static int late_masks_ok(const spu_context* ctx)
{
    static const uint32_t m[5][4] = {
        { 0x10111213, 0x14151617, 0x18191A1B, 0x00010203 },   /* r72: lane 3 */
        { 0x10111213, 0x14151617, 0x00010203, 0x1C1D1E1F },   /* r73: lane 2 */
        { 0x10111213, 0x00010203, 0x18191A1B, 0x1C1D1E1F },   /* r74: lane 1 */
        { 0x00010203, 0x14151617, 0x18191A1B, 0x1C1D1E1F },   /* r75: lane 0 */
        { 0x04050607, 0x08090A0B, 0x0C0D0E0F, 0x10111213 },   /* r80: [p1 p2 p3 d0] */
    };
    static const int reg[5] = { 72, 73, 74, 75, 80 };
    for (int k = 0; k < 5; k++)
        for (int l = 0; l < 4; l++)
            if (ctx->gpr[reg[k]]._u32[l] != m[k][l]) return 0;
    return 1;
}
typedef struct {
    u128 idx, prev;
    uint32_t base;
    u128 len, past;
} late_stage;
/* One stage: its four reads, the smoothing, its four writes; returns what goes on, keeps what it read. */
static inline u128 late_stage_run(uint8_t* ls, late_stage* st, u128 x, u128 h, u128 k68, u128 k69, u128 k70, uint32_t csr)
{
    uint32_t a[4];
    for (int l = 0; l < 4; l++) a[l] = st->base + 12u + (st->idx._u32[l] << 2);
    const u128 d = lanes4(rd32(ls, a[0]), rd32(ls, a[1]), rd32(ls, a[2]), rd32(ls, a[3]));
    const u128 p = st->prev;
    const u128 shifted = lanes4(p._u32[1], p._u32[2], p._u32[3], d._u32[0]);
    const u128 s = hfma(shifted, k69, hfma(p, k68, hfm(d, k70, csr), csr), csr);
    const u128 w = hfma(h, s, x, csr);
    for (int l = 0; l < 4; l++) wr32(ls, a[l], w._u32[l]);
    st->prev = d;
    for (int l = 0; l < 4; l++) {   /* ai 4, then less the length where past (signed) */
        const uint32_t n = st->idx._u32[l] + 4u;
        st->idx._u32[l] = (int32_t)n > (int32_t)st->past._u32[l] ? n - st->len._u32[l] : n;
    }
    return hfnms(h, x, s, csr);
}
static void late_forward(spu_context* ctx)
{
    uint8_t* ls = ctx->ls;
    u128* const g = ctx->gpr;
    const uint32_t left = g[86]._u32[0] - g[79]._u32[0];   /* passes to go, this one included */
    if (left < 2 || left > 0x10000u || !late_masks_ok(ctx)) return;
    if ((g[82]._u32[0] | g[66]._u32[0] | g[65]._u32[0] | g[64]._u32[0]) & 3u) return;
    if ((g[63]._u32[0] | g[67]._u32[0]) & 15u) return;
    const u128 h = g[61], k68 = g[68], k69 = g[69], k70 = g[70], k91 = g[91];
    late_stage st[4] = {
        { g[25], g[33], g[82]._u32[0], g[83], g[89] },
        { g[62], g[76], g[66]._u32[0], g[84], g[87] },
        { g[23], g[77], g[65]._u32[0], g[85], g[88] },
        { g[18], g[78], g[64]._u32[0], g[90], g[81] },
    };
    u128 io = g[63], src = g[67], cnt = g[79];
    const uint32_t csr = rz_begin();
    for (uint32_t n = left - 1; n > 0; n--) {
        const uint32_t o = io._u32[0], q = src._u32[0];
        u128 x = lanes4(rd32(ls, o), rd32(ls, o + 4), rd32(ls, o + 8), rd32(ls, o + 12));
        for (int k = 0; k < 4; k++) x = late_stage_run(ls, &st[k], x, h, k68, k69, k70, csr);
        const u128 add = lanes4(rd32(ls, q), rd32(ls, q + 4), rd32(ls, q + 8), rd32(ls, q + 12));
        const u128 y = hfma(x, k91, add, csr);
        for (int l = 0; l < 4; l++) wr32(ls, o + 4u * l, y._u32[l]);
        for (int l = 0; l < 4; l++) { io._u32[l] += 16; src._u32[l] += 16; cnt._u32[l] += 1; }
    }
    rz_end(csr);
    g[25] = st[0].idx; g[33] = st[0].prev;
    g[62] = st[1].idx; g[76] = st[1].prev;
    g[23] = st[2].idx; g[77] = st[2].prev;
    g[18] = st[3].idx; g[78] = st[3].prev;
    g[63] = io; g[67] = src; g[79] = cnt;
}

void spu_ovl_msdsp_37000_spu_func_00038940(spu_context* ctx);
static int late_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("DOD3_MSDSP_LATE"); on = !(e && e[0] == '0'); }
    return on;
}
int dod3_msdsp_late_hook(spu_context* ctx)
{
    if (t_mode == 2 || !msdsp_on() || !late_on()) return 0;
    if (t_mode == 0 && msdsp_checking()) return check(ctx, spu_ovl_msdsp_37000_spu_func_00038940, 0x38CF0u);
    late_forward(ctx);
    return 0;   /* the lifted body runs the last pass */
}

/* 0x371A8: a three-tap filter over a block, a quadword (four samples) a pass: each output is the input times r11 plus
 * two windows of it shifted back into the previous quadword (shufb of this one and the last with the masks in r15 and
 * r14) times r10 and r13. In at r24 + r7, out at r12 + r7, r7 +16 and the count r8 +1 a pass up to r23. Every pass but
 * the last; the lifted body runs that one and sets the rest of the registers. */
static void fir3_forward(spu_context* ctx)
{
    u128* const g = ctx->gpr;
    const uint32_t passes = g[23]._u32[0] - g[8]._u32[0];   /* the loop's, this one included */
    if (passes < 2 || passes > 0x10000u) return;
    const u128 k11 = g[11], k10 = g[10], k13 = g[13], m15 = g[15], m14 = g[14];
    const uint32_t in = g[24]._u32[0], out = g[12]._u32[0];
    u128 prev = g[9], off = g[7], cnt = g[8];
    const uint32_t csr = rz_begin();
    for (uint32_t n = passes - 1; n > 0; n--) {
        const u128 x = spu_ls_read128(ctx, off._u32[0] + in);
        const u128 y = hfma(spu_shufb(x, prev, m14), k13, hfma(spu_shufb(x, prev, m15), k10, hfm(x, k11, csr), csr), csr);
        prev = x;
        spu_ls_write128(ctx, off._u32[0] + out, y);
        for (int l = 0; l < 4; l++) { off._u32[l] += 16; cnt._u32[l] += 1; }
    }
    rz_end(csr);
    g[9] = prev; g[7] = off; g[8] = cnt;
}

static int fir3_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("DOD3_MSDSP_FIR3"); on = !(e && e[0] == '0'); }
    return on;
}
void spu_ovl_msdsp_37000_spu_func_000371A8(spu_context* ctx);
int dod3_msdsp_fir3_hook(spu_context* ctx)
{
    if (t_mode == 2 || !msdsp_on() || !fir3_on()) return 0;
    if (t_mode == 0 && msdsp_checking()) return check(ctx, spu_ovl_msdsp_37000_spu_func_000371A8, 0x371E0u);
    fir3_forward(ctx);
    return 0;
}

/* 0x377D0: an eight-tap filter over a ring of past input, a quadword a pass (the count in r30 +1 a pass up to r43).
 * Each pass stores the input quadword at r19 into the ring (base r18, slot r28), then reads eight earlier slots: the
 * lanes of r33 and of r32, each +1 a pass and back to 0 past its lane of r64. A tap is that slot's quadword spliced
 * with the one the same tap read last pass (shufb with the mask at r61, r49, r47, r51 for r33's lanes; r56, r46, r45,
 * r50 for r32's -- read from local store every pass, as the plugin does), and
 *     v = (((((((T0*k60 + T1*k59) + T2*k58) + T3*k57) + T4*k55) + T5*k54) + T6*k53) + T7*k52) * k44
 *     at r20:  v*k62 + [r20]*k63          at r19:  v*k65
 * r19 and r20 then move on 16. The ring slot r28 and a second index r42 step by one and wrap modulo r21 (3000)
 * through the compiler's shift-and-subtract signed remainder, which works on the whole quadword (its bit and its
 * divisor shift right across lanes) and loops as long as lane 0 needs; ring_mod is that routine on the same
 * vectors, so every lane comes out as the lifted loop's. The arithmetic is the SPU helpers'. Every pass but the
 * last, its reads and writes in the lifted order; the lifted body runs the last one and sets the temporaries. */
static inline u128 ring_mod(u128 v, u128 d)   /* v mod d, the sign of v, as the plugin's loop computes it */
{
    const u128 v_pos = spu_cgti(v, -1), d_pos = spu_cgti(d, -1);
    const u128 av = spu_selb(spu_sfi(v, 0), v, v_pos), ad = spu_selb(spu_sfi(d, 0), d, d_pos);
    const u128 sh = spu_sf(spu_clz(av), spu_clz(ad));   /* clz(|d|) - clz(|v|) */
    u128 bit = spu_shl(lanes4(1, 1, 1, 1), sh), dd = spu_shl(ad, sh), rem = av;
    do {
        bit = spu_rotqmbii(bit, -1);
        const u128 over = spu_clgt(dd, rem);
        rem = spu_selb(spu_sf(dd, rem), rem, over);
        dd = spu_rotqmbii(dd, -1);
    } while (bit._u32[0]);
    return spu_selb(spu_sfi(rem, 0), rem, v_pos);
}
/* One pass's arithmetic from its eight taps and the quadword at r20: the value for r20 and the one for r19. */
#if MSD_RZ
/* In the host's arithmetic, the range checked once over the pass: the chain's intermediate zeros can only be -0 where
 * the SPU's are +0, which changes no result but a zero, and the two results stored are made +0 there. 0 when any value
 * is at FLT_MAX or beyond: the pass is then done again with the exact helpers. */
static inline int ring8_math_rz(const u128 tap[8], const u128 k[8], u128 k44, u128 k62, u128 k63, u128 k65, u128 y,
                                u128* o20, u128* o19)
{
#define V(x) _mm_castsi128_ps(v_in(x))
#define I(x) rz_k(_mm_castps_si128(x))
    v4 acc = I(_mm_mul_ps(V(tap[0]), V(k[0])));
    v4 hi = _mm_add_epi32(acc, acc);   /* the largest magnitude, doubled: the sign shifted out */
    for (int t = 1; t < 8; t++) {
        acc = I(_mm_fmadd_ps(V(tap[t]), V(k[t]), _mm_castsi128_ps(acc)));
        hi = _mm_max_epu32(hi, _mm_add_epi32(acc, acc));
    }
    const v4 v = I(_mm_mul_ps(_mm_castsi128_ps(acc), V(k44)));
    const v4 yk = I(_mm_mul_ps(V(y), V(k63)));
    const v4 a = I(_mm_fmadd_ps(_mm_castsi128_ps(v), V(k62), _mm_castsi128_ps(yk)));
    const v4 b = I(_mm_mul_ps(_mm_castsi128_ps(v), V(k65)));
#undef V
#undef I
    hi = _mm_max_epu32(hi, _mm_max_epu32(_mm_add_epi32(v, v), _mm_add_epi32(yk, yk)));
    hi = _mm_max_epu32(hi, _mm_max_epu32(_mm_add_epi32(a, a), _mm_add_epi32(b, b)));
    const v4 two = _mm_set1_epi32((int)0xFEFFFFFEu);
    if (_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(_mm_max_epu32(hi, two), hi)))) return 0;
    *o20 = v_out(rz_canon(a));
    *o19 = v_out(rz_canon(b));
    return 1;
}
#endif
/* One pass's arithmetic from its eight taps and the quadword at r20: the value for r20 and the one for r19. */
static inline void ring8_math(const u128 tap[8], const u128 k[8], u128 k44, u128 k62, u128 k63, u128 k65, u128 y,
                              u128* o20, u128* o19, uint32_t csr)
{
#if MSD_RZ
    if (__builtin_expect(ring8_math_rz(tap, k, k44, k62, k63, k65, y, o20, o19), 1)) return;
#endif
    u128 x = hfm(tap[0], k[0], csr);
    for (int t = 1; t < 8; t++) x = hfma(tap[t], k[t], x, csr);
    const u128 v = hfm(x, k44, csr);
    *o20 = hfma(v, k62, hfm(y, k63, csr), csr);
    *o19 = hfm(v, k65, csr);
}
static void ring8_forward(spu_context* ctx)
{
    u128* const g = ctx->gpr;
    const uint32_t passes = g[43]._u32[0] - g[30]._u32[0];   /* this one included */
    if (passes < 2 || passes > 0x10000u || !g[21]._u32[0]) return;
    const uint32_t ring = g[18]._u32[0];
    const uint32_t mask_at[8] = { g[61]._u32[0], g[49]._u32[0], g[47]._u32[0], g[51]._u32[0],
                                  g[56]._u32[0], g[46]._u32[0], g[45]._u32[0], g[50]._u32[0] };
    const u128 k[8] = { g[60], g[59], g[58], g[57], g[55], g[54], g[53], g[52] };
    const u128 k44 = g[44], k62 = g[62], k63 = g[63], k65 = g[65], lim = g[64], div = g[21];
    /* the previous pass's taps, in tap order */
    u128 prev[8] = { g[40], g[37], g[38], g[41], g[39], g[36], g[35], g[34] };
    u128 ia = g[33], ib = g[32], slot = g[28], idx2 = g[42], cnt = g[30], in = g[19], out = g[20];
    const u128 one = lanes4(1, 1, 1, 1);
    const uint32_t csr = rz_begin();
    for (uint32_t n = passes - 1; n > 0; n--) {
        ia = step_wrap(ia, lim);
        ib = step_wrap(ib, lim);
        spu_ls_write128(ctx, (slot._u32[0] << 4) + ring, spu_ls_read128(ctx, in._u32[0]));
        const uint32_t at[8] = { ia._u32[0], ia._u32[1], ia._u32[2], ia._u32[3],
                                 ib._u32[0], ib._u32[1], ib._u32[2], ib._u32[3] };
        u128 tap[8];
        for (int t = 0; t < 8; t++) {
            const u128 cur = spu_ls_read128(ctx, (at[t] << 4) + ring);
            tap[t] = spu_shufb(prev[t], cur, spu_ls_read128(ctx, mask_at[t]));
            prev[t] = cur;
        }
        u128 o20, o19;
        ring8_math(tap, k, k44, k62, k63, k65, spu_ls_read128(ctx, out._u32[0]), &o20, &o19, csr);
        spu_ls_write128(ctx, out._u32[0], o20);
        spu_ls_write128(ctx, in._u32[0], o19);
        slot = ring_mod(spu_a(slot, one), div);
        idx2 = ring_mod(spu_a(idx2, one), div);
        for (int l = 0; l < 4; l++) { cnt._u32[l] += 1; in._u32[l] += 16; out._u32[l] += 16; }
    }
    rz_end(csr);
    g[40] = prev[0]; g[37] = prev[1]; g[38] = prev[2]; g[41] = prev[3];
    g[39] = prev[4]; g[36] = prev[5]; g[35] = prev[6]; g[34] = prev[7];
    g[33] = ia; g[32] = ib; g[28] = slot; g[42] = idx2; g[30] = cnt; g[19] = in; g[20] = out;
}

static int ring8_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("DOD3_MSDSP_RING8"); on = !(e && e[0] == '0'); }
    return on;
}
void spu_ovl_msdsp_37000_spu_func_000377D0(spu_context* ctx);
int dod3_msdsp_ring8_hook(spu_context* ctx)
{
    if (t_mode == 2 || !msdsp_on() || !ring8_on()) return 0;
    if (t_mode == 0 && msdsp_checking()) return check(ctx, spu_ovl_msdsp_37000_spu_func_000377D0, 0x37A10u);
    ring8_forward(ctx);
    return 0;   /* the lifted body runs the last pass */
}
