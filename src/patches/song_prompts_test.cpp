/* The final song's prompt lane, without the game.
 *
 *   c++ -std=c++17 -o song_prompts_test src/patches/song_prompts_test.cpp
 *   song_prompts_test
 *
 * A note is on the line when its time and the song's time are the same
 * moment the judge calls a press on time. The test checks that, the clock
 * that turns the song's own unit into a second and a half of travel, and
 * that the lane stays clear of the trophy pop-up.
 */
#include "song_prompts.h"
#include <stdio.h>
#include <string.h>

static int g_fails;

static void expect(bool ok, const char* what)
{
    if (ok) return;
    fprintf(stderr, "fail: %s\n", what);
    g_fails++;
}

static void near(float got, float want, float eps, const char* what)
{
    const float d = got - want;
    expect(d <= eps && d >= -eps, what);
}

static void feed_seconds(SongPromptClock* c, double seconds, float units_per_sec)
{
    const int n = (int)(seconds * 60.0);
    for (int i = 1; i <= n; i++) {
        const double wall = (double)i / 60.0;
        c->sample((float)(wall * (double)units_per_sec), wall);
    }
}

int main()
{
    expect(song_prompt_place(4.f, 4.f, 1.5f) == 0.f, "a note is on the line when its time has come");
    near(song_prompt_place(5.5f, 4.f, 1.5f), 1.f, 1e-5f, "a note a lead ahead is at the far end");
    near(song_prompt_place(4.75f, 4.f, 1.5f), 0.5f, 1e-5f, "a note halfway through the lead is halfway along");
    expect(!song_prompt_visible(song_prompt_place(6.f, 4.f, 1.5f), 0.18f, 1.5f), "a note past the lead is not drawn");
    expect(song_prompt_visible(0.f, 0.18f, 1.5f), "the line itself is drawn");
    expect(song_prompt_visible(-0.10f, 0.18f, 1.5f), "a note just past its time is still drawn");
    expect(!song_prompt_visible(-0.20f, 0.18f, 1.5f), "a note well past its time is gone");
    expect(!song_prompt_visible(0.f, 0.18f, 0.f), "no lead draws nothing");

    SongPromptClock sec;
    feed_seconds(&sec, 1.0, 1.f);
    expect(sec.rated, "a second of song time rates the clock");
    near(sec.per_sec, 1.f, 0.05f, "one song unit a second stays one");
    near(sec.lead(), 1.5f, 0.08f, "the lead is a second and a half");

    SongPromptClock beats;
    feed_seconds(&beats, 1.0, 2.f);
    near(beats.per_sec, 2.f, 0.1f, "two units a second is kept");
    near(beats.lead(), 3.f, 0.15f, "the same second and a half is three of those units");

    SongPromptClock paused = sec;
    const float held = paused.per_sec;
    paused.sample(paused.song_now(), paused.last_wall + 5.0);
    near(paused.per_sec, held, 1e-6f, "a pause does not become a new tempo");

    SongPromptClock rewound = sec;
    rewound.sample(0.f, rewound.last_wall + 0.1);
    expect(!rewound.rated, "the song going back starts the clock again");

    float x0, y0, x1, y1, line;
    song_prompt_lane_rect(1280.f, 720.f, &x0, &y0, &x1, &y1, &line);
    expect(y0 >= 50.f, "the lane sits below the performance read-out");
    expect(line > x0 && line < x1, "the hit line is inside the lane");
    expect(x1 < 1280.f - kSongTrophyReserve, "the lane stays clear of the trophy pop-up");
    near(song_prompt_mark_x(line, x1, kSongLanePad, 0.f), line, 1e-4f, "place 0 is the line");
    near(song_prompt_mark_x(line, x1, kSongLanePad, 1.f), x1 - kSongLanePad, 1e-3f, "place 1 is the far end");
    expect(song_prompt_mark_x(line, x1, kSongLanePad, -0.1f) < line, "a late note has passed the line");

    song_prompt_lane_rect(2560.f, 720.f, &x0, &y0, &x1, &y1, &line);
    near((x0 + x1) * 0.5f, 1280.f, 1.f, "a wide window keeps the lane in the middle");
    expect(x1 < 2560.f - kSongTrophyReserve, "a wide window still clears the trophy pop-up");

    SongPromptBoard board;
    const uint64_t t0 = 1000000;
    board.observe(1, 11.f, 10.f, t0);
    board.observe(2, 11.5f, 10.f, t0);
    /* a third of a second of the song, one unit a second, so the clock can rate.
     * The judge keeps asking about every note it has not finished with. */
    for (int i = 1; i <= 20; i++) {
        const float song_i = 10.f + (float)i / 60.f;
        const uint64_t wall_i = t0 + (uint64_t)i * 16667;
        board.observe(1, 11.f, song_i, wall_i);
        board.observe(2, 11.5f, song_i, wall_i);
    }
    SongPromptMark marks[8];
    const uint64_t t1 = t0 + 20 * 16667;
    const int n = board.marks(marks, 8, t1);
    expect(n == 2, "both notes are on the lane");
    expect(marks[0].place > marks[1].place, "the later note is drawn first");
    const float song = 10.f + 20.f / 60.f;
    near(marks[1].place, song_prompt_place(11.f, song, board.clock.lead()), 1e-4f, "the sooner note sits on its time");
    expect(marks[1].place > 0.f, "a note whose time has not come is still short of the line");

    board.observe(1, 11.f, 11.f, t1 + 20000);
    const int on_line = board.marks(marks, 8, t1 + 20000);
    expect(on_line >= 1, "the note is still drawn as its time comes");
    bool found = false;
    for (int i = 0; i < on_line; i++)
        if (marks[i].place > -0.02f && marks[i].place < 0.02f) found = true;
    expect(found, "its time and the song's time meeting puts it on the line");

    SongPromptBoard many;
    for (int i = 0; i < 80; i++) many.observe((uint32_t)(i + 1), 20.f + (float)i, 10.f, t0);
    expect(many.count == (int)kSongPromptSlots, "the lane keeps a bounded list");
    float soonest = many.notes[0].time;
    for (int i = 1; i < many.count; i++)
        if (many.notes[i].time < soonest) soonest = many.notes[i].time;
    expect(soonest == 20.f, "a full list keeps the note that comes first");

    many.observe(3, 20.f + 2.f, 10.f, t0 + kSongPromptStaleUs + 1);
    bool stale = true;
    for (int i = 0; i < many.count; i++)
        if (many.notes[i].ea != 3 && many.notes[i].seen == t0) stale = false;
    expect(stale, "a note the judge has stopped asking about leaves the lane");

    if (g_fails) {
        fprintf(stderr, "song prompts: %d failed\n", g_fails);
        return 1;
    }
    printf("song prompts: ok\n");
    return 0;
}
