/*
 * Timing prompts for the song of branch D's final mission.
 *
 * The note judge (func_0091D8F0, patches/song_autoplay.cpp) already decides
 * each note. A note carries its time at +0x50, a whole number of half-seconds
 * at +0x40 added to that time for the moment it is late, and a countdown at
 * +0x60 that runs down to 0 as the window opens. The countdown loses the
 * constant 30 times the time just passed, so 30 of it is a second until a
 * note is seen to move and the rate is taken from that. Any of the eight
 * buttons the judge asks about scores the note, so the prompt does not name
 * one of them: a ring comes down a lane onto the row of those buttons, and
 * it meets the row as the window opens.
 *
 * DOD3_SONG_PROMPTS=0 leaves the lane out. The judge's own window is not
 * changed, and nothing but this song is watched.
 */
#include "patches/song_prompts.h"
#include "patches/song_prompt_layout.h"

#include <chrono>
#include <cstring>
#include <mutex>
#include <stdlib.h>

namespace {

const int kSlots = 24;
const double kStale = 0.20; /* a note not judged for this long has left */

struct Slot {
    uint32_t id = 0;
    float countdown = 0;
    float song = 0;
    int result = 0;
    double seen = 0;     /* the last judge visit */
    double resolved = 0; /* when it became a hit or late */
    bool live = false;
};

std::mutex s_mu;
Slot s_slot[kSlots];
float s_rate = kSongPromptRate;

double clock_now()
{
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

int find_slot(uint32_t id)
{
    int free = -1;
    for (int i = 0; i < kSlots; i++) {
        if (s_slot[i].live && s_slot[i].id == id) return i;
        if (!s_slot[i].live && free < 0) free = i;
    }
    return free;
}

float seconds_of(const Slot& s, double now)
{
    if (s.result == 1 || s.result == 2) return (float)-(now - s.resolved);
    return dod3_song_prompt_seconds(s.countdown, s_rate);
}

}  // namespace

bool dod3_song_prompts_enabled()
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("DOD3_SONG_PROMPTS");
        on = (e && std::strcmp(e, "0") == 0) ? 0 : 1;
    }
    return on != 0;
}

void dod3_song_prompts_observe(uint32_t note, float song, float countdown, float hit, int result)
{
    (void)hit;
    if (!dod3_song_prompts_enabled() || !note || result == 4) return;
    if (!(countdown == countdown) || countdown < 0.0f || countdown > 240.0f) return;
    const double now = clock_now();
    std::lock_guard<std::mutex> lk(s_mu);
    for (Slot& s : s_slot)
        if (s.live && now - s.seen > kStale) s.live = false;
    int i = find_slot(note);
    if (i < 0) return;
    Slot& s = s_slot[i];
    if (s.live && s.id == note) s_rate = dod3_song_prompt_rate(s.countdown, s.song, countdown, song, s_rate);
    const bool was = s.live && s.id == note && (s.result == 1 || s.result == 2);
    s.id = note;
    s.countdown = countdown;
    s.song = song;
    s.result = result;
    s.seen = now;
    s.live = true;
    if ((result == 1 || result == 2) && !was) s.resolved = now;
    if (result == 0) s.resolved = 0;
}

bool dod3_song_prompts_showing()
{
    if (!dod3_song_prompts_enabled()) return false;
    const double now = clock_now();
    std::lock_guard<std::mutex> lk(s_mu);
    for (const Slot& s : s_slot) {
        if (!s.live || now - s.seen > kStale) continue;
        const float sec = seconds_of(s, now);
        if (sec <= kSongPromptLead && sec > -kSongPromptFade) return true;
    }
    return false;
}

int dod3_song_prompts_marks(float w, float h, Dod3SongMark* out, int cap)
{
    if (!out || cap < 1) return 0;
    Dod3SongPromptIn in[kSlots];
    int n = 0;
    const double now = clock_now();
    {
        std::lock_guard<std::mutex> lk(s_mu);
        for (Slot& s : s_slot) {
            if (!s.live) continue;
            if (now - s.seen > kStale) {
                s.live = false;
                continue;
            }
            in[n].seconds = seconds_of(s, now);
            in[n].result = s.result;
            n++;
        }
    }
    if (!n) return 0;
    return dod3_song_prompt_marks(in, n, w, h, out, cap);
}
