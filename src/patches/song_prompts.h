/* Rhythm prompts for branch D's final song: src/patches/song_prompts.cpp.
 * The lane is drawn by the in-game layer (src/ui/overlay.cpp). */
#pragma once
#include <stdint.h>

/* What the lane draws this frame. `dt[i]` is seconds until that note's hit,
 * soonest first. `next_dt` is the soonest press that is still on the line;
 * negative when the song has no press left. */
struct Dod3SongPromptView {
    int show;
    float lead;
    float next_dt;
    int count;
    float dt[24];
};

/* Unset is on. DOD3_SONG_PROMPTS=0 leaves the mission's own picture. */
bool dod3_song_prompts_enabled();

/* The note judge, on the guest's thread: `song_time` is f2. */
void dod3_song_prompts_note(uint32_t note, float song_time);

/* The overlay's thread. False when the lane stays down. */
bool dod3_song_prompts_view(Dod3SongPromptView* out);
