/* Timing for the final song's rhythm prompts (src/patches/song_prompts.cpp).
 *
 * Branch D's last mission judges each note in func_0091D8F0: the note's hit
 * time is a float at note +0x50, and any of eight buttons counts. The rings
 * the mission draws are not that time. The lane wants the times themselves,
 * early enough to slide a marker down to a line.
 *
 * Two places those times can sit, both checked against a fake memory by
 * src/patches/song_chart_test.cpp:
 *   - a UE3 TArray of note pointers on the note's owner (or on an object the
 *     note points at): data, count, capacity, and the note itself is one of
 *     the pointers;
 *   - the notes packed one after another, the hit time still at +0x50, a
 *     fixed stride apart.
 * Anything that is not a run of hit times, with this note among them, is
 * left out. Notes the judge reports later are merged in by chart_remember.
 */
#pragma once
#include <stdint.h>

struct ChartMem {
    uint32_t (*r32)(uint32_t ea, void* user);
    float (*rf)(uint32_t ea, void* user);
    int (*ok)(uint32_t ea, uint32_t bytes, void* user);   /* 1 when those bytes may be read */
    void* user;
};

/* Seconds until the line: 0 on the line, 1 at the far end of the lead.
 * A note already due stays on the line. */
inline float chart_approach(float dt, float lead)
{
    if (!(lead > 0.f) || dt <= 0.f) return 0.f;
    if (dt >= lead) return 1.f;
    return dt / lead;
}

/* The lane is up when a note is on it, or the next press is close enough
 * that the countdown is the prompt (the last note, after the screen goes
 * dark, is one of those). */
inline int chart_should_show(int window_count, float next_dt, float countdown)
{
    if (window_count > 0) return 1;
    return next_dt >= 0.f && next_dt <= countdown;
}

/* Insert a hit time into a sorted list. The same note is judged every frame,
 * so a time already present (within a millisecond) is not added again. */
inline int chart_remember(float* times, int count, int cap, float t)
{
    if (!(t == t) || t < -0.5f || t > 900.f || cap <= 0) return count;
    int lo = 0, hi = count;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (times[mid] < t) lo = mid + 1;
        else hi = mid;
    }
    if (lo < count && times[lo] - t < 0.0008f && t - times[lo] < 0.0008f) return count;
    if (lo > 0 && t - times[lo - 1] < 0.0008f && times[lo - 1] - t < 0.0008f) return count;
    if (count >= cap) return count;
    for (int i = count; i > lo; --i) times[i] = times[i - 1];
    times[lo] = t;
    return count + 1;
}

inline void chart_replace(float* times, int* count, int cap, const float* src, int n)
{
    float tmp[256];
    const int lim_cap = cap < 256 ? cap : 256;
    int m = 0;
    const int lim = n < lim_cap ? n : lim_cap;
    for (int i = 0; i < lim; i++) m = chart_remember(tmp, m, lim_cap, src[i]);
    for (int i = 0; i < m; i++) times[i] = tmp[i];
    *count = m;
}

/* Notes whose hit is within `hold` seconds after the song's time, or within
 * `lead` before it. `dt_out` is seconds until each of those hits, soonest
 * first. `next_dt` is the soonest of them that has not fallen off the line;
 * negative when none is left. */
inline int chart_window(const float* times, int count, float song, float lead, float hold, float* dt_out, int dt_cap,
                        float* next_dt)
{
    *next_dt = -1.f;
    int n = 0;
    int have = 0;
    for (int i = 0; i < count; i++) {
        const float dt = times[i] - song;
        if (dt < -hold) continue;
        if (!have) {
            *next_dt = dt;
            have = 1;
        }
        if (dt > lead) break;
        if (n < dt_cap) dt_out[n++] = dt;
    }
    return n;
}

inline int chart_time_ok(float t)
{
    return t == t && t >= -0.5f && t < 900.f;
}

inline int chart_read_time(const ChartMem& m, uint32_t note, float* t)
{
    if (!note || note > 0xDFFFFFACu || (note & 3u) || !m.ok(note + 0x50u, 4u, m.user)) return 0;
    *t = m.rf(note + 0x50u, m.user);
    return chart_time_ok(*t);
}

inline int chart_contains_time(const float* times, int n, float t)
{
    for (int i = 0; i < n; i++)
        if (times[i] > t - 0.001f && times[i] < t + 0.001f) return 1;
    return 0;
}

/* A TArray<note*> at owner+off. The current note has to be in it, and the
 * hit times have to be a sequence. Returns how many times were written. */
inline int chart_try_pointers(const ChartMem& m, uint32_t note, float note_time, uint32_t owner, float* out, int cap)
{
    if (!owner || owner > 0xDFFFFC00u || (owner & 3u) || cap <= 0) return 0;
    for (uint32_t off = 0; off + 12u <= 0x400u; off += 4u) {
        if (!m.ok(owner + off, 12u, m.user)) continue;
        const uint32_t data = m.r32(owner + off, m.user);
        const uint32_t num = m.r32(owner + off + 4u, m.user);
        const uint32_t mx = m.r32(owner + off + 8u, m.user);
        if (num < 16u || num > 400u) continue;
        if (mx < num || mx > num * 4u + 64u || mx > 2048u) continue;
        if (data < 0x10000u || data > 0xE0000000u - num * 4u || (data & 3u)) continue;
        const uint32_t sample = num < 24u ? num : 24u;
        int good = 0, ordered = 0, has = 0, bad = 0;
        float prev = -1.0e9f;
        for (uint32_t i = 0; i < sample; i++) {
            if (!m.ok(data + i * 4u, 4u, m.user)) {
                bad = 1;
                break;
            }
            const uint32_t p = m.r32(data + i * 4u, m.user);
            if (p == note) has = 1;
            float t = 0;
            if (!chart_read_time(m, p, &t)) {
                bad = 1;
                break;
            }
            if (t + 0.05f >= prev) ordered++;
            prev = t;
            good++;
        }
        if (bad || good < 12 || ordered < good - 1) continue;
        if (!has) {
            for (uint32_t i = sample; i < num; i++) {
                if (!m.ok(data + i * 4u, 4u, m.user)) break;
                if (m.r32(data + i * 4u, m.user) == note) {
                    has = 1;
                    break;
                }
            }
        }
        if (!has) continue;
        int n = 0;
        prev = -1.0e9f;
        for (uint32_t i = 0; i < num && n < cap; i++) {
            if (!m.ok(data + i * 4u, 4u, m.user)) break;
            const uint32_t p = m.r32(data + i * 4u, m.user);
            float t = 0;
            if (!chart_read_time(m, p, &t)) break;
            if (n && t + 0.02f < prev) break;
            if (n && t - prev > 45.f) break;
            out[n++] = t;
            prev = t;
        }
        if (n >= 12 && chart_contains_time(out, n, note_time)) {
            float sorted[256];
            const int lim = n < 256 ? n : 256;
            int mrg = 0;
            for (int i = 0; i < lim; i++) mrg = chart_remember(sorted, mrg, lim < cap ? lim : cap, out[i]);
            const int keep = mrg < cap ? mrg : cap;
            for (int i = 0; i < keep; i++) out[i] = sorted[i];
            return keep;
        }
    }
    return 0;
}

/* Notes laid end to end. A stride counts when several neighbours are later
 * hit times a beat or so apart, then the run is walked both ways. */
inline int chart_try_stride(const ChartMem& m, uint32_t note, float note_time, float* out, int cap)
{
    int best = 0;
    float best_times[256];
    for (uint32_t stride = 0x60u; stride <= 0x200u; stride += 4u) {
        int gaps = 0, fwd = 0;
        float prev = note_time;
        for (int i = 1; i <= 5; i++) {
            const uint64_t base = (uint64_t)note + (uint64_t)i * stride;
            if (base > 0xDFFFFFFFull) break;
            float t = 0;
            if (!chart_read_time(m, (uint32_t)base, &t)) break;
            const float gap = t - prev;
            if (gap < 0.04f || gap > 12.f) break;
            if (gap >= 0.08f && gap <= 2.5f) gaps++;
            prev = t;
            fwd++;
        }
        if (fwd < 4 || gaps < 2) continue;
        float back[256];
        int nb = 0;
        prev = note_time;
        for (int i = 1; i < 256 && nb < 256; i++) {
            if ((uint64_t)i * stride > note) break;
            const uint64_t base = (uint64_t)note - (uint64_t)i * stride;
            if (base < 0x10000ull) break;
            float t = 0;
            if (!chart_read_time(m, (uint32_t)base, &t)) break;
            const float gap = prev - t;
            if (gap < 0.04f || gap > 12.f) break;
            back[nb++] = t;
            prev = t;
        }
        float seq[256];
        int n = 0;
        for (int i = nb - 1; i >= 0 && n < cap && n < 256; --i) seq[n++] = back[i];
        if (n < cap && n < 256) seq[n++] = note_time;
        prev = note_time;
        for (int i = 1; n < cap && n < 256; i++) {
            const uint64_t base = (uint64_t)note + (uint64_t)i * stride;
            if (base > 0xDFFFFFFFull) break;
            float t = 0;
            if (!chart_read_time(m, (uint32_t)base, &t)) break;
            const float gap = t - prev;
            if (gap < 0.04f || gap > 12.f) break;
            seq[n++] = t;
            prev = t;
        }
        if (n >= 8 && n > best) {
            best = n;
            for (int i = 0; i < n; i++) best_times[i] = seq[i];
        }
    }
    if (best < 8) return 0;
    const int keep = best < cap ? best : cap;
    for (int i = 0; i < keep; i++) out[i] = best_times[i];
    return keep;
}

/* The note list, if either layout holds it. 0 when this memory does not. */
inline int chart_discover(const ChartMem& m, uint32_t note, float note_time, uint32_t owner, float* out, int cap)
{
    if (note > 0xDFFFFFACu || !note || cap <= 0) return 0;
    uint32_t cand[12];
    int nc = 0;
    auto add = [&](uint32_t p) {
        if (!p || (p & 3u) || p < 0x10000u || nc >= 12) return;
        for (int i = 0; i < nc; i++)
            if (cand[i] == p) return;
        cand[nc++] = p;
    };
    add(owner);
    for (uint32_t off = 0; off < 0x48u; off += 4u) {
        if (!m.ok(note + off, 4u, m.user)) continue;
        add(m.r32(note + off, m.user));
    }
    int best = 0;
    float best_times[256];
    for (int c = 0; c < nc; c++) {
        float got[256];
        const int n = chart_try_pointers(m, note, note_time, cand[c], got, cap < 256 ? cap : 256);
        if (n > best) {
            best = n;
            for (int i = 0; i < n; i++) best_times[i] = got[i];
        }
    }
    if (best >= 12) {
        const int keep = best < cap ? best : cap;
        for (int i = 0; i < keep; i++) out[i] = best_times[i];
        return keep;
    }
    return chart_try_stride(m, note, note_time, out, cap);
}
