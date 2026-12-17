/* The final song's timing lane, without the game: where a note is drawn. */
#include "patches/song_prompt_layout.h"
#include <cstdio>
#include <cmath>

static int g_fails;

static void expect(bool ok, const char* what)
{
    if (ok) return;
    std::fprintf(stderr, "fail: %s\n", what);
    g_fails++;
}

static bool near(float a, float b)
{
    return std::fabs(a - b) < 0.05f;
}

static const Dod3SongMark* find_kind(const Dod3SongMark* m, int n, int kind, int which)
{
    for (int i = 0; i < n; i++) {
        if (m[i].kind != kind) continue;
        if (which == 0) return &m[i];
        which--;
    }
    return nullptr;
}

int main()
{
    expect(near(dod3_song_prompt_seconds(30.0f, 30.0f), 1.0f), "30 units at 30 a second is one second");
    expect(near(dod3_song_prompt_seconds(0.0f, 30.0f), 0.0f), "a countdown of 0 is the window");
    expect(near(dod3_song_prompt_seconds(15.0f, 30.0f), 0.5f), "half the countdown is half a second");
    expect(near(dod3_song_prompt_seconds(30.0f, 0.0f), 1.0f), "an unknown rate is 30 a second");

    const float learned = dod3_song_prompt_rate(30.0f, 1.0f, 15.0f, 1.5f, 30.0f);
    expect(near(learned, 30.0f), "a drop of 15 in half a second keeps the rate at 30");
    const float held = dod3_song_prompt_rate(10.0f, 1.0f, 12.0f, 1.1f, 30.0f);
    expect(near(held, 30.0f), "a countdown that grew is not a step of the song");

    Dod3SongPromptIn notes[3];
    notes[0].seconds = 0.0f;
    notes[0].result = 0;
    notes[1].seconds = 1.25f;
    notes[1].result = 0;
    notes[2].seconds = 0.625f;
    notes[2].result = 0;
    Dod3SongMark marks[16];
    const int n = dod3_song_prompt_marks(notes, 3, 1280.0f, 720.0f, marks, 16);
    const Dod3SongMark* on_line = find_kind(marks, n, kSongMarkRing, 0);
    const Dod3SongMark* at_top = find_kind(marks, n, kSongMarkRing, 1);
    const Dod3SongMark* mid = find_kind(marks, n, kSongMarkRing, 2);
    expect(on_line && at_top && mid, "three notes still in the lead are drawn");
    if (on_line && at_top && mid) {
        expect(near(on_line->x, 1280.0f * 0.84f), "the lane is on the right of the 16:9 picture");
        expect(near(on_line->y, 720.0f * 0.78f), "a note whose window is open sits on the line");
        expect(near(at_top->y, 720.0f * 0.30f), "a note a lead ahead sits at the top of the lane");
        expect(near(mid->y, (on_line->y + at_top->y) * 0.5f), "half the lead is halfway down the lane");
        expect(on_line->r < at_top->r, "the ring is smaller as it meets the buttons");
        expect(on_line->y > mid->y && mid->y > at_top->y, "closer notes are lower");
    }
    int discs = 0;
    const Dod3SongMark* line = nullptr;
    for (int i = 0; i < n; i++) {
        if (marks[i].kind == kSongMarkDisc) discs++;
        if (marks[i].kind == kSongMarkLine) line = &marks[i];
    }
    expect(discs == 8, "the row is the eight buttons the song takes");
    expect(line && line->r > 40.0f, "the line reaches across that row");

    notes[0].seconds = 2.0f;
    expect(dod3_song_prompt_marks(notes, 1, 1280.0f, 720.0f, marks, 16) == 0, "a note beyond the lead is not drawn yet");

    notes[0].seconds = -0.35f;
    notes[0].result = 2;
    expect(dod3_song_prompt_marks(notes, 1, 1280.0f, 720.0f, marks, 16) == 0, "a hit has faded after the fade");

    notes[0].seconds = -0.175f;
    const int fading = dod3_song_prompt_marks(notes, 1, 1280.0f, 720.0f, marks, 16);
    const Dod3SongMark* fade = find_kind(marks, fading, kSongMarkRing, 0);
    expect(fade && near(fade->alpha, 0.5f), "halfway through the fade the ring is half there");

    notes[0].seconds = 0.0f;
    notes[0].result = 0;
    const int wide = dod3_song_prompt_marks(notes, 1, 2560.0f, 1080.0f, marks, 16);
    const Dod3SongMark* wide_ring = find_kind(marks, wide, kSongMarkRing, 0);
    expect(wide_ring && near(wide_ring->x, 320.0f + 1920.0f * 0.84f), "a wider window keeps the lane in the 16:9 picture");
    expect(wide_ring && near(wide_ring->y, 1080.0f * 0.78f), "and on that picture's hit line");

    if (g_fails) {
        std::fprintf(stderr, "%d failed\n", g_fails);
        return 1;
    }
    std::printf("song prompt layout: ok\n");
    return 0;
}
