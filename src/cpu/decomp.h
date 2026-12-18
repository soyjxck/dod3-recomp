/*
 * Native bodies for lifted functions: the hook, the memory they work on, and
 * what checks and times them.
 *
 * A hooked function's lifted body is func_<addr>_lifted; func_<addr> is a
 * hook that runs the native body, the lifted one, both compared, or either
 * by turns with the clock on them, as DOD3_DECOMP says (src/cpu/decomp.cpp).
 * The bodies, and the tool that makes the hooks, are the dod3-decomp
 * repository, the decomp/ submodule (docs/BUILDING.md, "Native bodies").
 *
 * A native body is a template over the memory it uses, so one text gives two
 * functions:
 *
 *   MemDirect    guest memory itself, with no page test. What runs.
 *   MemOverlay   reads guest memory through, and keeps its writes in, a
 *                buffer of its own. What the check runs: guest memory does
 *                not change, so a wrong body shows and does no harm.
 *
 * The check runs the native body and a copy of the lifted one (generated,
 * with the functions it calls, on the same MemOverlay), each on an overlay of
 * its own, from the same registers and over one picture of guest memory (a
 * block's bytes as they were when either first read it), and compares what
 * they would have left: every byte either wrote outside the dead stack, and
 * the results' registers. Then the lifted function runs for real.
 */
#pragma once
#include "cpu/ppu.h"
#include <stdint.h>
#include <string.h>

/* ---- the memory ---------------------------------------------------------- */
struct MemDirect {
    static constexpr bool overlay = false;
    static inline uint8_t* at(uint32_t ea) { return vm_base + ea; }
    static inline uint8_t r8(uint32_t ea) { return *(const volatile uint8_t*)at(ea); }
    static inline uint16_t r16(uint32_t ea) { return __builtin_bswap16(*(const volatile uint16_t*)at(ea)); }
    static inline uint32_t r32(uint32_t ea) { return __builtin_bswap32(*(const volatile uint32_t*)at(ea)); }
    static inline uint64_t r64(uint32_t ea) { return __builtin_bswap64(*(const volatile uint64_t*)at(ea)); }
    static inline void w8(uint32_t ea, uint8_t v) { *(volatile uint8_t*)at(ea) = v; }
    static inline void w16(uint32_t ea, uint16_t v) { *(volatile uint16_t*)at(ea) = __builtin_bswap16(v); }
    static inline void w32(uint32_t ea, uint32_t v) { *(volatile uint32_t*)at(ea) = __builtin_bswap32(v); }
    static inline void w64(uint32_t ea, uint64_t v) { *(volatile uint64_t*)at(ea) = __builtin_bswap64(v); }
    static inline void rd(uint32_t ea, void* p, uint32_t n) { memcpy(p, at(ea), n); }
    static inline void wr(uint32_t ea, const void* p, uint32_t n) { memcpy(at(ea), p, n); }
    /* a block moved or set within guest memory */
    static inline void move(uint32_t d, uint32_t s, uint32_t n) { memmove(at(d), at(s), n); }
    static inline void fill(uint32_t d, uint8_t v, uint32_t n) { memset(at(d), v, n); }
};

/* The overlay of the check running on this thread (decomp_overlay.h). */
void dod3_ovl_read(uint32_t ea, void* p, uint32_t n);
void dod3_ovl_write(uint32_t ea, const void* p, uint32_t n);
void dod3_ovl_path(uint32_t id);
/* A call the check cannot make twice (an import, a system call, code outside
 * the copied functions): the check of this call is given up, and control
 * does not come back. */
[[noreturn]] void dod3_ovl_give_up(uint32_t target, const char* what);
/* An import or a system call in a check's run (the copies, tools/lift.py): gives the check up, or with
 * DOD3_DECOMP_STUBS=1 returns 0 without running it and adds it to the run's events, which both runs must share. */
void dod3_ovl_import(uint32_t nid, ppu_context* ctx);
void dod3_ovl_syscall(ppu_context* ctx);
/* A guest function by its code address, over the overlay. */
void dod3_ovl_call(ppu_context* ctx, uint32_t code);

struct MemOverlay {
    static constexpr bool overlay = true;
    static inline uint8_t r8(uint32_t ea) { uint8_t v; dod3_ovl_read(ea, &v, 1); return v; }
    static inline uint16_t r16(uint32_t ea) { uint16_t v; dod3_ovl_read(ea, &v, 2); return __builtin_bswap16(v); }
    static inline uint32_t r32(uint32_t ea) { uint32_t v; dod3_ovl_read(ea, &v, 4); return __builtin_bswap32(v); }
    static inline uint64_t r64(uint32_t ea) { uint64_t v; dod3_ovl_read(ea, &v, 8); return __builtin_bswap64(v); }
    static inline void w8(uint32_t ea, uint8_t v) { dod3_ovl_write(ea, &v, 1); }
    static inline void w16(uint32_t ea, uint16_t v) { v = __builtin_bswap16(v); dod3_ovl_write(ea, &v, 2); }
    static inline void w32(uint32_t ea, uint32_t v) { v = __builtin_bswap32(v); dod3_ovl_write(ea, &v, 4); }
    static inline void w64(uint32_t ea, uint64_t v) { v = __builtin_bswap64(v); dod3_ovl_write(ea, &v, 8); }
    static inline void rd(uint32_t ea, void* p, uint32_t n) { dod3_ovl_read(ea, p, n); }
    static inline void wr(uint32_t ea, const void* p, uint32_t n) { dod3_ovl_write(ea, p, n); }
    static inline void move(uint32_t d, uint32_t s, uint32_t n)
    {
        uint8_t b[256];
        if (d <= s || d - s >= n) for (uint32_t i = 0; i < n; i += 256) {
            const uint32_t m = n - i < 256 ? n - i : 256;
            rd(s + i, b, m);
            wr(d + i, b, m);
        } else for (uint32_t i = n; i;) {
            const uint32_t m = i < 256 ? i : 256;
            i -= m;
            rd(s + i, b, m);
            wr(d + i, b, m);
        }
    }
    static inline void fill(uint32_t d, uint8_t v, uint32_t n)
    {
        uint8_t b[256];
        memset(b, v, sizeof b);
        for (uint32_t i = 0; i < n; i += 256) wr(d + i, b, n - i < 256 ? n - i : 256);
    }
};

/* Floats and calls, over either memory. */
template <class M> static inline float d3_rf(uint32_t ea) { const uint32_t v = M::r32(ea); float f; memcpy(&f, &v, 4); return f; }
template <class M> static inline void d3_wf(uint32_t ea, float f) { uint32_t v; memcpy(&v, &f, 4); M::w32(ea, v); }

/* A guest function called from a native body: D3_CALL(M, ctx, 000D3370). The
 * arguments go into ctx's registers as the guest's calling convention has
 * them, and ctx->gpr[1] must leave the callee a caller's frame: take at least
 * 0x70 bytes below the r1 at entry, and put r1 back.
 * USkeletalMeshComponent::Tick is a virtual call in the actor and deferred
 * component loops. Preserve its dispatch through the function table so the
 * free camera can freeze the mesh, apply a pose and restore it on exit. */
#define D3_CALL(M, ctx, ADDR)                                       \
    do {                                                            \
        if constexpr (M::overlay) dod3_ovl_call((ctx), 0x##ADDR##u); \
        else if constexpr (0x##ADDR##u == 0x0054A090u)              \
            d3_icall<M>((ctx), 0x##ADDR##u);                        \
        else {                                                      \
            func_##ADDR(ctx);                                       \
            dod3_drain(ctx);                                        \
        }                                                           \
    } while (0)
/* Through a code address (the first word of a descriptor, or a vtable slot's
 * descriptor's). */
extern "C" void ps3_indirect_call(ppu_context* ctx);
template <class M> static inline void d3_icall(ppu_context* ctx, uint32_t code)
{
    if constexpr (M::overlay) dod3_ovl_call(ctx, code & ~3u);
    else {
        ctx->ctr = code;
        ps3_indirect_call(ctx);
    }
}

/* ---- the hook ------------------------------------------------------------ */
enum : unsigned char { DECOMP_LIFTED = 0, DECOMP_NATIVE = 1, DECOMP_CHECK = 2, DECOMP_TIME = 3, DECOMP_RECORD = 4 };

/* What a function leaves that its callers use, besides memory. */
enum : unsigned { DECOMP_RET_NONE = 0, DECOMP_RET_R3 = 1, DECOMP_RET_F1 = 2, DECOMP_RET_V2 = 4, DECOMP_RET_R3_64 = 8, DECOMP_RET_R4 = 16 };

struct DecompFn {
    uint32_t addr;
    const char* name;
    unsigned ret;                          /* DECOMP_RET_* */
    void (*lifted)(ppu_context*);
    void (*native)(ppu_context*);          /* the body over MemDirect; null: none yet */
    void (*native_check)(ppu_context*);    /* the body over MemOverlay */
    void (*lifted_check)(ppu_context*);    /* the lifted body's copy over MemOverlay; null: not checkable */
};
/* Generated beside the native bodies: the table and its length. */
extern const DecompFn g_decomp_fns[];
extern const int g_decomp_count;
/* The hooked functions the mode table and the statistics hold. The hooks
 * index g_decomp_mode with their generated index unchecked, so a table that
 * outgrew this read (and in check mode wrote) past the arrays: the static
 * assertions below make it a build error instead. */
enum { DECOMP_MAX_FNS = 2048 };
extern "C" unsigned char g_decomp_mode[];   /* DECOMP_*, by index */

void dod3_decomp_slow(int index, ppu_context* ctx);
void dod3_decomp_init();
void dod3_decomp_ab(int on);                /* DOD3_AB=decomp: the chosen bodies native, or lifted */

#define DECOMP_HOOK(index, hook, native)                                         \
    void hook(ppu_context* ctx)                                                  \
    {                                                                            \
        static_assert((index) < DECOMP_MAX_FNS, "raise DECOMP_MAX_FNS");         \
        if (__builtin_expect(g_decomp_mode[index] == DECOMP_NATIVE, 1)) {        \
            native(ctx);                                                         \
            return;                                                              \
        }                                                                        \
        dod3_decomp_slow(index, ctx);                                            \
    }
/* One with no native body yet: for the recorder. */
#define DECOMP_HOOK_LIFTED(index, hook, lifted)                                  \
    void hook(ppu_context* ctx)                                                  \
    {                                                                            \
        static_assert((index) < DECOMP_MAX_FNS, "raise DECOMP_MAX_FNS");         \
        if (__builtin_expect(g_decomp_mode[index] == DECOMP_LIFTED, 1)) {        \
            lifted(ctx);                                                         \
            return;                                                              \
        }                                                                        \
        dod3_decomp_slow(index, ctx);                                            \
    }
