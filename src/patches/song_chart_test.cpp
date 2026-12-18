/* The final song's lane, without the game: a note list in either layout the
 * judge's memory can hold, and where each note sits on the way to the line.
 *   cl /nologo /EHsc /std:c++17 /Fe:song_chart_test.exe src/patches/song_chart_test.cpp
 */
#include "song_chart.h"
#include <stdio.h>
#include <string.h>
#include <map>

static int g_fails;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "fail %s:%d: %s\n", __FILE__, __LINE__, #cond);                                           \
            g_fails++;                                                                                                 \
        }                                                                                                              \
    } while (0)

struct Mem {
    std::map<uint32_t, uint32_t> w;
};

static uint32_t r32(uint32_t ea, void* user)
{
    auto* m = (Mem*)user;
    auto it = m->w.find(ea & ~3u);
    return it == m->w.end() ? 0u : it->second;
}

static float rf(uint32_t ea, void* user)
{
    const uint32_t b = r32(ea, user);
    float f;
    memcpy(&f, &b, 4);
    return f;
}

static int ok(uint32_t, uint32_t, void*) { return 1; }

static void w32(Mem& m, uint32_t ea, uint32_t v) { m.w[ea & ~3u] = v; }

static void wf(Mem& m, uint32_t ea, float f)
{
    uint32_t b;
    memcpy(&b, &f, 4);
    w32(m, ea, b);
}

static ChartMem view(Mem& m) { return ChartMem{ r32, rf, ok, &m }; }

static void test_approach_and_window()
{
    CHECK(chart_approach(0.f, 2.4f) == 0.f);
    CHECK(chart_approach(-0.1f, 2.4f) == 0.f);
    CHECK(chart_approach(2.4f, 2.4f) == 1.f);
    CHECK(chart_approach(5.f, 2.4f) == 1.f);
    CHECK(chart_approach(1.2f, 2.4f) > 0.49f && chart_approach(1.2f, 2.4f) < 0.51f);

    float times[] = { 10.f, 10.5f, 11.f, 30.f };
    float dt[8];
    float next = 99.f;
    const int n = chart_window(times, 4, 10.2f, 2.4f, 0.12f, dt, 8, &next);
    CHECK(n == 2);
    CHECK(dt[0] > 0.29f && dt[0] < 0.31f);
    CHECK(dt[1] > 0.79f && dt[1] < 0.81f);
    CHECK(next > 0.29f && next < 0.31f);
    CHECK(chart_should_show(n, next, 8.f) == 1);

    float dt2[8];
    float next2 = 99.f;
    /* 7.5 s out: the countdown is the prompt, the marker is not on the lane yet */
    const int n2 = chart_window(times, 4, 2.5f, 2.4f, 0.12f, dt2, 8, &next2);
    CHECK(n2 == 0);
    CHECK(next2 > 7.49f && next2 < 7.51f);
    CHECK(chart_should_show(n2, next2, 8.f) == 1);
    CHECK(chart_should_show(0, 20.f, 8.f) == 0);

    float on_line[1] = { 4.f };
    float dt3[4];
    float next3 = 99.f;
    CHECK(chart_window(on_line, 1, 4.f, 2.4f, 0.12f, dt3, 4, &next3) == 1);
    CHECK(dt3[0] == 0.f);
    CHECK(next3 == 0.f);
}

static void test_remember()
{
    float t[8];
    int n = 0;
    n = chart_remember(t, n, 8, 3.f);
    n = chart_remember(t, n, 8, 1.f);
    n = chart_remember(t, n, 8, 2.f);
    n = chart_remember(t, n, 8, 2.0001f);   /* the same note, judged again */
    CHECK(n == 3);
    CHECK(t[0] == 1.f && t[1] == 2.f && t[2] == 3.f);
}

static void test_pointer_list()
{
    Mem mem;
    const uint32_t data = 0x50000;
    const uint32_t owner = 0x40000;
    uint32_t notes[16];
    for (int i = 0; i < 16; i++) {
        notes[i] = 0x80000u + (uint32_t)i * 0x80u;
        wf(mem, notes[i] + 0x50u, 20.f + i * 0.25f);
        w32(mem, data + (uint32_t)i * 4u, notes[i]);
    }
    w32(mem, owner + 0x20u, data);
    w32(mem, owner + 0x24u, 16);
    w32(mem, owner + 0x28u, 16);
    float out[32];
    const int n = chart_discover(view(mem), notes[3], 20.f + 3 * 0.25f, owner, out, 32);
    CHECK(n == 16);
    CHECK(out[0] == 20.f);
    CHECK(out[3] > 20.74f && out[3] < 20.76f);
    CHECK(out[15] > 23.74f && out[15] < 23.76f);

    /* A list that does not hold this note is not the song. */
    Mem other;
    for (int i = 0; i < 16; i++) {
        const uint32_t p = 0x90000u + (uint32_t)i * 0x40u;
        wf(other, p + 0x50u, 5.f + i * 0.5f);
        w32(other, data + (uint32_t)i * 4u, p);
    }
    w32(other, owner + 0x20u, data);
    w32(other, owner + 0x24u, 16);
    w32(other, owner + 0x28u, 16);
    const uint32_t stranger = 0xA0000;
    wf(other, stranger + 0x50u, 5.f);
    float out2[32];
    CHECK(chart_discover(view(other), stranger, 5.f, owner, out2, 32) == 0);
}

static void test_stride()
{
    Mem mem;
    const uint32_t stride = 0x80;
    const uint32_t base = 0x60000;
    for (int i = 0; i < 10; i++) wf(mem, base + (uint32_t)i * stride + 0x50u, 40.f + i * 0.5f);
    const uint32_t note = base + 4u * stride;
    float out[32];
    const int n = chart_discover(view(mem), note, 42.f, 0, out, 32);
    CHECK(n == 10);
    CHECK(out[0] == 40.f);
    CHECK(out[4] == 42.f);
    CHECK(out[9] == 44.5f);
}

static void test_replace_keeps_order()
{
    float times[8];
    int count = 0;
    count = chart_remember(times, count, 8, 9.f);
    float found[] = { 3.f, 1.f, 2.f, 1.f };
    chart_replace(times, &count, 8, found, 4);
    CHECK(count == 3);
    CHECK(times[0] == 1.f && times[1] == 2.f && times[2] == 3.f);
}

int main()
{
    ChartMem inaccessible{};
    float t;
    CHECK(!chart_read_time(inaccessible, 0xFFFFFFFCu, &t));
    CHECK(!chart_try_pointers(inaccessible, 0x10000, 1.f, 0xFFFFFFFCu, &t, 1));
    CHECK(!chart_discover(inaccessible, 0xFFFFFFFCu, 1.f, 0, &t, 1));
    test_approach_and_window();
    test_remember();
    test_pointer_list();
    test_stride();
    test_replace_keeps_order();
    if (g_fails) {
        fprintf(stderr, "%d checks failed\n", g_fails);
        return 1;
    }
    printf("song chart: ok\n");
    return 0;
}
