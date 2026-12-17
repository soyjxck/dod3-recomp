/* The final song's lane: where a note sits, and which notes the lane keeps.
 * g++ -std=c++17 -DDOD3_SONG_PROMPT_TEST -Isrc -o tools/test_song_prompt tools/test_song_prompt.cpp src/patches/song_prompt.cpp
 * DOD3_SONG_PROMPTS=0 on a second run checks the lane stays off. */
#include "patches/song_prompt.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

static int g_fail;

static void expect(int cond, const char* what)
{
    if (cond) return;
    std::fprintf(stderr, "fail: %s\n", what);
    g_fail++;
}

static void near(float got, float want, const char* what)
{
    if (std::fabs(got - want) <= 0.001f) return;
    std::fprintf(stderr, "fail: %s got %.4f want %.4f\n", what, got, want);
    g_fail++;
}

static void travel_cases()
{
    near(dod3_song_prompt_travel(10, 10, 8, 1), 0, "on the line");
    near(dod3_song_prompt_travel(8, 10, 8, 1), 1, "at the start of the approach");
    near(dod3_song_prompt_travel(9, 10, 8, 1), 0.5f, "halfway along a two second approach");
    near(dod3_song_prompt_travel(8, 10, 0, 0), 1, "two seconds out, with no approach of its own");
    near(dod3_song_prompt_travel(9, 10, 0, 0), 0.5f, "one second out, with no approach of its own");
    near(dod3_song_prompt_travel(9, 10, 10, 1), 0.5f, "a start after the hit uses the two second lead");
    near(dod3_song_prompt_travel(9, 10, 0, 1), 0.5f, "an approach longer than six seconds uses the two second lead");
    expect(dod3_song_prompt_on_lane(0), "the line is on the lane");
    expect(dod3_song_prompt_on_lane(1), "the far end is on the lane");
    expect(dod3_song_prompt_on_lane(-0.1f), "a moment past the line stays");
    expect(!dod3_song_prompt_on_lane(1.2f), "beyond the far end is not drawn");
    expect(!dod3_song_prompt_on_lane(-0.5f), "long past the line is not drawn");
}

static void lane_cases()
{
    /* B is sooner than A. The lane lists the sooner one first. */
    dod3_song_prompt_touch(0xA, 8.5f, 10, 8, 1, -1);
    dod3_song_prompt_touch(0xB, 8.5f, 9, 8, 1, -1);
    Dod3SongPrompt got[4];
    int n = dod3_song_prompt_notes(got, 4);
    expect(n == 2, "two notes on the lane");
    if (n == 2) {
        near(got[0].travel, 0.5f, "the sooner note");
        near(got[1].travel, 0.75f, "the later note");
        expect(got[0].state == 0 && got[1].state == 0, "neither has been judged");
    }
    dod3_song_prompt_touch(0xB, 9, 9, 8, 1, 2);
    dod3_song_prompt_touch(0xB, 9.05f, 9, 8, 1, 0);
    n = dod3_song_prompt_notes(got, 4);
    int hit = 0;
    for (int i = 0; i < n; i++)
        if (std::fabs(got[i].travel - dod3_song_prompt_travel(9.05f, 9, 8, 1)) < 0.02f) hit = got[i].state;
    expect(hit == 2, "a later empty judgement does not clear a hit");

    /* The song starts again: the old notes go. */
    dod3_song_prompt_touch(0xC, 1, 2, 0, 1, -1);
    n = dod3_song_prompt_notes(got, 4);
    expect(n == 1, "a restart keeps only the new note");
    if (n == 1) near(got[0].travel, dod3_song_prompt_travel(1, 2, 0, 1), "the new note");
}

int main()
{
    const char* off = std::getenv("DOD3_SONG_PROMPTS");
    if (off && off[0] == '0' && off[1] == '\0') {
        dod3_song_prompt_touch(0xA, 8, 10, 8, 1, -1);
        return dod3_song_prompt_notes(nullptr, 0) == 0 ? 0 : 1;
    }
    travel_cases();
    lane_cases();
    if (g_fail) {
        std::fprintf(stderr, "%d failed\n", g_fail);
        return 1;
    }
    std::printf("song prompt: ok\n");
    return 0;
}
