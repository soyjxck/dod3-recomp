/* The shader-precache decision, with no renderer.
 *   cl /nologo /EHsc /std:c++17 /I src\patches src\patches\test_shader_precache.cpp
 *   g++ -std=c++17 -I src/patches -o test_shader_precache src/patches/test_shader_precache.cpp
 */
#include "shader_precache.h"

#include <stdio.h>
#include <string.h>

static int g_fails;

static void expect(int cond, const char* msg)
{
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", msg);
        g_fails++;
    }
}

int main(void)
{
    expect(dod3_shader_precache_mode(0) == DOD3_SHADER_PRECACHE_STARTUP, "unset waits at start-up");
    expect(dod3_shader_precache_mode("") == DOD3_SHADER_PRECACHE_STARTUP, "empty waits at start-up");
    expect(dod3_shader_precache_mode("1") == DOD3_SHADER_PRECACHE_STARTUP, "1 waits at start-up");
    expect(dod3_shader_precache_mode("startup") == DOD3_SHADER_PRECACHE_STARTUP, "startup");
    expect(dod3_shader_precache_mode("on") == DOD3_SHADER_PRECACHE_STARTUP, "on");
    expect(dod3_shader_precache_mode("0") == DOD3_SHADER_PRECACHE_OFF, "0 is off");
    expect(dod3_shader_precache_mode("off") == DOD3_SHADER_PRECACHE_OFF, "off");
    expect(dod3_shader_precache_mode("mission") == DOD3_SHADER_PRECACHE_MISSION, "mission");

    expect(dod3_shader_precache_canon("1") == 0, "1 is the At startup row");
    expect(dod3_shader_precache_canon("startup") == 0, "startup is the At startup row");
    expect(dod3_shader_precache_canon(0) == 0, "unset is the At startup row");
    expect(strcmp(dod3_shader_precache_canon("0"), "0") == 0, "0 stays Off");
    expect(strcmp(dod3_shader_precache_canon("off"), "0") == 0, "off is Off");
    expect(strcmp(dod3_shader_precache_canon("mission"), "mission") == 0, "mission stays");

    expect(dod3_shader_precache_should_hold(DOD3_SHADER_PRECACHE_MISSION, 1, 1, 0) == 1,
           "a finished load with shaders still building holds");
    expect(dod3_shader_precache_should_hold(DOD3_SHADER_PRECACHE_MISSION, 1, 1, 4) == 0,
           "packages still coming in: the load goes on");
    expect(dod3_shader_precache_should_hold(DOD3_SHADER_PRECACHE_MISSION, 0, 1, 0) == 0,
           "shaders already built: play starts");
    expect(dod3_shader_precache_should_hold(DOD3_SHADER_PRECACHE_MISSION, 1, 0, 0) == 0,
           "no load was seen");
    expect(dod3_shader_precache_should_hold(DOD3_SHADER_PRECACHE_STARTUP, 1, 1, 0) == 0,
           "start-up mode does not hold at a mission");
    expect(dod3_shader_precache_should_hold(DOD3_SHADER_PRECACHE_OFF, 1, 1, 0) == 0, "off never holds");

    if (g_fails) {
        fprintf(stderr, "%d failed\n", g_fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
