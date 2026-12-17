/* Branch D's final song: each note on a lane, meeting a line on its time.
 * The picture the game draws for a note does not move with that time; the
 * lane does. src/patches/song_prompt.cpp. DOD3_SONG_PROMPTS=0 leaves it out.
 *
 * travel is 1 at the far end of the note's approach and 0 on the line.
 * With no approach of its own, the note crosses the lane in two seconds. */
#pragma once
#include <cstdint>

constexpr float kSongPromptLead = 2.0f;
constexpr float kSongPromptSpanMax = 6.0f;

inline float dod3_song_prompt_span(float hit, float start, int has_start)
{
    if (!has_start) return kSongPromptLead;
    const float s = hit - start;
    if (!(s > 0.05f) || s > kSongPromptSpanMax) return kSongPromptLead;
    return s;
}

inline float dod3_song_prompt_travel(float song, float hit, float start, int has_start)
{
    return (hit - song) / dod3_song_prompt_span(hit, start, has_start);
}

/* On the lane, including a short moment past the line so a hit can be seen. */
inline int dod3_song_prompt_on_lane(float travel)
{
    return travel <= 1.001f && travel >= -0.15f;
}

struct Dod3SongPrompt {
    float travel;
    int state; /* 0 still coming, 1 late, 2 a hit */
};

void dod3_song_prompt_install();
int dod3_song_prompts_wanted();
/* The judge (has_start 0) and the note's placement (has_start 1).
 * state < 0, or anything but 0, 1 and 2, leaves the mark as it was. */
void dod3_song_prompt_touch(uint32_t ea, float song, float hit, float start, int has_start, int state);
/* The notes on the lane now, soonest first. out may be null: the count only. */
int dod3_song_prompt_notes(Dod3SongPrompt* out, int max);
