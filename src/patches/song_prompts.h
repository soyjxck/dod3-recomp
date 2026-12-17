/* Prompts for branch D's final song (src/patches/song_prompts.cpp).
 *
 * The song's notes are judged by the same function auto-play wraps
 * (patches/song_autoplay.cpp). A note's time and the song's time are one
 * unit, and the press that lands is the one made as those two meet. These
 * prompts draw that moment. They do not move it, and they do not touch any
 * other fight.
 *
 * The lane is the port's own strip (the performance read-out's panel, the
 * button prompts' glyph when the player is not on the game's own art). Each
 * note travels from the right to a line; it is on the line when its time
 * has come, which is when a press counts. Any button the judge accepts
 * still counts: the glyph is a Cross, the press the player already uses
 * for one, or a plain disc when the game's own art is left as it is.
 */
#pragma once
#include <stdint.h>

constexpr float kSongPromptLeadSec = 1.5f;     /* how long a note is on the lane before its time */
constexpr float kSongPromptPastSec = 0.18f;    /* how long it stays once its time has passed */
constexpr float kSongPromptRateMinDt = 0.25f;  /* the song clock measured over this much wall time */
constexpr float kSongPromptRateMaxDt = 2.0f;   /* a longer gap is a pause, not a new tempo */
constexpr unsigned kSongPromptSlots = 64;
constexpr uint64_t kSongPromptStaleUs = 300000;   /* a note the judge has stopped asking about */
constexpr uint64_t kSongPromptFreshUs = 1000000;  /* the lane stays up through a rest this long */

constexpr float kSongLaneTop = 56.f;          /* below the performance read-out */
constexpr float kSongLaneH = 44.f;
constexpr float kSongLaneW = 520.f;
constexpr float kSongLaneLine = 56.f;         /* the hit line, in from the lane's left */
constexpr float kSongLanePad = 18.f;          /* a note at the far end sits this far in */
constexpr float kSongTrophyReserve = 430.f;   /* the trophy pop-up's reach in from the right */
constexpr float kSongLaneEdge = 16.f;

struct SongPromptMark {
    float place;   /* 0 on the line, 1 at the far end, below 0 once its time has passed */
    float alpha;
};

struct SongPromptClock {
    float base_song = 0, last_song = 0;
    double base_wall = 0, last_wall = 0;
    float per_sec = 1.f;
    bool have = false;
    bool rated = false;

    void sample(float song, double wall_sec);
    float lead() const;
    float past() const;
    float song_now() const { return last_song; }
};

inline void SongPromptClock::sample(float song, double wall)
{
    if (!(song == song) || !(wall == wall)) return;
    if (!have) {
        base_song = last_song = song;
        base_wall = last_wall = wall;
        have = true;
        return;
    }
    if (song + 0.05f < last_song) {   /* the song went back: a new clock */
        base_song = last_song = song;
        base_wall = last_wall = wall;
        rated = false;
        per_sec = 1.f;
        return;
    }
    if (song > last_song) last_song = song;
    if (wall > last_wall) last_wall = wall;
    const double dt = last_wall - base_wall;
    const float ds = last_song - base_song;
    if (dt > (double)kSongPromptRateMaxDt) {
        base_song = last_song;
        base_wall = last_wall;
        return;
    }
    if (dt >= (double)kSongPromptRateMinDt && ds > 0.f) {
        const float inst = ds / (float)dt;
        if (inst > 0.02f && inst < 30.f) {
            per_sec = rated ? per_sec * 0.7f + inst * 0.3f : inst;
            rated = true;
        }
        base_song = last_song;
        base_wall = last_wall;
    }
}

inline float SongPromptClock::lead() const
{
    float u = per_sec * kSongPromptLeadSec;
    if (!(u > 1e-3f)) u = 1e-3f;
    return u;
}

inline float SongPromptClock::past() const
{
    float u = per_sec * kSongPromptPastSec;
    if (!(u > 1e-4f)) u = 1e-4f;
    return u;
}

inline float song_prompt_place(float note_time, float song_time, float lead)
{
    if (!(lead > 0.f) || !(note_time == note_time) || !(song_time == song_time)) return 2.f;
    return (note_time - song_time) / lead;
}

inline bool song_prompt_visible(float place, float past, float lead)
{
    if (!(lead > 0.f) || !(place == place) || !(past >= 0.f)) return false;
    return place <= 1.f && place >= -(past / lead);
}

/* The lane in the window. Centred, and shifted left when a centred lane
 * would sit under the trophy pop-up. */
inline void song_prompt_lane_rect(float W, float H, float* x0, float* y0, float* x1, float* y1, float* line)
{
    const float s = H > 1.f ? H / 720.f : 1.f;
    const float reserve = kSongTrophyReserve * s;
    const float edge = kSongLaneEdge * s;
    float w = kSongLaneW * s;
    float left = (W - w) * 0.5f;
    const float limit = W - reserve;
    if (left + w > limit && limit - edge >= 200.f * s) {
        const float room = limit - edge;
        if (w > room) w = room;
        left = edge + (room - w) * 0.5f;
    }
    const float top = kSongLaneTop * s;
    *x0 = left;
    *y0 = top;
    *x1 = left + w;
    *y1 = top + kSongLaneH * s;
    *line = left + kSongLaneLine * s;
    const float max_line = *x1 - kSongLanePad * s - 40.f * s;
    if (*line > max_line) *line = max_line > *x0 ? max_line : *x0;
}

/* place 0 sits on the line, place 1 at the far end. */
inline float song_prompt_mark_x(float line, float right, float pad, float place)
{
    return line + place * ((right - pad) - line);
}

/* The notes the judge has asked about, and where they sit on the lane.
 * One thread: the patch locks around it. */
struct SongPromptBoard {
    struct Note {
        uint32_t ea;
        float time;
        uint64_t seen;
    };
    Note notes[kSongPromptSlots];
    int count = 0;
    SongPromptClock clock;
    uint64_t last_seen = 0;

    void observe(uint32_t ea, float time, float song, uint64_t wall_us);
    int marks(SongPromptMark* out, int max, uint64_t wall_us);
    bool fresh(uint64_t wall_us) const { return last_seen && wall_us >= last_seen && wall_us - last_seen < kSongPromptFreshUs; }

    void prune(uint64_t wall_us, float song);
    int furthest() const;
};

inline void SongPromptBoard::prune(uint64_t wall_us, float song)
{
    const float past = clock.past();
    int w = 0;
    for (int i = 0; i < count; i++) {
        const Note& n = notes[i];
        if (wall_us >= n.seen && wall_us - n.seen > kSongPromptStaleUs) continue;
        if (song > n.time + past) continue;
        notes[w++] = n;
    }
    count = w;
}

inline int SongPromptBoard::furthest() const
{
    int k = 0;
    for (int i = 1; i < count; i++)
        if (notes[i].time > notes[k].time) k = i;
    return k;
}

inline void SongPromptBoard::observe(uint32_t ea, float time, float song, uint64_t wall_us)
{
    if (!ea || !(time == time) || !(song == song)) return;
    clock.sample(song, (double)wall_us / 1e6);
    prune(wall_us, clock.song_now());
    int slot = -1;
    for (int i = 0; i < count; i++)
        if (notes[i].ea == ea) {
            slot = i;
            break;
        }
    if (slot < 0) {
        if (clock.song_now() > time + clock.past()) return;
        if (count < (int)kSongPromptSlots) {
            slot = count++;
        } else {
            const int k = furthest();
            if (!(time < notes[k].time)) return;
            slot = k;
        }
    }
    notes[slot] = Note{ ea, time, wall_us };
    last_seen = wall_us;
}

inline int SongPromptBoard::marks(SongPromptMark* out, int max, uint64_t wall_us)
{
    if (!out || max <= 0) return 0;
    prune(wall_us, clock.song_now());
    const float lead = clock.lead();
    const float past = clock.past();
    const float back = past / lead;
    int n = 0;
    for (int i = 0; i < count; i++) {
        const float p = song_prompt_place(notes[i].time, clock.song_now(), lead);
        if (!song_prompt_visible(p, past, lead)) continue;
        float a = p >= 0.f ? 1.f : (back > 0.f ? 1.f + p / back : 0.f);
        if (a < 0.f) a = 0.f;
        if (a > 1.f) a = 1.f;
        const SongPromptMark m{ p, a };
        if (n < max) {
            int j = n++;
            while (j > 0 && out[j - 1].place < m.place) {
                out[j] = out[j - 1];
                --j;
            }
            out[j] = m;
        } else if (m.place < out[0].place) {
            int j = 0;
            for (; j + 1 < max && out[j + 1].place > m.place; ++j) out[j] = out[j + 1];
            out[j] = m;
        }
    }
    return n;
}

/* DOD3_SONG_PROMPTS=0 hides them. Unset shows them. Any thread. */
bool dod3_song_prompts_enabled();
/* The judge asked about a note: its address, its time, the song's time. */
void dod3_song_prompt_observe(uint32_t note, float note_time, float song_time);
/* The lane has had a note in the last moment. The render thread. */
bool dod3_song_prompts_showing();
/* The notes on the lane now, furthest first. The render thread. */
int dod3_song_prompts_marks(SongPromptMark* out, int max);
