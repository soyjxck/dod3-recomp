// Build with clang++ -std=c++17 song_chart_test.cpp
#include "song_chart.h"
#include <stdio.h>



static int g_fails;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "fail %s:%d: %s\n", __FILE__, __LINE__, #cond);                                           \
            g_fails++;                                                                                                 \
        }                                                                                                              \
    } while (0)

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

int main()
{
    CHECK(chart_fresh(220000, 100000));
    CHECK(!chart_fresh(220001, 100000));
    CHECK(chart_seconds(18000.f) == 600.f);
    CHECK(chart_seconds(2702.f) - chart_seconds(2642.f) == 2.f);
    test_approach_and_window();
    test_remember();
    if (g_fails) {
        fprintf(stderr, "%d checks failed\n", g_fails);
        return 1;
    }
    printf("song chart: ok\n");
    return 0;
}
