// The judge measures both clocks in 30 Hz ticks, independently of render FPS.
#pragma once
#include <stdint.h>

// A completed note stops receiving calls. Clear its prompt after the hit window.
inline bool chart_fresh(uint64_t now, uint64_t seen) { return now - seen <= 120000u; }

inline float chart_seconds(float ticks) { return ticks / 30.f; }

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
