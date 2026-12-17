/* Shader precache (DOD3_SHADER_WAIT): compile the renderer's shipped pipeline
 * list ahead of play. Unset, "1", "startup" or "on" waits at start-up, which
 * is the default. "0" or "off" compiles in the background and builds whatever
 * is left on first draw. "mission" lets the title start and holds when a
 * load's packages are in, before play resumes, until that same list is built.
 *
 * The Graphics page's Shader Precache row writes this key (settings_menu.cpp).
 * The mode and the hold decision are pure, so a test can call them with no
 * renderer. The wait itself is dod3_shader_precache_on_frame. */
#ifndef DOD3_SHADER_PRECACHE_H
#define DOD3_SHADER_PRECACHE_H

#include <string.h>

enum {
    DOD3_SHADER_PRECACHE_OFF = 0,
    DOD3_SHADER_PRECACHE_STARTUP = 1,
    DOD3_SHADER_PRECACHE_MISSION = 2,
};

/* What `DOD3_SHADER_WAIT` asks for. Anything that is not off or mission is
 * start-up: before this row existed, any value other than 0 waited. */
static inline int dod3_shader_precache_mode(const char* wait)
{
    if (!wait || !*wait) return DOD3_SHADER_PRECACHE_STARTUP;
    if (wait[0] == '0' || !strcmp(wait, "off")) return DOD3_SHADER_PRECACHE_OFF;
    if (!strcmp(wait, "mission")) return DOD3_SHADER_PRECACHE_MISSION;
    return DOD3_SHADER_PRECACHE_STARTUP;
}

/* The settings row's value for `wait`: NULL is At startup, "0" is Off,
 * "mission" is Before each mission. */
static inline const char* dod3_shader_precache_canon(const char* wait)
{
    const int mode = dod3_shader_precache_mode(wait);
    if (mode == DOD3_SHADER_PRECACHE_OFF) return "0";
    if (mode == DOD3_SHADER_PRECACHE_MISSION) return "mission";
    return 0;
}

/* Hold play when a mission load has finished (its packages are in) and the
 * pipeline list is still being built. `load_seen` is the caller's: a load
 * whose screen it has watched, not yet released into play. */
static inline int dod3_shader_precache_should_hold(int mode, int warmup_running, int load_seen,
                                                   int packages_pending)
{
    return mode == DOD3_SHADER_PRECACHE_MISSION && warmup_running && load_seen && packages_pending == 0;
}

#ifdef __cplusplus
extern "C" {
#endif

/* The mode read once from the environment. */
int dod3_shader_precache_boot_mode(void);

/* 1 while play is held for a mission's shaders (the bar's note). */
int dod3_shader_precache_holding(void);

/* From the guest's frame limiter. `frame_draws` is the draws of the last
 * presented frame; `packages` is how many the async loader still has. A
 * loading screen is a quiet frame (under 300 draws) with packages pending.
 * When those packages are in and the warm-up is still running, play waits. */
void dod3_shader_precache_on_frame(unsigned frame_draws, unsigned packages);

/* The frame clock's black frames while the title is held at start-up, and a
 * re-present of the loading frame while a mission waits. */
void dod3_guest_hold(int on);

#ifdef __cplusplus
}
#endif

#endif /* DOD3_SHADER_PRECACHE_H */
