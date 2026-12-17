/* Shader precache (DOD3_SHADER_PRECACHE, dod3.ini).
 *
 * The renderer already builds the shipped pipeline list at start
 * (ps3recomp rsx_warmup.h). This says when the game waits for that work,
 * and for pipelines a load has asked for that are not ready yet, so a
 * mission does not hitch on them:
 *
 *   both (unset)   the full list before the game starts, and again before
 *                   each mission if anything is still being built
 *   start           the full list before the game starts only
 *   mission         not at the start; the loading screen before each
 *                   mission waits instead
 *   off             in the background during play
 *
 * DOD3_SHADER_WAIT, when it is set, still decides the start on its own
 * (0 does not wait there, anything else does). The mission half follows
 * DOD3_SHADER_PRECACHE only.
 *
 * The two predicates and the level gate are pure, so a test can run them
 * without the game (tools/shader_precache_test.cpp). */
#pragma once
#include <stdint.h>
#include <string.h>

enum Dod3ShaderPrecacheMode {
    DOD3_PRECACHE_OFF = 0,
    DOD3_PRECACHE_START = 1,
    DOD3_PRECACHE_MISSION = 2,
    DOD3_PRECACHE_BOTH = 3
};

/* Unset, "both", or a value this does not know: both. "0" is off. */
inline Dod3ShaderPrecacheMode dod3_shader_precache_parse(const char* value)
{
    if (!value || !value[0] || !strcmp(value, "both")) return DOD3_PRECACHE_BOTH;
    if (!strcmp(value, "start")) return DOD3_PRECACHE_START;
    if (!strcmp(value, "mission")) return DOD3_PRECACHE_MISSION;
    if (!strcmp(value, "off") || !strcmp(value, "0")) return DOD3_PRECACHE_OFF;
    return DOD3_PRECACHE_BOTH;
}

/* shader_wait set (including "0"): that wins. Unset: start and both wait. */
inline int dod3_shader_precache_waits_at_start(Dod3ShaderPrecacheMode mode, const char* shader_wait)
{
    if (shader_wait && shader_wait[0]) return shader_wait[0] != '0';
    return mode == DOD3_PRECACHE_START || mode == DOD3_PRECACHE_BOTH;
}

inline int dod3_shader_precache_waits_at_mission(Dod3ShaderPrecacheMode mode)
{
    return mode == DOD3_PRECACHE_MISSION || mode == DOD3_PRECACHE_BOTH;
}

/* One observation of the async-package count and the persistent level.
 * 1 once the packages have been idle for two observations of a level that
 * has not been precached yet. A load in the middle (packages pending) starts
 * that count again. dod3_shader_precache_mark ends it for this level. */
struct Dod3PrecacheGate {
    uint32_t seen;
    uint32_t settled;
    uint32_t precached;
    int seen_n;
    int loading;
};

inline int dod3_shader_precache_observe(Dod3PrecacheGate* g, uint32_t packages, uint32_t level)
{
    if (packages > 0) {
        g->loading = 1;
        g->seen = 0;
        g->seen_n = 0;
        return 0;
    }
    if (!g->loading && level == g->settled && level == g->precached) return 0;
    if (!level) return 0;
    if (level != g->seen) {
        g->seen = level;
        g->seen_n = 1;
        return 0;
    }
    g->seen_n++;
    if (g->seen_n < 2) return 0;
    g->loading = 0;
    g->settled = level;
    if (level == g->precached) return 0;
    return 1;
}

inline void dod3_shader_precache_mark(Dod3PrecacheGate* g, uint32_t level) { g->precached = level; }

/* The mission watch: `busy` is whether a shader is being built now. 1 when
 * the caller should wait. Each settled frame that is busy waits and starts
 * the idle count again, so the opening of a mission drains what its first
 * frames ask for. Eight settled frames with nothing building mark the level
 * done, and a later effect is not another wait. */
struct Dod3PrecacheWatch {
    Dod3PrecacheGate gate;
    uint32_t level;
    int quiet;
};

inline int dod3_shader_precache_watch(Dod3PrecacheWatch* w, uint32_t packages, uint32_t level, int busy)
{
    if (level != w->level) {
        w->level = level;
        w->quiet = 0;
    }
    if (!dod3_shader_precache_observe(&w->gate, packages, level)) return 0;
    if (busy) {
        w->quiet = 0;
        return 1;
    }
    if (++w->quiet >= 8) dod3_shader_precache_mark(&w->gate, level);
    return 0;
}

/* What this process does, from the environment the first time it is asked. */
int dod3_shader_precache_at_start(void);
int dod3_shader_precache_at_mission(void);

/* 1 while a mission's load is held until shaders are ready. The frame clock
 * keeps presenting, and the preparing-shaders bar uses the centre panel. */
int dod3_shader_precache_holding(void);

/* From the game thread, in the frame limiter's sleep: when a mission's load
 * has settled, wait out shaders that are still being built. */
void dod3_shader_precache_tick(void);
