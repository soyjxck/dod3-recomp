/*
 * Edge zlib inflate, natively.
 *
 * Drakengard 3 streams its packages in 64-128 KB zlib chunks, and every chunk
 * is inflated by Sony's Edge zlib SPU task (spu_0001, edgezlib_inflate_task):
 * the PPU's edgeZlibAddInflateQueueElement (func_00AC7428) pushes a 32-byte
 * request onto an LFQueue and the task pops it, inflates and counts the
 * request's work-to-do counter down. Lifted, that task is the slowest link in
 * streaming: the main thread waits on it in UE3's async archive (usleep at
 * 0x0014163C) for whole frames -- the 300 ms freezes in gameplay.
 *
 * So the push inflates the chunk itself, with the host's zlib, straight from
 * guest memory into the request's output buffer, and hands the task a request
 * that only copies 16 bytes of that output onto themselves. The task still
 * pops it and counts down the counter and sets the event flag exactly as for a
 * real one -- Edge's own completion code, untouched -- it just has nothing left
 * to inflate. A chunk that does not inflate cleanly to the size asked for, or
 * whose zlib trailer's Adler-32 disagrees, goes to the task unchanged.
 *
 * The request (big-endian words, as func_00AC7428 builds it and the task's
 * loop at 0x31C8 reads it):
 *   +00 compressed EA        +04 output EA
 *   +08 compressed bytes     +0C output bytes
 *   +10 work-to-do counter EA | bit 0: 1 inflate, 0 copy
 *   +14 event flag EA        +18 u16 event flag bits
 *   +1A u16 bytes of the stream to drop before the output
 *   +1C u16 bytes of the stream to drop after it
 * The task only takes a copy request of up to 64 KB, hence the short copy.
 *
 * DOD3_ZLIB_NATIVE=0 leaves every request to the task.
 * DOD3_ZLIB_ASYNC=0 inflates synchronously on the pushing PPU thread.
 * DOD3_ZLIB_THREADS=<n> sets the async worker count (default 2, max 16).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>
#include <vector>
#include <zlib.h>
#include "cpu/eboot.h"   /* the EBOOT version's addresses */
#include "ppu_context.h"
#include "util.h"

extern "C" uint8_t* vm_base;
extern "C" PPU_THREAD_LOCAL ppu_context* g_active_ctx;
extern "C" void ppu_resv_register(ppu_context* c);
extern "C" int dod3_lfq_push_32(ppu_context* ctx, uint32_t q_ea, const uint32_t words[8]);

namespace {

constexpr uint32_t kAddInflateQueueElementPush = DOD3_A_INFLATE_PUSH_LR;   /* lr of its LFQueue push */

std::atomic<unsigned long long> s_native, s_to_task, s_bad, s_bytes_in, s_bytes_out, s_ns;
std::atomic<unsigned long long> s_async_enqueued, s_async_pushed, s_async_push_err;

bool enabled()
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("DOD3_ZLIB_NATIVE");
        on = !(e && e[0] == '0');
    }
    return on != 0;
}

bool async_enabled()
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("DOD3_ZLIB_ASYNC");
        on = !(e && e[0] == '0');
    }
    return on != 0;
}

int configured_threads(int max_workers)
{
    const char* e = getenv("DOD3_ZLIB_THREADS");
    int n = (e && *e) ? atoi(e) : 2;
    if (n < 1) n = 1;
    if (n > max_workers) n = max_workers;
    return n;
}

void report()
{
    const double ms = (double)s_ns.load() / 1e6;
    const unsigned long long enq = s_async_enqueued.load();
    const unsigned long long pushed = s_async_pushed.load();
    const unsigned long long perr = s_async_push_err.load();
    if (enq || pushed || perr) {
        fprintf(stderr,
                "[edgezlib] %llu chunks inflated natively (%.1f MB -> %.1f MB in %.0f ms), "
                "%llu left to the SPU task, %llu that failed to inflate or check "
                "(async queued=%llu pushed=%llu push_err=%llu)\n",
                s_native.load(), (double)s_bytes_in.load() / 1048576.0, (double)s_bytes_out.load() / 1048576.0, ms,
                s_to_task.load(), s_bad.load(), enq, pushed, perr);
    } else {
        fprintf(stderr,
                "[edgezlib] %llu chunks inflated natively (%.1f MB -> %.1f MB in %.0f ms), "
                "%llu left to the SPU task, %llu that failed to inflate or check\n",
                s_native.load(), (double)s_bytes_in.load() / 1048576.0, (double)s_bytes_out.load() / 1048576.0, ms,
                s_to_task.load(), s_bad.load());
    }
}

struct ThreadZStream {
    z_stream z{};
    bool ready = false;

    bool prepare()
    {
        if (ready) {
            if (inflateReset2(&z, -15) == Z_OK) return true;
            inflateEnd(&z);
            ready = false;
        }
        memset(&z, 0, sizeof z);
        if (inflateInit2(&z, -15) != Z_OK) return false;
        ready = true;
        return true;
    }

    void reset_after_error()
    {
        if (!ready) return;
        if (inflateReset2(&z, -15) != Z_OK) {
            inflateEnd(&z);
            ready = false;
        }
    }

    ~ThreadZStream()
    {
        if (ready) inflateEnd(&z);
    }
};

/* A thread's scratch output for a chunk that drops bytes at either end: the
 * storage is kept between calls, and it is not zeroed — the inflate writes
 * every byte it is asked for. The destructor frees what the thread kept when
 * it ends (a worker of AsyncPool's, a transient PPU thread), which the plain
 * thread_local pointer did not. */
struct ScratchOut {
    uint8_t* buf = nullptr;
    uint32_t cap = 0;
    ~ScratchOut() { delete[] buf; }
    uint8_t* get(uint32_t n)
    {
        if (cap < n) {
            uint8_t* p = new (std::nothrow) uint8_t[n];
            if (!p) return nullptr;
            delete[] buf;
            buf = p;
            cap = n;
        }
        return buf;
    }
};
static uint8_t* scratch_out(uint32_t n)
{
    thread_local ScratchOut s;
    return s.get(n);
}

/* Inflate the raw deflate stream at `in` into `out` (exactly `total` bytes);
 * true when it ends there and any Adler-32 trailer after it agrees. */
bool inflate_exact(const uint8_t* in, uint32_t in_size, uint8_t* out, uint32_t total)
{
    thread_local ThreadZStream zs;
    if (!zs.prepare()) return false;
    zs.z.next_in = const_cast<Bytef*>(in);
    zs.z.avail_in = in_size;
    zs.z.next_out = out;
    zs.z.avail_out = total;
    const int rc = inflate(&zs.z, Z_FINISH);
    const bool ended = rc == Z_STREAM_END && zs.z.total_out == total;
    const uint32_t left = zs.z.avail_in;
    const uint8_t* tail = zs.z.next_in;
    zs.z.next_in = nullptr;
    zs.z.avail_in = 0;
    zs.z.next_out = nullptr;
    zs.z.avail_out = 0;
    if (!ended) {
        zs.reset_after_error();
        return false;
    }
    if (left >= 4 && dod3_be32(tail) != (uint32_t)adler32(adler32(0, nullptr, 0), out, total)) return false;
    return true;
}

bool inflate_request(uint32_t req[8])
{
    const uint32_t in_ea = req[0], out_ea = req[1], in_size = req[2], out_size = req[3];
    const uint32_t skip_begin = req[6] & 0xFFFFu, skip_end = req[7] >> 16;
    if (!(req[4] & 1u) || !out_size || !in_size) {
        s_to_task++;
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    const uint32_t total = skip_begin + out_size + skip_end;
    bool ok;
    if (!skip_begin && !skip_end) {
        ok = inflate_exact(vm_base + in_ea, in_size, vm_base + out_ea, out_size);
    } else {
        uint8_t* tmp = scratch_out(total);
        ok = tmp && inflate_exact(vm_base + in_ea, in_size, tmp, total);
        if (ok) memcpy(vm_base + out_ea, tmp + skip_begin, out_size);
    }
    if (!ok) {
        /* The task inflates it again and writes every output byte. */
        if (s_bad++ < 8)
            fprintf(stderr,
                    "[edgezlib] chunk in=0x%08X (%u B) out=0x%08X (%u B, skip %u/%u) "
                    "did not inflate cleanly here; left to the SPU task\n",
                    in_ea, in_size, out_ea, out_size, skip_begin, skip_end);
        return false;
    }
    s_ns +=
        (unsigned long long)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0)
            .count();
    s_bytes_in += in_size;
    s_bytes_out += out_size;
    if (++s_native % 2000 == 0) report();   /* runs are often killed, not exited */

    /* The copy the task is left: 16 bytes of the output onto themselves, from
     * a 16-byte-aligned spot when the output has one. */
    uint32_t at = (out_ea + 15u) & ~15u, n = 16;
    if (at + n > out_ea + out_size) {
        at = out_ea;
        n = out_size < 16 ? out_size : 16;
    }
    req[0] = at;
    req[1] = at;
    req[2] = n;
    req[3] = n;
    req[4] &= ~1u;                          /* copy */
    req[6] &= 0xFFFF0000u;                  /* event flag bits stay; no skips */
    req[7] = 0;
    return true;
}

struct ZlibJob {
    uint32_t q_ea;
    uint32_t req[8];
};

struct AsyncPool {
    static constexpr size_t kQueueCap = 256;
    static constexpr int kMaxWorkers = 16;
    static constexpr uint64_t kResvInvalid = 0x100000000ull;

    std::mutex mu;
    std::condition_variable cv_work;
    std::condition_variable cv_space;
    ZlibJob ring[kQueueCap]{};
    size_t head = 0;
    size_t tail = 0;
    size_t count = 0;
    bool started = false;
    bool stopping = false;
    std::vector<std::thread> workers;
    /* Registered in ppu_loader's append-only g_resv_ctxs (no unregister API),
     * so these contexts remain in static storage for the process lifetime. */
    ppu_context worker_ctxs[kMaxWorkers]{};

    void worker_main(int idx)
    {
        ppu_context* ctx = &worker_ctxs[idx];
        ppu_context_init(ctx);
        ctx->thread_id = 0x7FFF0000ull + (uint64_t)idx;
        __atomic_store_n(&ctx->reserve_addr, kResvInvalid, __ATOMIC_RELAXED);
        ppu_resv_register(ctx);
        g_active_ctx = ctx;

        for (;;) {
            ZlibJob job{};
            {
                std::unique_lock<std::mutex> lk(mu);
                cv_work.wait(lk, [this] { return count > 0 || stopping; });
                if (count == 0 && stopping) break;
                job = ring[head];
                head = (head + 1) % kQueueCap;
                --count;
                cv_space.notify_one();
            }

            inflate_request(job.req);

            const int rc = dod3_lfq_push_32(ctx, job.q_ea, job.req);
            if (rc != 0) {
                if (s_async_push_err++ < 8)
                    fprintf(stderr, "[edgezlib] worker %d dod3_lfq_push_32(q=0x%08X) failed rc=0x%08X\n",
                            idx, job.q_ea, (unsigned)rc);
            } else {
                s_async_pushed++;
            }
        }

        __atomic_store_n(&ctx->reserve_addr, kResvInvalid, __ATOMIC_RELAXED);
        g_active_ctx = nullptr;
    }

    void start_locked()
    {
        started = true;
        const int nthreads = configured_threads(kMaxWorkers);
        workers.reserve((size_t)nthreads);
        for (int i = 0; i < nthreads; i++) {
            workers.emplace_back(&AsyncPool::worker_main, this, i);
        }
        fprintf(stderr, "[edgezlib] async worker pool started (%d thread%s, queue capacity %zu)\n",
                nthreads, nthreads == 1 ? "" : "s", kQueueCap);
    }

    bool try_enqueue(uint32_t q_ea, const uint32_t req[8])
    {
        std::unique_lock<std::mutex> lk(mu);
        if (stopping) return false;
        if (!started) start_locked();
        if (stopping || workers.empty()) return false;

        cv_space.wait(lk, [this] { return count < kQueueCap || stopping; });
        if (stopping) return false;

        ZlibJob& slot = ring[tail];
        slot.q_ea = q_ea;
        memcpy(slot.req, req, sizeof slot.req);
        tail = (tail + 1) % kQueueCap;
        ++count;
        s_async_enqueued++;
        lk.unlock();
        cv_work.notify_one();
        return true;
    }

    void shutdown()
    {
        std::vector<std::thread> to_join;
        {
            std::lock_guard<std::mutex> lk(mu);
            if (stopping && workers.empty()) return;
            stopping = true;
            to_join.swap(workers);
        }
        cv_work.notify_all();
        cv_space.notify_all();
        for (auto& t : to_join) {
            if (t.joinable()) t.join();
        }
    }

    ~AsyncPool() { shutdown(); }
};

AsyncPool s_pool;
std::once_flag s_atexit_once;

void on_exit_cleanup()
{
    s_pool.shutdown();
    report();
}

void ensure_atexit()
{
    std::call_once(s_atexit_once, [] { atexit(on_exit_cleanup); });
}

}  // namespace

/* Enqueues a blocking Edge zlib inflate request to the async worker pool.
 * Returns 1 when queued (the caller returns CELL_OK immediately without
 * pushing to the guest LFQueue; a worker inflates and pushes via
 * dod3_lfq_push_32). Returns 0 to fall back to synchronous handling. */
extern "C" int dod3_edgezlib_try_enqueue(uint32_t lr, uint32_t q_ea, const uint32_t req[8])
{
    if (lr != kAddInflateQueueElementPush || !enabled() || !async_enabled()) return 0;
    if (!q_ea || !req) return 0;
    if (!(req[4] & 1u) || !req[3] || !req[2]) return 0;
    ensure_atexit();
    return s_pool.try_enqueue(q_ea, req) ? 1 : 0;
}

/* Called by the LFQueue push with the request about to be queued (8 words,
 * host order). Returns 1 when the chunk was inflated here and req now holds
 * the copy request to queue in its place. */
extern "C" int dod3_edgezlib_push(uint32_t lr, uint32_t req[8])
{
    if (lr != kAddInflateQueueElementPush || !enabled()) return 0;
    ensure_atexit();
    return inflate_request(req) ? 1 : 0;
}
