/* The precache decision, without the game: how DOD3_SHADER_PRECACHE is read,
 * and when a mission's load is far enough along to wait.
 *   cl /nologo /EHsc /std:c++17 tools\shader_precache_test.cpp
 *   g++ -std=c++17 tools/shader_precache_test.cpp -o shader_precache_test */
#include "../src/patches/shader_precache.h"

#include <stdio.h>
#include <string.h>

static int g_failed;

static void expect(int cond, const char* what)
{
    if (cond) return;
    fprintf(stderr, "FAIL %s\n", what);
    g_failed++;
}

static void test_parse(void)
{
    expect(dod3_shader_precache_parse(NULL) == DOD3_PRECACHE_BOTH, "unset is both");
    expect(dod3_shader_precache_parse("") == DOD3_PRECACHE_BOTH, "empty is both");
    expect(dod3_shader_precache_parse("both") == DOD3_PRECACHE_BOTH, "both");
    expect(dod3_shader_precache_parse("start") == DOD3_PRECACHE_START, "start");
    expect(dod3_shader_precache_parse("mission") == DOD3_PRECACHE_MISSION, "mission");
    expect(dod3_shader_precache_parse("off") == DOD3_PRECACHE_OFF, "off");
    expect(dod3_shader_precache_parse("0") == DOD3_PRECACHE_OFF, "0 is off");
    expect(dod3_shader_precache_parse("nope") == DOD3_PRECACHE_BOTH, "unknown stays both");
}

static void test_when(void)
{
    expect(dod3_shader_precache_waits_at_start(DOD3_PRECACHE_BOTH, NULL) == 1, "both waits at start");
    expect(dod3_shader_precache_waits_at_start(DOD3_PRECACHE_START, NULL) == 1, "start waits at start");
    expect(dod3_shader_precache_waits_at_start(DOD3_PRECACHE_MISSION, NULL) == 0, "mission does not wait at start");
    expect(dod3_shader_precache_waits_at_start(DOD3_PRECACHE_OFF, NULL) == 0, "off does not wait at start");
    expect(dod3_shader_precache_waits_at_start(DOD3_PRECACHE_BOTH, "0") == 0, "SHADER_WAIT=0 skips the start");
    expect(dod3_shader_precache_waits_at_start(DOD3_PRECACHE_OFF, "1") == 1, "SHADER_WAIT=1 waits at start");
    expect(dod3_shader_precache_waits_at_start(DOD3_PRECACHE_MISSION, "") == 0, "empty SHADER_WAIT is unset");

    expect(dod3_shader_precache_waits_at_mission(DOD3_PRECACHE_BOTH) == 1, "both waits at a mission");
    expect(dod3_shader_precache_waits_at_mission(DOD3_PRECACHE_MISSION) == 1, "mission waits at a mission");
    expect(dod3_shader_precache_waits_at_mission(DOD3_PRECACHE_START) == 0, "start does not wait at a mission");
    expect(dod3_shader_precache_waits_at_mission(DOD3_PRECACHE_OFF) == 0, "off does not wait at a mission");
}

static int idle_frames(Dod3PrecacheWatch* w, uint32_t level, int n)
{
    int waits = 0;
    for (int i = 0; i < n; i++) waits += dod3_shader_precache_watch(w, 0, level, 0);
    return waits;
}

static void test_gate(void)
{
    Dod3PrecacheWatch w;
    memset(&w, 0, sizeof w);
    expect(dod3_shader_precache_watch(&w, 4, 0x1000, 1) == 0, "packages pending: no wait");
    expect(dod3_shader_precache_watch(&w, 0, 0, 1) == 0, "no level yet");
    expect(dod3_shader_precache_watch(&w, 0, 0x1000, 1) == 0, "first idle look at a level");
    expect(dod3_shader_precache_watch(&w, 0, 0x1000, 0) == 0, "second look, nothing building yet");
    expect(dod3_shader_precache_watch(&w, 0, 0x1000, 1) == 1, "a shader still building: wait");
    expect(dod3_shader_precache_watch(&w, 0, 0x1000, 1) == 1, "the next frame waits too, while they build");
    expect(idle_frames(&w, 0x1000, 12) == 0, "idle frames do not wait");
    expect(dod3_shader_precache_watch(&w, 0, 0x1000, 1) == 0, "after eight idle frames a later shader does not wait");

    expect(dod3_shader_precache_watch(&w, 2, 0x1000, 1) == 0, "the next load starts");
    expect(dod3_shader_precache_watch(&w, 0, 0x2000, 1) == 0, "new level, first idle look");
    expect(dod3_shader_precache_watch(&w, 0, 0x2000, 1) == 1, "new level waits when shaders are building");
    expect(idle_frames(&w, 0x2000, 12) == 0, "the new level's idle frames do not wait");
    expect(dod3_shader_precache_watch(&w, 0, 0x2000, 1) == 0, "that mission does not wait again");

    expect(dod3_shader_precache_watch(&w, 1, 0x2000, 1) == 0, "a blip of packages");
    expect(dod3_shader_precache_watch(&w, 0, 0x2000, 1) == 0, "same level after the blip, first look");
    expect(dod3_shader_precache_watch(&w, 0, 0x2000, 1) == 0, "same level after the blip does not wait again");
}

int main(void)
{
    test_parse();
    test_when();
    test_gate();
    if (g_failed) {
        fprintf(stderr, "%d failed\n", g_failed);
        return 1;
    }
    printf("shader precache: ok\n");
    return 0;
}
