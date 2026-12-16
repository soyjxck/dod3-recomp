/*
 * Android Performance Hint API (ADPF / APerformanceHintManager) integration.
 *
 * Loads APerformanceHint_* symbols dynamically from libandroid.so so that
 * builds targeting ANDROID_PLATFORM=android-31 compile and Android 12 (API 31/32)
 * devices run without failing to resolve API 33/34 symbols at load time.
 */
#include "os/android/adpf.h"

#include <dlfcn.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <cstdlib>
#include <mutex>

struct APerformanceHintManager;
struct APerformanceHintSession;

namespace {

constexpr int kMaxTids = 16;
constexpr int64_t kMinActualNs = 100000LL;
constexpr int64_t kMaxActualNs = 250000000LL;

struct AdpfApi {
    APerformanceHintManager* (*getManager)(void) = nullptr;
    APerformanceHintSession* (*createSession)(APerformanceHintManager* manager, const int32_t* threadIds, size_t size,
                                              int64_t initialTargetWorkDurationNanos) = nullptr;
    int64_t (*getPreferredUpdateRateNanos)(APerformanceHintManager* manager) = nullptr;
    int (*updateTargetWorkDuration)(APerformanceHintSession* session, int64_t targetDurationNanos) = nullptr;
    int (*reportActualWorkDuration)(APerformanceHintSession* session, int64_t actualDurationNanos) = nullptr;
    void (*closeSession)(APerformanceHintSession* session) = nullptr;
    int (*setThreads)(APerformanceHintSession* session, const pid_t* threadIds, size_t size) = nullptr;
};

std::mutex s_mu;
void* s_lib = nullptr;
AdpfApi s_api;
APerformanceHintManager* s_manager = nullptr;
APerformanceHintSession* s_session = nullptr;
bool s_init_attempted = false;
bool s_shutdown = false;
bool s_atexit_registered = false;

int32_t s_tids[kMaxTids];
int s_num_tids = 0;

int64_t s_preferred_rate_ns = 0;
int64_t s_last_target_ns = 0;
int64_t s_last_report_ns = 0;
int64_t s_pending_max_actual_ns = 0;

int64_t monotonic_ns()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + (int64_t)ts.tv_nsec;
}

bool adpf_env_disabled(const char** out_val)
{
    const char* e = getenv("DOD3_ADPF");
    if (out_val) *out_val = e;
    return e && (strcmp(e, "0") == 0 || strcasecmp(e, "off") == 0);
}

void init_locked()
{
    s_init_attempted = true;

    const char* env_val = nullptr;
    if (adpf_env_disabled(&env_val)) {
        fprintf(stderr, "[adpf] disabled (DOD3_ADPF=%s)\n", env_val);
        return;
    }

    s_lib = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    if (!s_lib) {
        fprintf(stderr, "[adpf] unavailable (dlopen libandroid.so failed: %s)\n", dlerror());
        return;
    }

    s_api.getManager = reinterpret_cast<decltype(s_api.getManager)>(dlsym(s_lib, "APerformanceHint_getManager"));
    s_api.createSession =
        reinterpret_cast<decltype(s_api.createSession)>(dlsym(s_lib, "APerformanceHint_createSession"));
    s_api.getPreferredUpdateRateNanos = reinterpret_cast<decltype(s_api.getPreferredUpdateRateNanos)>(
        dlsym(s_lib, "APerformanceHint_getPreferredUpdateRateNanos"));
    s_api.updateTargetWorkDuration = reinterpret_cast<decltype(s_api.updateTargetWorkDuration)>(
        dlsym(s_lib, "APerformanceHint_updateTargetWorkDuration"));
    s_api.reportActualWorkDuration = reinterpret_cast<decltype(s_api.reportActualWorkDuration)>(
        dlsym(s_lib, "APerformanceHint_reportActualWorkDuration"));
    s_api.closeSession =
        reinterpret_cast<decltype(s_api.closeSession)>(dlsym(s_lib, "APerformanceHint_closeSession"));
    s_api.setThreads = reinterpret_cast<decltype(s_api.setThreads)>(dlsym(s_lib, "APerformanceHint_setThreads"));

    if (!s_api.getManager || !s_api.createSession || !s_api.getPreferredUpdateRateNanos ||
        !s_api.updateTargetWorkDuration || !s_api.reportActualWorkDuration || !s_api.closeSession) {
        fprintf(stderr, "[adpf] unavailable (APerformanceHint symbols not present; requires Android 13+)\n");
        dlclose(s_lib);
        s_lib = nullptr;
        s_api = {};
        return;
    }

    s_manager = s_api.getManager();
    if (!s_manager) {
        fprintf(stderr, "[adpf] unavailable (APerformanceHint_getManager returned null)\n");
        dlclose(s_lib);
        s_lib = nullptr;
        s_api = {};
        return;
    }

    s_preferred_rate_ns = s_api.getPreferredUpdateRateNanos(s_manager);
    if (!s_atexit_registered) {
        std::atexit(dod3_adpf_shutdown);
        s_atexit_registered = true;
    }
}

void close_stale_session_locked(const char* op, int rc)
{
    fprintf(stderr, "[adpf] %s failed (%d); closing stale session\n", op, rc);
    if (s_session && s_api.closeSession) {
        s_api.closeSession(s_session);
    }
    s_session = nullptr;
    s_last_target_ns = 0;
    s_last_report_ns = 0;
    s_pending_max_actual_ns = 0;
}

void prune_dead_tids_locked()
{
    const pid_t pid = getpid();
    int keep = 0;
    for (int i = 0; i < s_num_tids; i++) {
        if (s_tids[i] > 0 && syscall(SYS_tgkill, pid, (pid_t)s_tids[i], 0) == 0) {
            s_tids[keep++] = s_tids[i];
        }
    }
    s_num_tids = keep;
}

int set_threads_with_prune_locked()
{
    prune_dead_tids_locked();
    if (s_num_tids <= 0) return 0;

    pid_t pids[kMaxTids];
    for (int i = 0; i < s_num_tids; i++) pids[i] = (pid_t)s_tids[i];
    int rc = s_api.setThreads(s_session, pids, (size_t)s_num_tids);
    if (rc != 0) {
        prune_dead_tids_locked();
        if (s_num_tids <= 0) return 0;
        for (int i = 0; i < s_num_tids; i++) pids[i] = (pid_t)s_tids[i];
        rc = s_api.setThreads(s_session, pids, (size_t)s_num_tids);
    }
    return rc;
}

std::once_flag s_core_probe_once;
cpu_set_t s_big_mask;
unsigned long long s_big_mask_bits = 0;
int s_big_count = 0;
unsigned long s_min_khz = 0;
unsigned long s_max_khz = 0;
bool s_has_big_mask = false;

void probe_big_cores()
{
    unsigned long khz[32] = {};
    int valid = 0;
    unsigned long min_khz = 0;
    unsigned long max_khz = 0;

    for (int i = 0; i < 32; i++) {
        char path[96];
        snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
        FILE* f = fopen(path, "r");
        if (!f) continue;
        unsigned long v = 0;
        const int ok = fscanf(f, "%lu", &v);
        fclose(f);
        if (ok != 1 || v == 0) continue;
        khz[i] = v;
        if (valid == 0 || v < min_khz) min_khz = v;
        if (v > max_khz) max_khz = v;
        valid++;
    }

    if (valid < 2) {
        fprintf(stderr, "[affinity] skipped: only %d cpufreq cores probed; leaving affinity unrestricted\n", valid);
        return;
    }

    if (min_khz >= 2400000UL || (unsigned long long)max_khz * 4 < (unsigned long long)min_khz * 5) {
        fprintf(stderr,
                "[affinity] skipped: all-big-core or narrow-gap SoC (min %lu kHz, max %lu kHz); leaving affinity unrestricted\n",
                min_khz, max_khz);
        return;
    }

    int big_count = 0;
    cpu_set_t mask;
    CPU_ZERO(&mask);
    unsigned long long bits = 0;
    for (int i = 0; i < 32; i++) {
        if (khz[i] > min_khz) {
            CPU_SET(i, &mask);
            bits |= (1ULL << i);
            big_count++;
        }
    }

    if (big_count < 3) {
        fprintf(stderr,
                "[affinity] skipped: only %d big/prime cores (>%lu kHz, max %lu kHz); leaving affinity unrestricted\n",
                big_count, min_khz, max_khz);
        return;
    }

    s_big_mask = mask;
    s_big_mask_bits = bits;
    s_big_count = big_count;
    s_min_khz = min_khz;
    s_max_khz = max_khz;
    s_has_big_mask = true;
}

}  // namespace

extern "C" void dod3_android_pin_big_cores(const char* role)
{
    const char* e = getenv("DOD3_CPU_AFFINITY");
    if (e && (strcmp(e, "0") == 0 || strcasecmp(e, "off") == 0)) return;

    std::call_once(s_core_probe_once, probe_big_cores);
    if (!s_has_big_mask) return;

    const int tid = (int)syscall(SYS_gettid);
    if (sched_setaffinity(0, sizeof(s_big_mask), &s_big_mask) == 0) {
        fprintf(stderr, "[affinity] pinned %s (tid %d) to %d big/prime cores (mask 0x%llx, >%lu kHz, max %lu kHz)\n",
                role && *role ? role : "thread", tid, s_big_count, s_big_mask_bits, s_min_khz, s_max_khz);
    }
}

extern "C" void dod3_adpf_register_thread(int32_t tid)
{
    if (tid <= 0) return;

    bool is_new = false;
    {
        std::lock_guard<std::mutex> lk(s_mu);
        if (s_shutdown) return;

        for (int i = 0; i < s_num_tids; i++) {
            if (s_tids[i] == tid) return;
        }
        if (s_num_tids >= kMaxTids) {
            prune_dead_tids_locked();
            if (s_num_tids >= kMaxTids) return;
        }

        s_tids[s_num_tids++] = tid;
        is_new = true;

        if (s_session && s_api.setThreads) {
            const int rc = set_threads_with_prune_locked();
            if (rc != 0) {
                fprintf(stderr, "[adpf] setThreads failed (%d) with %d threads\n", rc, s_num_tids);
            }
        }
    }

    if (is_new && tid == (int32_t)syscall(SYS_gettid)) {
        dod3_android_pin_big_cores("game-thread");
    }
}

extern "C" void dod3_adpf_frame(int64_t target_ns, int64_t actual_ns)
{
    std::lock_guard<std::mutex> lk(s_mu);
    if (s_shutdown) return;

    if (!s_init_attempted) init_locked();
    if (!s_manager) return;

    if (target_ns <= 0) target_ns = 33333333LL;

    if (!s_session) {
        prune_dead_tids_locked();
        if (s_num_tids <= 0) return;
        s_session = s_api.createSession(s_manager, s_tids, (size_t)s_num_tids, target_ns);
        if (!s_session) {
            prune_dead_tids_locked();
            if (s_num_tids <= 0) return;
            s_session = s_api.createSession(s_manager, s_tids, (size_t)s_num_tids, target_ns);
        }
        if (!s_session) {
            fprintf(stderr, "[adpf] unavailable (APerformanceHint_createSession failed for %d threads)\n", s_num_tids);
            s_manager = nullptr;
            dlclose(s_lib);
            s_lib = nullptr;
            s_api = {};
            return;
        }
        s_last_target_ns = target_ns;
        s_last_report_ns = 0;
        s_pending_max_actual_ns = 0;
        fprintf(stderr,
                "[adpf] session started (%d threads, target %.2f ms, setThreads %s, preferred_rate %lld ns)\n",
                s_num_tids, (double)target_ns / 1e6, s_api.setThreads ? "yes" : "no", (long long)s_preferred_rate_ns);
    }

    if (target_ns != s_last_target_ns) {
        const int rc = s_api.updateTargetWorkDuration(s_session, target_ns);
        if (rc != 0) {
            close_stale_session_locked("updateTargetWorkDuration", rc);
            return;
        }
        s_last_target_ns = target_ns;
    }

    if (actual_ns < kMinActualNs)
        actual_ns = kMinActualNs;
    else if (actual_ns > kMaxActualNs)
        actual_ns = kMaxActualNs;

    const int64_t now_ns = monotonic_ns();
    if (s_preferred_rate_ns > 0 && s_last_report_ns > 0) {
        /* Allow 25% jitter headroom so a 60 Hz cap with ~16.5 ms frames isn't
         * inadvertently throttled down to 30 Hz when preferred_rate is 16.67 ms. */
        const int64_t min_interval = (s_preferred_rate_ns * 3) / 4;
        if (now_ns - s_last_report_ns < min_interval) {
            if (actual_ns > s_pending_max_actual_ns) s_pending_max_actual_ns = actual_ns;
            return;
        }
    }

    if (s_pending_max_actual_ns > actual_ns) actual_ns = s_pending_max_actual_ns;
    s_pending_max_actual_ns = 0;

    const int rc = s_api.reportActualWorkDuration(s_session, actual_ns);
    if (rc != 0) {
        close_stale_session_locked("reportActualWorkDuration", rc);
        return;
    }
    s_last_report_ns = now_ns;
}

extern "C" void dod3_adpf_reset_clock(void)
{
    std::lock_guard<std::mutex> lk(s_mu);
    s_last_target_ns = 0;
    s_last_report_ns = 0;
    s_pending_max_actual_ns = 0;
}

extern "C" void dod3_adpf_shutdown(void)
{
    std::lock_guard<std::mutex> lk(s_mu);
    if (s_shutdown) return;
    s_shutdown = true;

    if (s_session && s_api.closeSession) {
        s_api.closeSession(s_session);
        s_session = nullptr;
    }
    s_manager = nullptr;
    s_api = {};
    if (s_lib) {
        dlclose(s_lib);
        s_lib = nullptr;
    }
}
