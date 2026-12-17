/* DOD3_SHADER_WAIT: when the shipped shader list is compiled.
 *
 * Unset, "1" or "startup" (the default): the game waits at start until the
 * renderer's warm-up has built the list, as it has since 0.8.6.
 * "mission": that work runs as the game boots, and each level's load waits
 * until it is finished, so a mission does not hitch on it.
 * "0": the warm-up stays in the background, and what is not ready is built
 * when first drawn.
 *
 * A value that starts with 0 is off. Anything else is startup, which is what
 * a value other than 0 meant before this choice existed. */
#pragma once

#include <string.h>

enum {
    DOD3_SHADER_PRECACHE_OFF = 0,
    DOD3_SHADER_PRECACHE_STARTUP = 1,
    DOD3_SHADER_PRECACHE_MISSION = 2,
};

static inline int dod3_shader_precache_parse(const char* e)
{
    if (!e || !*e) return DOD3_SHADER_PRECACHE_STARTUP;
    if (e[0] == '0') return DOD3_SHADER_PRECACHE_OFF;
    if (!strcmp(e, "mission")) return DOD3_SHADER_PRECACHE_MISSION;
    return DOD3_SHADER_PRECACHE_STARTUP;
}
