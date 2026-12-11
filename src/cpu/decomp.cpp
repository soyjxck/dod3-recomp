/*
 * The harness of the native bodies in the game (src/cpu/decomp.h): which
 * body runs, the check, the clock, the recorder.
 *
 *   DOD3_DECOMP=<what>       native (default), lifted, check, time or record:
 *                            for every hooked function
 *   DOD3_DECOMP=<name>=<what>[,...]   for some (a name or an address, as in
 *                            the table); the rest stay native
 *   DOD3_DECOMP_EVERY=<n>    check: one call in n (1)
 *   DOD3_DECOMP_SHOW=<n>     check: the differing calls printed per function (12)
 *   DOD3_DECOMP_FROM=<s>     check, time, record: nothing before that many
 *                            seconds
 *   DOD3_DECOMP_TABLE=<file> check: the run's table, a line per function with
 *                            a native body (decomp_table.tsv in the working
 *                            folder; 0: none)
 *   DOD3_DECOMP_REC=<file>   record: the file the calls go into
 *   DOD3_DECOMP_REC_MAX=<n>  record: calls kept a function (1500)
 *   DOD3_AB=decomp           (main.cpp) the functions chosen by
 *                            DOD3_DECOMP_AB=<name>[,...], or all, switched
 *                            between native and lifted in one run
 *
 * check compares each call (see decomp.h), both bodies over one picture of
 * guest memory (check() below). time runs the two bodies by turns, 64 calls
 * each, and reports the cycles a call of either takes, with what they call.
 * record runs the lifted copy over an overlay that notes what it reads, and
 * keeps the call -- registers, memory read, memory written -- for the replay
 * program: of each path through the function a few, so the file holds the
 * rare ones too. A `[decomp]` line per function every 10 s.
 *
 * A run that checks says every 60 s, and when the process ends by itself,
 * how many functions have a native body, were called, were compared, are
 * clean, differ or are unsettled only, and the calls of each kind (`[decomp]
 * check:`).
 *
 * Its table has a line per function with a native body: address, name,
 * calls, calls compared, calls that differed, calls left unsettled, calls
 * given up, calls with memory moved under them (check() below has the
 * three), the first difference and the first unsettled call (which register,
 * or which address with what either body left there, and the call's first
 * arguments), the first reason for giving up, the first address that moved.
 * Its first line has the counts above; its last lines name the 16-byte
 * blocks that moved most often. It is written again every 5 s, so a run that
 * is stopped from outside has it too.
 */
#include "util.h"
extern "C" uint8_t* vm_base;
#define D3_OVL_BACKING(block, out) (memcpy((out), vm_base + (block), 16), true)
#include "cpu/decomp_overlay.h"
#include "cpu/cycles.h"
#include "cpu/decomp_since_080.h"   /* the bodies kept to their lifted code by default */
#include <stdio.h>
#include <math.h>
#include <algorithm>
#include <atomic>
#include <iterator>
#include <mutex>
#include <string>
#include <unordered_map>
#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

enum { kMaxFns = DECOMP_MAX_FNS };   /* decomp.h: the hooks assert their index is below it */
extern "C" unsigned char g_decomp_mode[kMaxFns];
unsigned char g_decomp_mode[kMaxFns];

namespace {

struct Check {
    OvlState s;
    OvlBlocks o[2], reads;
    OvlBlocks seen;          /* check: what the pair was given of guest memory */
    ppu_context saved, a, b;
    bool busy = false;
};
thread_local Check* t_check;
Check& check_state()
{
    if (!t_check) t_check = new Check;
    return *t_check;
}

struct Stat {
    std::atomic<uint64_t> calls{0}, checked{0}, differ{0}, unsettled{0}, moved{0}, given_up{0}, shown{0};
    std::atomic<uint32_t> moved_at{0};
    std::atomic<uint32_t> ret_regs{0};   /* the return registers that differed (kRegR3...), whatever ret= says */
    std::atomic<uint64_t> ret_only{0};   /* calls the same in memory and ret= but not in those registers (counted, not shown) */
    /* the first differing call, the first unsettled one, the first given up (s_first_lock) */
    char first[200] = "", first_unsettled[200] = "", first_up[80] = "";
    std::atomic<uint64_t> cyc[2]{}, n[2]{};
    uint64_t last_calls = 0, last_us = 0;
    uint32_t last_give_up = 0;
    const char* last_why = nullptr;
    std::atomic<uint64_t> rec_next_us{0}, rec_runs{0}, rec_kept{0}, rec_bytes{0};
    std::unordered_map<uint64_t, int> sigs;
};
Stat s_stat[kMaxFns];
unsigned char s_chosen[kMaxFns];
int s_every = 1, s_rec_max = 1500, s_show = 12;
/* The check compares every register a caller may take a result from -- r3, r4, f1 to f4 and v2 -- after every body,
 * whatever its ret= says: a body that leaves out a register its original hands back differs there (00532328,
 * GetGravityZ, ret=none: its f1 was the world's gravity, issue #60). DOD3_DECOMP_RETALL=0: only ret='s. */
bool s_ret_all = true;
/* DOD3_DECOMP_RETALL_LIVE=<file>: lines "<address> <reg>[+<reg>...]" (r3 r4 f1-f4 v2), the registers a caller is known
 * to read after the body (local-tools ret_live.py's READ). A difference there is a difference like any other: shown,
 * retried, counted in differing. Elsewhere a register-only difference is counted in ret_only and the table's
 * ret_regs_differ, and nothing more: most are scratch left in volatile registers, and treating them as differences
 * retried every call whose memory moved, which slowed a run until it never reached play. */
std::unordered_map<uint32_t, uint32_t> s_ret_live;
enum : uint32_t { kRegR3 = 1, kRegR4 = 2, kRegF1 = 4, kRegF2 = 8, kRegF3 = 16, kRegF4 = 32, kRegV2 = 64 };
uint32_t ret_regs_differ(const ppu_context& a, const ppu_context& b)
{
    uint32_t m = 0;
    if ((uint32_t)a.gpr[3] != (uint32_t)b.gpr[3]) m |= kRegR3;
    if ((uint32_t)a.gpr[4] != (uint32_t)b.gpr[4]) m |= kRegR4;
    for (int r = 1; r <= 4; r++)
        if (memcmp(&a.fpr[r], &b.fpr[r], 8)) m |= kRegF1 << (r - 1);
    if (memcmp(&a.vr[2], &b.vr[2], 16)) m |= kRegV2;
    return m;
}
const char* ret_regs_text(uint32_t m, char* out, size_t n)
{
    static const char* const names[] = { "r3", "r4", "f1", "f2", "f3", "f4", "v2" };
    size_t p = 0;
    out[0] = 0;
    for (int i = 0; i < 7; i++)
        if (m & (1u << i)) p += (size_t)snprintf(out + p, n > p ? n - p : 0, "%s%s", p ? "+" : "", names[i]);
    return out;
}
uint64_t s_from_us, s_start_us;
std::atomic<bool> s_started{false};
std::mutex s_rec_lock;
FILE* s_rec;
bool s_checking;                                            /* some function is in the check */
std::atomic<uint64_t> s_summary_next_us{0};
std::mutex s_first_lock, s_table_lock, s_moved_lock;
std::string s_table_path;
std::atomic<uint64_t> s_table_next_us{0};
std::unordered_map<uint32_t, uint64_t> s_moved_blocks;      /* 16-byte blocks that moved under a check, and how often */

bool names(const DecompFn& f, const char* p, size_t n)
{
    char hex[12];
    snprintf(hex, sizeof hex, "%08X", f.addr);
    return (strlen(f.name) == n && !strncmp(f.name, p, n)) || (n == 8 && !strncmp(hex, p, 8));
}

unsigned char mode_of(const char* p, size_t n)
{
    if (n == 6 && !strncmp(p, "lifted", 6)) return DECOMP_LIFTED;
    if (n == 5 && !strncmp(p, "check", 5)) return DECOMP_CHECK;
    if (n == 4 && !strncmp(p, "time", 4)) return DECOMP_TIME;
    if (n == 6 && !strncmp(p, "record", 6)) return DECOMP_RECORD;
    return DECOMP_NATIVE;
}

void run_lifted(const DecompFn& f, ppu_context* ctx)
{
    f.lifted(ctx);
    dod3_drain(ctx);
}

/* The word at ea as a run of the check left it, in hex: the run's own bytes
 * where it wrote, what the pair was given elsewhere. False: it wrote none. */
bool word_left(Check& k, OvlBlocks& w, uint32_t ea, char out[9])
{
    bool wrote = false;
    ea &= ~3u;
    for (uint32_t j = 0; j < 4; j++) {
        const uint32_t e = ea + j, block = e & ~15u, i = e & 15u;
        const OvlBlocks::Block* b = w.find(block, false);
        const OvlBlocks::Block* r = k.seen.find(block, false);
        uint8_t v = vm_base[e];
        if (b && (b->mask >> i & 1)) {
            v = b->b[i];
            wrote = true;
        } else if (r && r->mask) v = r->b[i];
        snprintf(out + j * 2, 3, "%02X", v);
    }
    return wrote;
}

/*
 * The lifted copy and the native body, each on an overlay of its own, from
 * the same registers and over ONE picture of guest memory: a block's bytes
 * are taken from guest memory the first time either of the two reads it, and
 * both are given those bytes from then on (k.seen). Other threads go on
 * running during a check, and the copies do not wait for the guest's locks
 * (a lock is a system call, which a copy cannot make): without one picture
 * the two bodies could read a word another thread was changing -- a heap's
 * free list under its lock, a counter -- as two different values, and the
 * pair differed although the bodies agree (the lifted copy run twice
 * differed from itself the same way).
 *
 * One picture makes the pair comparable, but it can still be of a state the
 * function never meets: taken while another thread, holding the lock this
 * call would have waited for, was half way through a change. So after the
 * pair the picture is held against guest memory: where memory has moved, a
 * difference is not counted yet and the pair runs again on a new picture, up
 * to kTries times.
 *
 *   differ      the bodies left something else on a picture during which
 *               memory stood still: the native body's fault
 *   unsettled   they differed on every try, and memory moved under each:
 *               not judged, and never dropped -- counted and printed
 *   moved       calls with memory moved under at least one try
 *
 * Nothing is left out of the comparison: every byte either body wrote and
 * every result register is compared as before, at every address. A wrong
 * native body is wrong on still pictures too -- it is a function of the
 * picture, not of what other threads do meanwhile -- so it shows under
 * differ; what the check cannot see is what it never could, a body that is
 * only right or wrong by WHEN it reads or writes.
 */
enum { kTries = 4 };
void check(int index, ppu_context* ctx)
{
    const DecompFn& f = g_decomp_fns[index];
    Stat& s = s_stat[index];
    Check& k = check_state();
    if (k.busy || !f.lifted_check || !f.native_check) return run_lifted(f, ctx);
    k.busy = true;
    memcpy(&k.saved, ctx, sizeof *ctx);
    const uint32_t sp = (uint32_t)k.saved.gpr[1];
    bool any_moved = false;
    for (int tries = 1;; tries++) {
        k.a = k.saved;
        k.b = k.saved;
        k.seen.reset(18);
        const bool ran0 = ovl_run(k.s, k.o[0], &k.seen, f.lifted_check, &k.a, true);
        const uint64_t ev0 = k.s.ev;
        const uint32_t nev0 = k.s.nev;
        uint32_t evl0[6][3];
        memcpy(evl0, k.s.evl, sizeof evl0);
        if (!ran0 || !ovl_run(k.s, k.o[1], &k.seen, f.native_check, &k.b, true)) {
            s.given_up++;
            s.last_give_up = k.s.gave_up_at;
            s.last_why = k.s.why;
            if (!s.first_up[0]) {
                std::lock_guard<std::mutex> g(s_first_lock);
                if (!s.first_up[0]) snprintf(s.first_up, sizeof s.first_up, "%s %08X", k.s.why ? k.s.why : "?", k.s.gave_up_at);
            }
            break;
        }
        uint32_t moved_at = 0, blocks[8];
        int n_blocks = 0;
        for (int i = 0; i < k.seen.n; i++) {
            const OvlBlocks::Block& b = k.seen.at(i);
            if (!b.mask || !memcmp(b.b, vm_base + b.ea, 16)) continue;
            for (uint32_t j = 0; j < 16 && !moved_at; j++)
                if (b.b[j] != vm_base[b.ea + j]) moved_at = b.ea + j;
            if (n_blocks < 8) blocks[n_blocks++] = b.ea;
        }
        if (moved_at) {
            if (!any_moved) s.moved++;
            any_moved = true;
            uint32_t none = 0;
            s.moved_at.compare_exchange_strong(none, moved_at);
            std::lock_guard<std::mutex> g(s_moved_lock);
            for (int i = 0; i < n_blocks; i++)
                if (s_moved_blocks.size() < 65536 || s_moved_blocks.count(blocks[i])) s_moved_blocks[blocks[i]]++;
        }
        uint32_t at = 0;
        const char* what = "memory";
        /* Runs that made different stubbed calls are reported as that, whatever else differs: after the first
         * difference there, each run went on with what its stub left, so nothing after it is a finding. */
        const bool ev_same = k.s.ev == ev0 && k.s.nev == nev0;
        const bool mem = !ev_same || ovl_same_memory(k.s, k.o[0], k.o[1], sp, &at);
        bool same = ev_same && mem && ovl_same_regs(f.ret, k.a, k.b, &what);
        if (!ev_same) what = "the stubbed imports and system calls";
        char regs_txt[40];
        uint32_t extra = 0;
        if (same && s_ret_all) {
            if (const uint32_t m = ret_regs_differ(k.a, k.b)) {
                const auto live = s_ret_live.find(f.addr);
                const uint32_t real = live == s_ret_live.end() ? 0 : m & live->second;
                if (real) {
                    same = false;
                    s.ret_regs |= m;
                    what = ret_regs_text(real, regs_txt, sizeof regs_txt);
                } else
                    extra = m;
            }
        }
        if (!same && moved_at && tries < kTries) continue;
        s.checked++;
        if (same) {
            if (extra) {
                s.ret_regs |= extra;
                s.ret_only++;
            }
            break;
        }
        char* const first = moved_at ? s.first_unsettled : s.first;
        (moved_at ? s.unsettled : s.differ)++;
        const bool show = s.shown++ < (uint64_t)s_show;
        if (show || !first[0]) {
            char line[400];
            int p = snprintf(line, sizeof line, "[decomp] %s: call %llu %s in %s", f.name, (unsigned long long)s.checked.load(),
                             moved_at ? "unsettled (differs, memory moving under every try)" : "differs", what);
            const int head = (int)strlen("[decomp] ") + (int)strlen(f.name) + 2;
            if (!mem) {
                char l[9], n[9];
                const bool lw = word_left(k, k.o[0], at, l), nw = word_left(k, k.o[1], at, n);
                p += snprintf(line + p, sizeof line - p, " at %08X (sp%+d): lifted %s%s, native %s%s", at, (int)(at - sp), l,
                              lw ? "" : " (no store)", n, nw ? "" : " (no store)");
            } else
                p += snprintf(line + p, sizeof line - p, ": r3 %llX/%llX r4 %llX/%llX f1 %.9g/%.9g", (unsigned long long)k.a.gpr[3],
                              (unsigned long long)k.b.gpr[3], (unsigned long long)k.a.gpr[4], (unsigned long long)k.b.gpr[4], k.a.fpr[1],
                              k.b.fpr[1]);
            if (moved_at) p += snprintf(line + p, sizeof line - p, "; moved at %08X", moved_at);
            snprintf(line + p, sizeof line - p, "; in r3 %08X r4 %08X r5 %08X r6 %08X", (uint32_t)k.saved.gpr[3], (uint32_t)k.saved.gpr[4],
                     (uint32_t)k.saved.gpr[5], (uint32_t)k.saved.gpr[6]);
            if (show) fprintf(stderr, "%s\n", line);
            if (show && what[0] == 't' && !strncmp(what, "the stubbed", 11)) {   /* the two runs' first stubbed calls */
                char t[2][6 * 28 + 1];
                for (int which = 0; which < 2; which++) {
                    const uint32_t(*l)[3] = which ? k.s.evl : evl0;
                    const uint32_t n = which ? k.s.nev : nev0;
                    int q = 0;
                    t[which][0] = 0;
                    for (uint32_t i = 0; i < n && i < 6; i++)
                        q += snprintf(t[which] + q, sizeof t[which] - q, "%s%s%X(%X)", i ? " " : "", l[i][0] == 2 ? "sc" : "i",
                                      l[i][1], l[i][2]);
                }
                fprintf(stderr, "[decomp]   stubbed calls: lifted %u: %s | native %u: %s\n", nev0, t[0], k.s.nev, t[1]);
            }
            if (show && !mem) {      /* the words around it as either body left them: what the store belongs to */
                char around[2][8 * 9 + 1];
                const uint32_t from = (at & ~3u) - 16;
                for (int which = 0; which < 2; which++)
                    for (uint32_t i = 0; i < 8; i++) {
                        char* const w = around[which] + i * 9;
                        if (((from + i * 4) ^ at) & ~0xFFFu) memcpy(w, "--------", 9);      /* another page: not read */
                        else word_left(k, k.o[which], from + i * 4, w);
                        w[8] = i == 7 ? 0 : ' ';
                    }
                fprintf(stderr, "[decomp]   from %08X: lifted %s | native %s\n", from, around[0], around[1]);
            }
            if (!first[0]) {
                std::lock_guard<std::mutex> g(s_first_lock);
                if (!first[0]) snprintf(first, 200, "%s", line + head);
            }
        }
        break;
    }
    k.busy = false;
    run_lifted(f, ctx);
}

/* Most recorder runs of a function a second, and calls kept of one path. */
enum { kRunsPerSecond = 150, kPerPath = 12 };
void record(int index, ppu_context* ctx)
{
    const DecompFn& f = g_decomp_fns[index];
    Stat& s = s_stat[index];
    const uint64_t now = dod3_now_us();
    Check& k = check_state();
    if (k.busy || !f.lifted_check || now < s.rec_next_us || (int)s.rec_kept >= s_rec_max || s.rec_bytes > (64u << 20)) return;
    s.rec_next_us = now + 1000000 / kRunsPerSecond;
    s.rec_runs++;
    k.busy = true;
    memcpy(&k.saved, ctx, sizeof *ctx);
    k.a = k.saved;
    if (!ovl_run(k.s, k.o[0], &k.reads, f.lifted_check, &k.a)) {
        s.given_up++;
        s.last_give_up = k.s.gave_up_at;
        s.last_why = k.s.why;
        std::lock_guard<std::mutex> g(s_rec_lock);
        static std::unordered_map<uint32_t, int> missed;      /* each target said once: what to copy next time */
        if (!missed[k.s.gave_up_at]++) fprintf(stderr, "[decomp-miss] %s %08X, in %08X\n", k.s.why, k.s.gave_up_at, f.addr);
    } else {
        uint64_t sig = 1469598103934665603ull;
        for (uint64_t p : k.s.path) sig = (sig ^ p) * 1099511628211ull;
        std::lock_guard<std::mutex> g(s_rec_lock);
        int& seen = s.sigs[sig];
        if (seen < kPerPath && s_rec) {
            seen++;
            OvlRecord h = {};
            h.magic = kOvlMagic;
            h.addr = f.addr;
            h.ret = f.ret;
#if defined(__x86_64__) || defined(_M_X64)
            h.mxcsr = _mm_getcsr() & ~0x3Fu;
#endif
            /* What the written blocks held before, so that a store of what is there already can be told; the
             * function's own frame is nobody's. */
            const uint32_t sp = (uint32_t)k.saved.gpr[1];
            std::vector<const OvlBlocks::Block*> writes;
            for (int i = 0; i < k.o[0].n; i++) {
                const OvlBlocks::Block& b = k.o[0].at(i);
                if (b.ea < sp && b.ea >= sp - 0x10000) continue;
                writes.push_back(&b);
                if (OvlBlocks::Block* r = k.reads.find(b.ea, true))
                    if (!r->mask) {
                        memcpy(r->b, vm_base + b.ea, 16);
                        r->mask = 0xFFFF;
                    }
            }
            h.nread = (uint32_t)k.reads.n;
            h.nwrite = (uint32_t)writes.size();
            h.ctx_size = sizeof(ppu_context);
            h.sig = sig;
            h.size = (uint32_t)(sizeof h + 2 * sizeof(ppu_context) + h.nread * sizeof(OvlRecRead) + h.nwrite * sizeof(OvlRecWrite));
            fwrite(&h, sizeof h, 1, s_rec);
            fwrite(&k.saved, sizeof(ppu_context), 1, s_rec);
            fwrite(&k.a, sizeof(ppu_context), 1, s_rec);
            for (int i = 0; i < k.reads.n; i++) {
                OvlRecRead r;
                r.ea = k.reads.at(i).ea;
                memcpy(r.b, k.reads.at(i).b, 16);
                fwrite(&r, sizeof r, 1, s_rec);
            }
            for (const OvlBlocks::Block* b : writes) {
                OvlRecWrite w;
                w.ea = b->ea;
                w.mask = b->mask;
                memcpy(w.b, b->b, 16);
                fwrite(&w, sizeof w, 1, s_rec);
            }
            fflush(s_rec);
            s.rec_kept++;
            s.rec_bytes += h.size;
        }
    }
    k.busy = false;
}

void report(int index)
{
    const DecompFn& f = g_decomp_fns[index];
    Stat& s = s_stat[index];
    const uint64_t now = dod3_now_us();
    if (!s.last_us) {
        s.last_us = now;
        return;
    }
    if (now - s.last_us < 10000000) return;
    const double secs = (now - s.last_us) / 1e6;
    const uint64_t calls = s.calls;
    const double rate = (calls - s.last_calls) / secs;
    s.last_us = now;
    s.last_calls = calls;
    char up[120] = "";
    if (s.given_up)
        snprintf(up, sizeof up, ", %llu given up (last: %s %08X)", (unsigned long long)s.given_up.load(), s.last_why ? s.last_why : "?",
                 s.last_give_up);
    if (g_decomp_mode[index] == DECOMP_CHECK) {
        char rr[40] = "";
        if (s.ret_regs) {
            char t[32];
            snprintf(rr, sizeof rr, "; return registers differ: %s", ret_regs_text(s.ret_regs, t, sizeof t));
        }
        fprintf(stderr, "[decomp] %08X %s: %.0f calls/s; %llu checked, %llu differ, %llu unsettled; memory moved under %llu%s%s\n", f.addr,
                f.name, rate, (unsigned long long)s.checked.load(), (unsigned long long)s.differ.load(),
                (unsigned long long)s.unsettled.load(), (unsigned long long)s.moved.load(), up, rr);
    } else if (g_decomp_mode[index] == DECOMP_TIME && s.n[0] && s.n[1]) {
        const double l = (double)s.cyc[0] / (double)s.n[0], n = (double)s.cyc[1] / (double)s.n[1];
        fprintf(stderr, "[decomp] %08X %s: %.0f calls/s; lifted %.0f cycles a call, native %.0f (%.2fx), %.2f Mcycles/s saved\n", f.addr,
                f.name, rate, l, n, l / n, (l - n) * rate / 1e6);
    } else if (g_decomp_mode[index] == DECOMP_RECORD) {
        fprintf(stderr, "[decomp] %08X %s: %.0f calls/s; recorded %llu of %llu tried, %zu paths, %.1f KB%s\n", f.addr, f.name, rate,
                (unsigned long long)s.rec_kept.load(), (unsigned long long)s.rec_runs.load(), s.sigs.size(), s.rec_bytes / 1024.0, up);
    }
}

const char* mode_name(unsigned char m)
{
    static const char* const names[] = { "lifted", "native", "check", "time", "record" };
    return m < 5 ? names[m] : "?";
}

/* The run's counts of functions, and of calls, as one line of text. */
void summary(char* out, size_t size)
{
    int bodies = 0, in_check = 0, called = 0, compared = 0, differing = 0, unsettled_only = 0;
    uint64_t calls = 0, checked = 0, differ = 0, unsettled = 0, given_up = 0, moved = 0;
    for (int i = 0; i < g_decomp_count && i < kMaxFns; i++) {
        if (!g_decomp_fns[i].native) continue;
        bodies++;
        if (g_decomp_mode[i] != DECOMP_CHECK) continue;
        const Stat& s = s_stat[i];
        in_check++;
        called += s.calls != 0;
        compared += s.checked != 0;
        differing += s.differ != 0;
        unsettled_only += s.unsettled != 0 && s.differ == 0;
        calls += s.calls;
        checked += s.checked;
        differ += s.differ;
        unsettled += s.unsettled;
        given_up += s.given_up;
        moved += s.moved;
    }
    snprintf(out, size,
             "%d native bodies, %d of them in the check: %d called, %d compared, %d clean, %d differing, %d unsettled only; "
             "%llu calls, %llu compared, %llu differing, %llu unsettled, %llu given up, memory moved under %llu",
             bodies, in_check, called, compared, compared - differing - unsettled_only, differing, unsettled_only,
             (unsigned long long)calls, (unsigned long long)checked, (unsigned long long)differ, (unsigned long long)unsettled,
             (unsigned long long)given_up, (unsigned long long)moved);
}

void write_table()
{
    if (s_table_path.empty()) return;
    std::lock_guard<std::mutex> g(s_table_lock);
    const std::string tmp = s_table_path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    char line[400];
    summary(line, sizeof line);
    fprintf(f, "# %s\n", line);
    fprintf(f, "address\tname\tmode\tcalls\tcompared\tdiffering\tunsettled\tgiven_up\tmoved\tfirst_difference\tfirst_unsettled\t"
               "first_given_up\tfirst_moved_at\tret_regs_differ\tret_only\n");
    for (int i = 0; i < g_decomp_count && i < kMaxFns; i++) {
        const DecompFn& fn = g_decomp_fns[i];
        if (!fn.native) continue;
        Stat& s = s_stat[i];
        char first[200], uns[200], up[80], at[12] = "";
        {
            std::lock_guard<std::mutex> h(s_first_lock);
            memcpy(first, s.first, sizeof first);
            memcpy(uns, s.first_unsettled, sizeof uns);
            memcpy(up, s.first_up, sizeof up);
        }
        if (s.moved_at) snprintf(at, sizeof at, "%08X", s.moved_at.load());
        char rr[32];
        ret_regs_text(s.ret_regs, rr, sizeof rr);
        fprintf(f, "%08X\t%s\t%s\t%llu\t%llu\t%llu\t%llu\t%llu\t%llu\t%s\t%s\t%s\t%s\t%s\t%llu\n", fn.addr, fn.name, mode_name(g_decomp_mode[i]),
                (unsigned long long)s.calls.load(), (unsigned long long)s.checked.load(), (unsigned long long)s.differ.load(),
                (unsigned long long)s.unsettled.load(), (unsigned long long)s.given_up.load(), (unsigned long long)s.moved.load(), first,
                uns, up, at, rr, (unsigned long long)s.ret_only.load());
    }
    /* the memory other threads change most while a call is checked: the 40 blocks that moved most often */
    std::vector<std::pair<uint64_t, uint32_t>> top;
    {
        std::lock_guard<std::mutex> h(s_moved_lock);
        for (const auto& b : s_moved_blocks) top.push_back({ b.second, b.first });
    }
    std::sort(top.begin(), top.end(),
              [](const auto& a, const auto& b) { return a.first > b.first || (a.first == b.first && a.second < b.second); });
    for (size_t i = 0; i < top.size() && i < 40; i++) fprintf(f, "# moved\t%08X\t%llu\n", top[i].second, (unsigned long long)top[i].first);
    fclose(f);
    remove(s_table_path.c_str());
    rename(tmp.c_str(), s_table_path.c_str());
}

/* From the hooks, now and then: the counts into the log every 60 s, the table every 5 s. */
void tick()
{
    if (!s_checking) return;
    const uint64_t now = dod3_now_us();
    uint64_t next = s_summary_next_us;
    if (now >= next && s_summary_next_us.compare_exchange_strong(next, now + 60000000)) {
        char line[400];
        summary(line, sizeof line);
        fprintf(stderr, "[decomp] check: %s\n", line);
    }
    next = s_table_next_us;
    if (now >= next && s_table_next_us.compare_exchange_strong(next, now + 5000000)) write_table();
}

/* When the process ends by itself (one that is stopped from outside has the last tick's). */
void at_exit()
{
    char line[400];
    summary(line, sizeof line);
    fprintf(stderr, "[decomp] check: %s\n", line);
    write_table();
}

}  // namespace

void dod3_decomp_slow(int index, ppu_context* ctx)
{
    const DecompFn& f = g_decomp_fns[index];
    const unsigned char mode = g_decomp_mode[index];
    if (mode == DECOMP_LIFTED) return run_lifted(f, ctx);
    Stat& s = s_stat[index];
    const uint64_t c = s.calls++;
    if ((c & 0xFF) == 0) tick();
    if (!s_started) {
        if (dod3_now_us() - s_start_us >= s_from_us) s_started = true;
    } else if (mode == DECOMP_CHECK) {
        if ((c & 0xFF) == 0) report(index);
        if (c % (uint64_t)s_every == 0) return check(index, ctx);
    } else if (mode == DECOMP_RECORD) {
        if ((c & 0x3F) == 0) report(index);
        record(index, ctx);
    } else if (mode == DECOMP_TIME && f.native) {
        static thread_local int depth[kMaxFns];
        if (!depth[index]) {
            const int which = (int)(c >> 6 & 1);
            depth[index]++;
            const uint64_t c0 = dod3_cycles();
            if (which) f.native(ctx);
            else run_lifted(f, ctx);
            const uint64_t c1 = dod3_cycles();
            depth[index]--;
            if (c1 - c0 < 2000000) {      /* not a call the system took the processor away in */
                s.cyc[which] += c1 - c0;
                s.n[which]++;
            }
            if ((c & 0xFF) == 0) report(index);
            return;
        }
    }
    if (mode == DECOMP_NATIVE && f.native) f.native(ctx);
    else run_lifted(f, ctx);
}

void dod3_decomp_ab(int on)
{
    for (int i = 0; i < g_decomp_count; i++)
        if (s_chosen[i] && g_decomp_fns[i].native) g_decomp_mode[i] = on ? DECOMP_NATIVE : DECOMP_LIFTED;
}

void dod3_decomp_init()
{
    s_start_us = dod3_now_us();
    if (const char* e = getenv("DOD3_DECOMP_EVERY")) s_every = atoi(e) > 0 ? atoi(e) : 1;
    if (const char* e = getenv("DOD3_DECOMP_SHOW")) s_show = atoi(e) >= 0 ? atoi(e) : 12;
    if (const char* e = getenv("DOD3_DECOMP_RETALL")) s_ret_all = *e != '0';
    if (const char* e = getenv("DOD3_DECOMP_RETALL_LIVE")) {
        if (FILE* lf = fopen(e, "r")) {
            char l[256], regs[128];
            unsigned a;
            while (fgets(l, sizeof l, lf))
                if (sscanf(l, "%x %127s", &a, regs) == 2) {
                    static const char* const names[] = { "r3", "r4", "f1", "f2", "f3", "f4", "v2" };
                    uint32_t m = 0;
                    for (char* t = strtok(regs, "+"); t; t = strtok(nullptr, "+"))
                        for (int i = 0; i < 7; i++)
                            if (!strcmp(t, names[i])) m |= 1u << i;
                    if (m) s_ret_live[a] |= m;
                }
            fclose(lf);
            fprintf(stderr, "[decomp] return registers callers read: %zu bodies (%s)\n", s_ret_live.size(), e);
        }
    }
    if (const char* e = getenv("DOD3_DECOMP_STUBS")) g_ovl_stubs = *e == '1';
    if (const char* e = getenv("DOD3_DECOMP_FROM")) s_from_us = (uint64_t)atoi(e) * 1000000ull;
    if (const char* e = getenv("DOD3_DECOMP_REC_MAX")) s_rec_max = atoi(e);
    if (const char* e = getenv("DOD3_DECOMP_REC")) s_rec = fopen(e, "wb");
    const char* e = getenv("DOD3_DECOMP");
    const char* ab = getenv("DOD3_DECOMP_AB");
    int n_bodies = 0, n_mode[5] = {}, n_no_copy = 0;
    for (int i = 0; i < g_decomp_count && i < kMaxFns; i++) {
        /* With no DOD3_DECOMP, a body added or changed since 0.8.0 runs its lifted code
         * (decomp_since_080.h, issue #60); DOD3_DECOMP=native runs every body. */
        unsigned char m = !e && std::binary_search(std::begin(kDecompSince080), std::end(kDecompSince080),
                                                   g_decomp_fns[i].addr)
                              ? DECOMP_LIFTED
                              : DECOMP_NATIVE;
        /* In order, so a later item wins: "check,ScriptProcessEvent=native" checks all but that one. A bare mode is
         * every function's. */
        for (const char* p = e; p && *p;) {
            const char* c = strchr(p, ',');
            const size_t len = c ? (size_t)(c - p) : strlen(p);
            const char* q = (const char*)memchr(p, '=', len);
            if (!q) m = mode_of(p, len);
            else if (names(g_decomp_fns[i], p, (size_t)(q - p))) m = mode_of(q + 1, len - (size_t)(q + 1 - p));
            p = c ? c + 1 : nullptr;
        }
        /* one with no native body has nothing to run, to compare or to time against: its lifted body runs */
        if ((m == DECOMP_NATIVE || m == DECOMP_CHECK || m == DECOMP_TIME) && !g_decomp_fns[i].native) m = DECOMP_LIFTED;
        g_decomp_mode[i] = m;
        n_bodies += g_decomp_fns[i].native != nullptr;
        n_mode[m]++;
        n_no_copy += m == DECOMP_CHECK && !(g_decomp_fns[i].lifted_check && g_decomp_fns[i].native_check);
        s_chosen[i] = !ab;
        for (const char* p = ab; p && *p;) {
            const char* c = strchr(p, ',');
            const size_t len = c ? (size_t)(c - p) : strlen(p);
            if (names(g_decomp_fns[i], p, len)) s_chosen[i] = 1;
            p = c ? c + 1 : nullptr;
        }
    }
    if (!g_decomp_count) return;
    /* How many have a native body is the build's; what each does in this run is the mode's. (The count used to be
     * of the functions running native, so a run that checks them all said "0 of them native".) */
    char run[200];
    int p = snprintf(run, sizeof run, "%d run native, %d lifted", n_mode[DECOMP_NATIVE], n_mode[DECOMP_LIFTED]);
    if (n_mode[DECOMP_CHECK]) {
        p += snprintf(run + p, sizeof run - p, ", %d are checked against the lifted code", n_mode[DECOMP_CHECK]);
        if (n_no_copy) p += snprintf(run + p, sizeof run - p, " (%d of them cannot be: no copy to compare)", n_no_copy);
    }
    if (n_mode[DECOMP_TIME]) p += snprintf(run + p, sizeof run - p, ", %d are timed", n_mode[DECOMP_TIME]);
    if (n_mode[DECOMP_RECORD]) p += snprintf(run + p, sizeof run - p, ", %d are recorded", n_mode[DECOMP_RECORD]);
    fprintf(stderr, "[decomp] %d hooked functions, %d of them with a native body; in this run %s\n", g_decomp_count, n_bodies, run);
    if (n_mode[DECOMP_CHECK]) {
        s_checking = true;
        s_summary_next_us = dod3_now_us() + 60000000;
        const char* t = getenv("DOD3_DECOMP_TABLE");
        s_table_path = t ? t : "decomp_table.tsv";
        if (s_table_path == "0") s_table_path.clear();
        atexit(at_exit);
    }
}
