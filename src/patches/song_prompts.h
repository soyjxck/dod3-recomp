/* Timing prompts for branch D's final song. src/patches/song_prompts.cpp. */
#pragma once
#include <stdint.h>

/* DOD3_SONG_PROMPTS=0 leaves them out. Unset shows them. */
bool dod3_song_prompts_enabled();

/* One visit of the note judge, before it changes the note. result is what
 * the judge returned: 0 still waiting, 1 late, 2 a hit, 4 no pad. The
 * countdown is the note's own, in the units it counts down by; hit is the
 * song time the note is late after. Any thread the judge runs on. */
void dod3_song_prompts_observe(uint32_t note, float song, float countdown, float hit, int result);

/* True while a prompt would be drawn. */
bool dod3_song_prompts_showing();

struct Dod3SongMark;
/* The marks for this frame, in window pixels. 0 when nothing is showing. */
int dod3_song_prompts_marks(float w, float h, Dod3SongMark* out, int cap);
