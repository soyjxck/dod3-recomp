/*
 * The check's overlay (src/cpu/decomp.h): what a body over MemOverlay writes
 * is kept in a block map and what it reads comes from there or from the
 * backing -- guest memory in the game (decomp.cpp), a recorded call's memory
 * in the replay program, which is built outside this repository. Included by
 * one file of each program; D3_OVL_BACKING(block, out16) must be defined
 * there and say false for memory it does not have.
 */
#pragma once
#include "cpu/decomp.h"
#include <algorithm>
#include <mutex>
#include <stdlib.h>
#include <vector>

struct OvlBlocks {
    struct Block {
        uint32_t ea, gen;
        uint16_t mask;
        uint8_t b[16];
    };
    int bits = 0, n = 0;
    uint32_t gen = 0;
    Block* t = nullptr;
    uint32_t* order = nullptr;
    void reset(int want_bits)
    {
        if (!t) {
            bits = want_bits;
            t = (Block*)calloc((size_t)1 << bits, sizeof(Block));
            order = (uint32_t*)calloc((size_t)1 << bits, sizeof(uint32_t));
        }
        gen++;
        n = 0;
    }
    Block* find(uint32_t ea, bool make)
    {
        const uint32_t size = 1u << bits;
        uint32_t h = (ea >> 4) * 2654435761u >> (32 - bits);
        for (uint32_t i = 0; i < size; i++, h = (h + 1) & (size - 1)) {
            Block& k = t[h];
            if (k.gen != gen) {
                if (!make || (uint32_t)n >= size / 4 * 3) return nullptr;
                k.gen = gen;
                k.ea = ea;
                k.mask = 0;
                order[n++] = h;
                return &k;
            }
            if (k.ea == ea) return &k;
        }
        return nullptr;
    }
    const Block& at(int i) const { return t[order[i]]; }
};

struct OvlGaveUp {};
struct OvlState {
    OvlBlocks* w = nullptr;      /* the running body's writes */
    OvlBlocks* r = nullptr;      /* what it read of the backing, kept when not null */
    uint64_t path[4] = {};       /* a filter of the labels passed, in the lifted copies */
    uint32_t gave_up_at = 0;
    const char* why = nullptr;
    uint32_t steps = 0;          /* reads and labels: a body that waits for another thread never sees it here */
    uint64_t ev = 0;             /* the imports and system calls stubbed in this run, hashed (DOD3_DECOMP_STUBS) */
    uint32_t nev = 0;
    uint32_t sp0 = 0;            /* the stack pointer the run began with: stack addresses differ between the bodies */
    uint32_t evl[6][3] = {};     /* the first stubbed calls: kind (1 import, 2 system call), id, r3 -- for the report */
};
enum : uint32_t { kOvlMaxSteps = 300000 };
thread_local OvlState* t_ovl;

static void ovl_backing(uint32_t block, uint8_t* out)
{
    OvlState& s = *t_ovl;
    if (s.r) {
        if (const OvlBlocks::Block* k = s.r->find(block, false)) {
            memcpy(out, k->b, 16);
            return;
        }
    }
    if (!D3_OVL_BACKING(block, out)) dod3_ovl_give_up(block, "a read of memory that is not recorded, at");
    if (s.r) {
        OvlBlocks::Block* k = s.r->find(block, true);
        if (!k) dod3_ovl_give_up(block, "too many reads, at");
        memcpy(k->b, out, 16);
        k->mask = 0xFFFF;
    }
}

void dod3_ovl_read(uint32_t ea, void* p, uint32_t n)
{
    OvlState& s = *t_ovl;
    if (++s.steps > kOvlMaxSteps) dod3_ovl_give_up(ea, "too long, reading");
    uint8_t* d = (uint8_t*)p;
    while (n) {
        const uint32_t b = ea & ~15u, i = ea & 15u, m = n < 16 - i ? n : 16 - i;
        const uint16_t need = (uint16_t)(((1u << m) - 1u) << i);
        const OvlBlocks::Block* k = s.w->find(b, false);
        const uint16_t have = k ? (uint16_t)(k->mask & need) : 0;
        if (have != need) {
            uint8_t q[16];
            ovl_backing(b, q);
            memcpy(d, q + i, m);
        }
        for (uint32_t j = 0; have && j < m; j++)
            if (have >> (i + j) & 1) d[j] = k->b[i + j];
        d += m;
        ea += m;
        n -= m;
    }
}

void dod3_ovl_write(uint32_t ea, const void* p, uint32_t n)
{
    OvlState& s = *t_ovl;
    const uint8_t* q = (const uint8_t*)p;
    while (n) {
        const uint32_t b = ea & ~15u, i = ea & 15u, m = n < 16 - i ? n : 16 - i;
        OvlBlocks::Block* k = s.w->find(b, true);
        if (!k) dod3_ovl_give_up(ea, "too many writes, at");
        memcpy(k->b + i, q, m);
        k->mask |= (uint16_t)(((1u << m) - 1u) << i);
        q += m;
        ea += m;
        n -= m;
    }
}

void dod3_ovl_path(uint32_t id)
{
    if (++t_ovl->steps > kOvlMaxSteps) dod3_ovl_give_up(id, "too long, at");
#ifdef D3_OVL_PATH_HOOK
    D3_OVL_PATH_HOOK(id);
#endif
    const uint32_t h = id * 2654435761u >> 24;
    t_ovl->path[h >> 6] |= 1ull << (h & 63);
}

void dod3_ovl_give_up(uint32_t target, const char* what)
{
    t_ovl->gave_up_at = target;
    t_ovl->why = what;
    throw OvlGaveUp();
}

/* DOD3_DECOMP_STUBS=1: a body whose call tree reaches an import or a system call can still be checked. In the
 * check's runs (and only there: the game then runs the lifted body for real) the call is not made: it returns 0
 * (CELL_OK) and its id and argument registers (r3 to r10) go into the run's event hash. Both runs see the same
 * stubs, so what is compared is the body's own work -- and the two runs must make the same calls with the same
 * arguments, in the same order. */
bool g_ovl_stubs = false;
static void ovl_event(uint32_t kind, uint32_t id, const ppu_context* ctx, int nargs = 1)
{
    uint64_t h = (t_ovl->ev ^ ((uint64_t)kind << 32 | id)) * 0x100000001B3ull;
    for (int r = 3; r < 3 + nargs; r++) {
        uint32_t v = (uint32_t)ctx->gpr[r];
        /* an address in the stack (a local's): the two bodies' frames need not match */
        if (v - (t_ovl->sp0 - 0x100000u) < 0x200000u) v = 0x5747AC00u;
        h = (h ^ v) * 0x100000001B3ull;
    }
    if (t_ovl->nev < 6) {
        t_ovl->evl[t_ovl->nev][0] = kind;
        t_ovl->evl[t_ovl->nev][1] = id;
        t_ovl->evl[t_ovl->nev][2] = (uint32_t)ctx->gpr[3];
    }
    t_ovl->ev = h;
    t_ovl->nev++;
}
void dod3_ovl_import(uint32_t nid, ppu_context* ctx)
{
    if (!g_ovl_stubs) dod3_ovl_give_up(nid, "the import");
    switch (nid) {
    case 0x21AC3697u: {          /* cellGcmAddressToOffset(address, &offset): an answer both runs share */
        ovl_event(1, nid, ctx, 1);
        uint32_t v = __builtin_bswap32((uint32_t)ctx->gpr[3] ^ 0x0F000000u);
        dod3_ovl_write((uint32_t)ctx->gpr[4], &v, 4);
        break;
    }
    case 0x350D454Eu: {          /* sys_ppu_thread_get_id(&id) */
        ovl_event(1, nid, ctx, 0);
        uint64_t v = __builtin_bswap64(0x0100000000000101ull);
        dod3_ovl_write((uint32_t)ctx->gpr[3], &v, 8);
        break;
    }
    default:
        /* Only r3 is hashed: how many arguments an import takes is not known here, and a register it does not take
         * holds whatever each body left in it (sys_memory_allocate's r6-r10 differed in every allocator). */
        ovl_event(1, nid, ctx);
    }
    ctx->gpr[3] = 0;
}
void dod3_ovl_syscall(ppu_context* ctx)
{
    const uint32_t n = (uint32_t)ctx->gpr[11];
    /* Memory given out by the system (sys_mmapper_* 324-337, sys_memory_* 348-352) has no answer both runs could
     * share -- the address would be one nothing backs -- so the check is given up there, as without the stubs. */
    if (!g_ovl_stubs || (n >= 324 && n <= 337) || (n >= 348 && n <= 352)) dod3_ovl_give_up(n, "the system call");
    ovl_event(2, n, ctx);
    ctx->gpr[3] = 0;
}

struct OvlFn {
    uint32_t addr;
    void (*fn)(ppu_context*);
};
static std::vector<OvlFn>& ovl_fns()
{
    static std::vector<OvlFn> v;
    return v;
}
void dod3_ovl_register(uint32_t addr, void (*fn)(ppu_context*))
{
    ovl_fns().push_back({ addr, fn });
}
/* A tail call a copy leaves (the generated files define it). A console has no
 * copies; its compiler wants no C++ thread-local, which it could not link. */
#ifdef PS3RECOMP_HOST_CONSOLE
extern PPU_THREAD_LOCAL void (*t_chk_tramp)(void*);
#else
extern thread_local void (*t_chk_tramp)(void*);
#endif
void dod3_ovl_call(ppu_context* ctx, uint32_t code)
{
    std::vector<OvlFn>& v = ovl_fns();
    /* Sorted once: the guest's threads come here at the same time. */
    static std::once_flag sorted;
    std::call_once(sorted, [&] {
        std::sort(v.begin(), v.end(), [](const OvlFn& a, const OvlFn& b) { return a.addr < b.addr; });
    });
    const auto it = std::lower_bound(v.begin(), v.end(), code, [](const OvlFn& a, uint32_t c) { return a.addr < c; });
    if (it != v.end() && it->addr == code) {
        it->fn(ctx);
        while (t_chk_tramp) {          /* as the copies' own calls do */
            void (*f)(void*) = t_chk_tramp;
            t_chk_tramp = nullptr;
            f((void*)ctx);
        }
        return;
    }
    dod3_ovl_give_up(code, "a call to");
}

/* Run a body over a fresh overlay; false when it gave up. With reads, what
 * the body reads of the backing is kept there, a block's bytes as they were
 * at its first read; keep_reads leaves in it what an earlier run kept (the
 * caller has reset it), so this run is given the same bytes as that one. */
static __attribute__((noinline)) bool ovl_run(OvlState& s, OvlBlocks& w, OvlBlocks* reads, void (*fn)(ppu_context*), ppu_context* ctx,
                                              bool keep_reads = false)
{
    OvlState* const before = t_ovl;
    w.reset(14);
    if (reads && !keep_reads) reads->reset(14);
    s.w = &w;
    s.r = reads;
    memset(s.path, 0, sizeof s.path);
    s.steps = 0;
    s.ev = 0;
    s.nev = 0;
    s.sp0 = (uint32_t)ctx->gpr[1];
    t_ovl = &s;
    bool ok = true;
    try {
        fn(ctx);
    } catch (const OvlGaveUp&) {
        ok = false;
    }
    t_ovl = before;
    return ok;
}

/* Do two runs leave the same memory? A byte only one of them wrote counts
 * with what the backing holds: what the runs were given of it where the last
 * of them kept its reads (s.r), the backing as it is now elsewhere. Frames
 * below sp, and the linkage area and the arguments' homes above it, are
 * scratch. */
static bool ovl_same_memory(OvlState& s, OvlBlocks& x, OvlBlocks& y, uint32_t sp, uint32_t* at)
{
    for (int pass = 0; pass < 2; pass++) {
        OvlBlocks& p = pass ? y : x;
        OvlBlocks& q = pass ? x : y;
        for (int i = 0; i < p.n; i++) {
            const OvlBlocks::Block& a = p.at(i);
            const OvlBlocks::Block* b = q.find(a.ea, false);
            uint8_t back[16];
            bool have = false, known = true;
            for (int j = 0; j < 16; j++) {
                if (!(a.mask >> j & 1)) continue;
                const uint32_t ea = a.ea + (uint32_t)j;
                if (ea < sp + 0x70 && ea >= sp - 0x10000) continue;
                uint8_t vb;
                if (b && (b->mask >> j & 1)) vb = b->b[j];
                else {
                    if (!have) {
                        const OvlBlocks::Block* r = s.r ? s.r->find(a.ea, false) : nullptr;
                        if (r && r->mask) memcpy(back, r->b, 16);
                        else known = D3_OVL_BACKING(a.ea, back);
                        have = true;
                    }
                    if (!known) {        /* written by one, and not recorded: they differ */
                        *at = ea;
                        return false;
                    }
                    vb = back[j];
                }
                if (vb != a.b[j]) {
                    *at = ea;
                    return false;
                }
            }
        }
    }
    return true;
}

static bool ovl_same_regs(unsigned ret, const ppu_context& a, const ppu_context& b, const char** what)
{
    if ((ret & DECOMP_RET_R3) && (uint32_t)a.gpr[3] != (uint32_t)b.gpr[3]) return *what = "r3", false;
    if ((ret & DECOMP_RET_R3_64) && a.gpr[3] != b.gpr[3]) return *what = "r3 (64 bits)", false;
    if ((ret & DECOMP_RET_R4) && (uint32_t)a.gpr[4] != (uint32_t)b.gpr[4]) return *what = "r4", false;
    if ((ret & DECOMP_RET_F1) && memcmp(&a.fpr[1], &b.fpr[1], 8)) return *what = "f1", false;
    if ((ret & DECOMP_RET_V2) && memcmp(&a.vr[2], &b.vr[2], 16)) return *what = "v2", false;
    if ((uint32_t)a.gpr[1] != (uint32_t)b.gpr[1]) return *what = "r1", false;
    for (int r = 14; r < 32; r++)
        if (a.gpr[r] != b.gpr[r]) return *what = "a saved gpr", false;
    for (int r = 14; r < 32; r++)
        if (memcmp(&a.fpr[r], &b.fpr[r], 8)) return *what = "a saved fpr", false;
    for (int r = 20; r < 32; r++)
        if (memcmp(&a.vr[r], &b.vr[r], 16)) return *what = "a saved vr", false;
    if ((a.cr ^ b.cr) & 0x00FFF000u) return *what = "cr2-cr4", false;
    return true;
}

/* A recorded call, as it lies in a file: this, the registers at entry, the
 * results, then nread and nwrite blocks. */
struct OvlRecord {
    uint32_t magic;          /* 'D3R2' */
    uint32_t size;           /* of the whole record, bytes */
    uint32_t addr;
    uint32_t ret;
    uint32_t mxcsr;
    uint32_t nread, nwrite;
    uint32_t ctx_size;
    uint64_t sig;            /* the path's */
};
struct OvlRecRead { uint32_t ea; uint8_t b[16]; };
struct OvlRecWrite { uint32_t ea; uint32_t mask; uint8_t b[16]; };
enum : uint32_t { kOvlMagic = 0x32523344u };
