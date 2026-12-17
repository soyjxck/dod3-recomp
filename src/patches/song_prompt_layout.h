/* Where branch D's final song draws its timing prompts (song_prompts.cpp).
 *
 * The note judge counts a press of any of eight buttons, so the prompt is one
 * lane: a ring travels down onto a row of those buttons, and it meets them
 * when the note's window opens. The row is the prompt atlas's face buttons
 * and the four shoulders. Nothing here touches the judge's window.
 */
#pragma once
#include <stddef.h>

struct Dod3SongPromptIn {
    float seconds; /* until the window opens; 0 is on the line; below 0 is how long ago it was judged */
    int result;    /* 0 still open, 1 late, 2 a hit */
};

enum { kSongMarkRing = 0, kSongMarkDisc = 1, kSongMarkLine = 2 };

struct Dod3SongMark {
    float x, y, r, alpha;
    int kind;
    int glyph; /* a disc: 0 circle, 1 cross, 2 triangle, 3 square, 4 L1, 5 R1, 6 L2, 7 R2 */
};

/* Countdown units a second of the song, until a note is seen to move. */
const float kSongPromptRate = 30.0f;
const float kSongPromptLead = 1.25f; /* seconds of the lane, from the top to the line */
const float kSongPromptFade = 0.35f;

inline float dod3_song_prompt_seconds(float countdown, float rate)
{
    if (!(countdown > 0.0f)) return 0.0f;
    if (!(rate > 1.0f)) rate = kSongPromptRate;
    return countdown / rate;
}

/* The next estimate of countdown units a second, from one note seen twice.
 * Unchanged when the gap is not a step of the song. */
inline float dod3_song_prompt_rate(float prev_cd, float prev_song, float cd, float song, float rate)
{
    if (!(rate > 1.0f)) rate = kSongPromptRate;
    const float dt = song - prev_song;
    const float drop = prev_cd - cd;
    if (!(dt > 0.001f && dt < 0.25f && drop > 0.0f)) return rate;
    float next = drop / dt;
    if (next < 5.0f) next = 5.0f;
    if (next > 120.0f) next = 120.0f;
    next = rate * 0.5f + next * 0.5f;
    return next;
}

/* The 16:9 picture inside the window, where the HUD sits. */
inline void dod3_song_prompt_content(float w, float h, float* x, float* y, float* cw, float* ch)
{
    float width = h * (16.0f / 9.0f);
    float height = h;
    float ox = 0.0f, oy = 0.0f;
    if (width > w) {
        width = w;
        height = w * (9.0f / 16.0f);
        oy = (h - height) * 0.5f;
    } else {
        ox = (w - width) * 0.5f;
    }
    *x = ox;
    *y = oy;
    *cw = width;
    *ch = height;
}

/* Marks for the notes, then the hit line and the eight buttons. Returns how
 * many were written. A note more than the lead ahead, or finished fading, is
 * left out. */
inline int dod3_song_prompt_marks(const Dod3SongPromptIn* in, int n, float w, float h, Dod3SongMark* out, int cap)
{
    if (!in || !out || n < 0 || cap < 1 || !(w > 0.0f) || !(h > 0.0f)) return 0;
    float ox, oy, cw, ch;
    dod3_song_prompt_content(w, h, &ox, &oy, &cw, &ch);
    const float x = ox + cw * 0.84f;
    const float hit_y = oy + ch * 0.78f;
    const float top_y = oy + ch * 0.30f;
    const float span = hit_y - top_y;
    int used = 0;
    bool any = false;
    for (int i = 0; i < n && used < cap; i++) {
        const float s = in[i].seconds;
        float alpha = 1.0f;
        float travel = 0.0f;
        if (s > kSongPromptLead) continue;
        if (s < 0.0f) {
            alpha = 1.0f - (-s) / kSongPromptFade;
            if (!(alpha > 0.0f)) continue;
            travel = 0.0f;
        } else {
            travel = s / kSongPromptLead;
        }
        Dod3SongMark& m = out[used++];
        m.x = x;
        m.y = hit_y - travel * span;
        m.r = ch * (0.026f + travel * 0.030f);
        m.alpha = alpha;
        m.kind = kSongMarkRing;
        m.glyph = in[i].result;
        any = true;
    }
    if (!any || used + 9 > cap) return used;
    Dod3SongMark& line = out[used++];
    line.x = x;
    line.y = hit_y;
    line.r = ch * 0.16f; /* the row of eight buttons */
    line.alpha = 1.0f;
    line.kind = kSongMarkLine;
    line.glyph = 0;
    const float br = ch * 0.018f;
    const float gap = br * 2.35f;
    const float row = x - gap * 3.5f;
    for (int g = 0; g < 8 && used < cap; g++) {
        Dod3SongMark& d = out[used++];
        d.x = row + gap * (float)g;
        d.y = hit_y;
        d.r = br;
        d.alpha = 1.0f;
        d.kind = kSongMarkDisc;
        d.glyph = g;
    }
    return used;
}
