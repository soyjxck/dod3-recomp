/* The final song's lane: where a note sits, and which notes the lane keeps.
 * g++ -std=c++17 -Isrc -o tools/test_song_prompt tools/test_song_prompt.cpp src/patches/song_prompt.cpp
 * DOD3_SONG_PROMPTS=0 on a second run checks the lane stays off. */
#include "patches/song_prompt.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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

/* The hook is the judge this tree links. The patch's fcmpu and its branch
 * sit inside that function; the old place address is 0x48 bytes later. */
static void address_cases()
{
    const uint32_t landing = kSongJudgeBlt + kSongJudgeBltDisp;
    const uint32_t old_place = landing + 0x48u;
    expect(kSongPromptHook == 0x0091D8F0u, "the hook is func_0091D8F0");
    expect(kSongJudgeFcmpu == 0x0091DA38u, "the fcmpu the auto-play patch writes");
    expect(kSongJudgeBlt == kSongJudgeFcmpu + 4u, "the blt is the next instruction");
    expect(kSongJudgeBltDisp == 0x15Cu, "the blt's displacement");
    expect(landing == 0x0091DB98u, "the branch lands inside the judge");
    expect(kSongPromptHook < kSongJudgeFcmpu && kSongJudgeFcmpu < landing, "both instructions are inside the hooked function");
    expect(old_place == 0x0091DBE0u, "the old place address is 0x48 bytes past the landing");
    expect(kSongPromptHook != old_place, "the lane does not hook that address");
    expect(kSongNoteHit == 0x50u, "the hit is the judge's +0x50");
    expect(kSongNoteOwner == 0x54u, "the owner is the judge's +0x54");
    expect(kSongNoteSong == 0x58u, "the song time is the judge's +0x58");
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

/* The frame of the last note is still the song. The time after it, with
 * the judge quiet, takes the lane down. */
static void song_stopped()
{
    dod3_song_prompt_advance(0.016f);
    dod3_song_prompt_advance(kSongPromptSilence);
}

static void put_be_f(uint8_t* p, float f)
{
    uint32_t w;
    std::memcpy(&w, &f, 4);
    p[0] = (uint8_t)(w >> 24);
    p[1] = (uint8_t)(w >> 16);
    p[2] = (uint8_t)(w >> 8);
    p[3] = (uint8_t)w;
}

static void put_be_u(uint8_t* p, uint32_t w)
{
    p[0] = (uint8_t)(w >> 24);
    p[1] = (uint8_t)(w >> 16);
    p[2] = (uint8_t)(w >> 8);
    p[3] = (uint8_t)w;
}

static void field_cases()
{
    song_stopped();
    expect(dod3_song_prompt_notes(nullptr, 0) == 0, "the lane is clear before the field note");

    uint8_t note[0x80];
    std::memset(note, 0, sizeof note);
    put_be_f(note + 0x4C, 4.0f);
    put_be_f(note + 0x50, 10.0f);
    put_be_u(note + 0x54, 0xA0001000u);
    put_be_f(note + 0x58, 9.0f);
    put_be_u(note + 0x64, 1);
    put_be_u(note + 0x6C, 1);
    put_be_u(note + 0x70, 1);

    const Dod3SongNoteWords words = dod3_song_note_words(note, sizeof note);
    near(words.hit, 10.0f, "hit is the judge's +0x50");
    near(words.song, 9.0f, "song time is the judge's +0x58");
    expect(words.owner == 0xA0001000u, "owner is the judge's +0x54");
    expect(std::fabs(words.hit - 4.0f) > 1.0f, "the approach word is not the hit");

    dod3_song_prompt_from_note(0xD, note, sizeof note, -1);
    Dod3SongPrompt got[4];
    const int n = dod3_song_prompt_notes(got, 4);
    expect(n == 1, "the judged note is on the lane");
    if (n == 1) near(got[0].travel, dod3_song_prompt_travel(9.0f, 10.0f, 0, 0), "the lane uses the judge's hit and song time");
}

static int has_travel(const Dod3SongPrompt* got, int n, float travel)
{
    for (int i = 0; i < n; i++)
        if (std::fabs(got[i].travel - travel) <= 0.001f) return 1;
    return 0;
}

static void full_table_cases()
{
    song_stopped();
    /* Thirty notes in hit order, all on the lane. The later ones stay off
     * the twenty-four slots the sooner notes already fill. */
    const float song = 20.0f;
    for (int i = 0; i < 30; i++)
        dod3_song_prompt_touch(0x8000u + (uint32_t)i, song, 20.02f + i * 0.05f, 0, 0, -1);
    Dod3SongPrompt got[24];
    int n = dod3_song_prompt_notes(got, 24);
    expect(n == 24, "a full lane keeps twenty-four notes");
    if (n == 24) {
        near(got[0].travel, dod3_song_prompt_travel(song, 20.02f, 0, 0), "the soonest note stays");
        near(got[23].travel, dod3_song_prompt_travel(song, 20.02f + 23 * 0.05f, 0, 0), "the twenty-fourth soonest stays");
        expect(!has_travel(got, n, dod3_song_prompt_travel(song, 20.02f + 29 * 0.05f, 0, 0)),
               "a later note does not take a sooner note's place");
    }

    song_stopped();
    /* The song's 235 notes, touched in hit order at one moment. The notes
     * due around the song's time stay; the last touch does not replace them. */
    const float at = 50.0f;
    for (int i = 0; i < 235; i++)
        dod3_song_prompt_touch(0x10000u + (uint32_t)i, at, 0.5f + i * 0.5f, 0, 0, -1);
    n = dod3_song_prompt_notes(got, 24);
    expect(n == 5, "five notes are due in the song's window");
    expect(has_travel(got, n, dod3_song_prompt_travel(at, 50.0f, 0, 0)), "the note on the line stays");
    expect(has_travel(got, n, dod3_song_prompt_travel(at, 52.0f, 0, 0)), "the last due note stays");
    expect(!has_travel(got, n, dod3_song_prompt_travel(at, 0.5f + 234 * 0.5f, 0, 0)),
           "the last of the 235 does not replace a due note");
}

static void stop_cases()
{
    song_stopped();
    dod3_song_prompt_touch(0xE, 10, 10, 0, 0, -1);
    Dod3SongPrompt got[4];
    expect(dod3_song_prompt_notes(got, 4) == 1, "a note on the line is up");
    dod3_song_prompt_advance(0.016f);
    dod3_song_prompt_advance(0.2f);
    expect(dod3_song_prompt_notes(got, 4) == 1, "a short gap leaves the note up");
    dod3_song_prompt_touch(0xE, 10.05f, 10, 0, 0, 2);
    dod3_song_prompt_advance(0.016f);
    dod3_song_prompt_advance(0.2f);
    expect(dod3_song_prompt_notes(got, 4) == 1, "the judge still running keeps the lane");
    dod3_song_prompt_advance(kSongPromptSilence);
    expect(dod3_song_prompt_notes(nullptr, 0) == 0, "the lane is clear once the song stops");
}

int main()
{
    const char* off = std::getenv("DOD3_SONG_PROMPTS");
    if (off && off[0] == '0' && off[1] == '\0') {
        dod3_song_prompt_touch(0xA, 8, 10, 8, 1, -1);
        dod3_song_prompt_advance(1.0f);
        return dod3_song_prompt_notes(nullptr, 0) == 0 ? 0 : 1;
    }
    travel_cases();
    address_cases();
    lane_cases();
    field_cases();
    full_table_cases();
    stop_cases();
    if (g_fail) {
        std::fprintf(stderr, "%d failed\n", g_fail);
        return 1;
    }
    std::printf("song prompt: ok\n");
    return 0;
}
