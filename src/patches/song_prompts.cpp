/* The final song's prompts (patches/song_prompts.h): what the note judge
 * reports, kept for the lane the in-game layer draws. Nothing here decides
 * a press. DOD3_SONG_PROMPTS=0 leaves the lane off; the judge is still
 * wrapped, and with the option off the wrap only calls the game's own
 * judge (patches/song_autoplay.cpp). */
#include "patches/song_prompts.h"
#include "util.h"
#include <atomic>
#include <mutex>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

std::mutex s_mu;
SongPromptBoard s_board;
std::atomic<uint64_t> s_next{ 0 };
std::atomic<int> s_on{ 1 };

void poll()
{
    const uint64_t t = dod3_now_us();
    if (t < s_next.load(std::memory_order_relaxed)) return;
    s_next.store(t + 200000, std::memory_order_relaxed);
    const char* e = getenv("DOD3_SONG_PROMPTS");
    s_on.store(!e || strcmp(e, "0") != 0 ? 1 : 0, std::memory_order_relaxed);
}

}  // namespace

bool dod3_song_prompts_enabled()
{
    poll();
    return s_on.load(std::memory_order_relaxed) != 0;
}

void dod3_song_prompt_observe(uint32_t note, float note_time, float song_time)
{
    if (!dod3_song_prompts_enabled()) return;
    std::lock_guard<std::mutex> lk(s_mu);
    s_board.observe(note, note_time, song_time, dod3_now_us());
    static int said;
    if (!said && s_board.last_seen) {
        said = 1;
        fprintf(stderr, "[song] prompts: a note of branch D's final song is on its way to the line\n");
    }
}

bool dod3_song_prompts_showing()
{
    if (!dod3_song_prompts_enabled()) return false;
    std::lock_guard<std::mutex> lk(s_mu);
    return s_board.fresh(dod3_now_us());
}

int dod3_song_prompts_marks(SongPromptMark* out, int max)
{
    if (!dod3_song_prompts_enabled()) return 0;
    std::lock_guard<std::mutex> lk(s_mu);
    return s_board.marks(out, max, dod3_now_us());
}
