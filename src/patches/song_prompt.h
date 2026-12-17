/* Branch D's final song: each note on a lane, meeting a line on its time.
 * The picture the game draws for a note does not move with that time; the
 * lane does. src/patches/song_prompt.cpp. DOD3_SONG_PROMPTS=0 leaves it out.
 *
 * The lane watches the note judge, func_0091D8F0, the function this tree
 * links. kSongPromptHook is that function's entry. The 1.01 auto-play patch
 * writes fcmpu cr0, f2, f1 at kSongJudgeFcmpu and a blt of kSongJudgeBltDisp
 * at kSongJudgeBlt; the branch lands inside the same function. The hit, the
 * owner and the song time are the three words the judge reads.
 *
 * travel is 1 at the far end of the note's approach and 0 on the line.
 * With no approach of its own, the note crosses the lane in two seconds. */
#pragma once
#include <cstdint>

constexpr float kSongPromptLead = 2.0f;
constexpr float kSongPromptSpanMax = 6.0f;
/* No judged note for this long, and the song has stopped: the lane comes down. */
constexpr float kSongPromptSilence = 0.5f;

constexpr uint32_t kSongPromptHook = 0x0091D8F0u;
constexpr uint32_t kSongJudgeFcmpu = 0x0091DA38u;
constexpr uint32_t kSongJudgeBlt = 0x0091DA3Cu;
constexpr uint32_t kSongJudgeBltDisp = 0x15Cu;

constexpr uint32_t kSongNoteHit = 0x50u;
constexpr uint32_t kSongNoteOwner = 0x54u;
constexpr uint32_t kSongNoteSong = 0x58u;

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

/* The three words the judge reads, taken from a big-endian note image. */
struct Dod3SongNoteWords {
    float hit;
    float song;
    uint32_t owner;
};

void dod3_song_prompt_install();
int dod3_song_prompts_wanted();
/* The judge passes has_start 0. state < 0, or anything but 0, 1 and 2, leaves the mark as it was. */
void dod3_song_prompt_touch(uint32_t ea, float song, float hit, float start, int has_start, int state);
/* hit_bits and song_bits are those words as vm_read32 returns them. */
void dod3_song_prompt_from_words(uint32_t ea, uint32_t hit_bits, uint32_t owner, uint32_t song_bits, int state);
Dod3SongNoteWords dod3_song_note_words(const uint8_t* note, uint32_t bytes);
void dod3_song_prompt_from_note(uint32_t ea, const uint8_t* note, uint32_t bytes, int state);
/* Time since the overlay last looked, with no new note in between.
 * At kSongPromptSilence the lane, the marker and the Press label go. */
void dod3_song_prompt_advance(float seconds);
/* The notes on the lane now, soonest first. out may be null: the count only. */
int dod3_song_prompt_notes(Dod3SongPrompt* out, int max);
