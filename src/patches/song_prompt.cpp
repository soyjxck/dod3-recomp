/* The lane for branch D's final song (src/patches/song_prompt.h).
 *
 * A note is judged by func_0091D8F0: r3 the note, f2 the song's time, the
 * note's own time at +0x50. It is drawn by func_0091DBE0, which places it
 * from a start at +0x4C to that hit, with the song's time at +0x58, and
 * only while its picture is up (+0x64, +0x6C and +0x70). The judge takes
 * any of eight buttons, so the lane says when, and the line is that time.
 *
 * DOD3_SONG_PROMPTS=0 leaves it out. DOD3_SONG_PROMPTS_LOG=1 prints each
 * note as it joins the lane.
 */
#include "patches/song_prompt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mutex>
#if !defined(DOD3_SONG_PROMPT_TEST)
#include "cpu/eboot.h"
#include "cpu/ppu.h"
#endif

namespace {

struct Note {
    uint32_t ea;
    float hit;
    float start;
    float song_at;
    int has_start;
    int state;
};

const int kMax = 24;
Note s_notes[kMax];
int s_n;
float s_song;
std::mutex s_mu;

int prompt_log()
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("DOD3_SONG_PROMPTS_LOG");
        on = e && e[0] && atoi(e) != 0;
    }
    return on;
}

bool finite_time(float t)
{
    return t == t && t >= 0.0f && t < 100000.0f;
}

void touch_locked(uint32_t ea, float song, float hit, float start, int has_start, int state)
{
    if (song + 1.0f < s_song) {
        s_n = 0;
        s_song = song;
    } else if (song > s_song) {
        s_song = song;
    }
    int slot = -1;
    for (int i = 0; i < s_n; i++) {
        if (s_notes[i].ea == ea) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        if (s_n < kMax) slot = s_n++;
        else {
            slot = 0;
            for (int i = 1; i < s_n; i++)
                if (s_notes[i].hit > s_notes[slot].hit) slot = i;
        }
        s_notes[slot] = Note{};
        if (prompt_log()) fprintf(stderr, "[song] prompt: note %08X at %.3f\n", ea, hit);
    }
    Note& n = s_notes[slot];
    n.ea = ea;
    n.hit = hit;
    n.song_at = song;
    if (has_start) {
        n.start = start;
        n.has_start = 1;
    }
    if (state == 2) n.state = 2;
    else if (state == 1 && n.state != 2) n.state = 1;
}

}  // namespace

int dod3_song_prompts_wanted()
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("DOD3_SONG_PROMPTS");
        on = (!e || !e[0] || atoi(e) != 0) ? 1 : 0;
    }
    return on;
}

void dod3_song_prompt_touch(uint32_t ea, float song, float hit, float start, int has_start, int state)
{
    if (!ea || !dod3_song_prompts_wanted()) return;
    if (!finite_time(song) || !finite_time(hit) || hit < 0.05f) return;
    if (has_start && !finite_time(start)) has_start = 0;
    std::lock_guard<std::mutex> lk(s_mu);
    touch_locked(ea, song, hit, start, has_start, state);
}

int dod3_song_prompt_notes(Dod3SongPrompt* out, int max)
{
    if (!dod3_song_prompts_wanted()) return 0;
    std::lock_guard<std::mutex> lk(s_mu);
    int w = 0;
    for (int i = 0; i < s_n; i++) {
        const Note& n = s_notes[i];
        const bool past = s_song > n.hit + 0.28f;
        const bool stalled = s_song > n.song_at + 0.45f && s_song + 0.02f < n.hit;
        if (past || stalled) continue;
        s_notes[w++] = n;
    }
    s_n = w;
    Dod3SongPrompt got[kMax];
    int n = 0;
    for (int i = 0; i < s_n; i++) {
        const float travel = dod3_song_prompt_travel(s_song, s_notes[i].hit, s_notes[i].start, s_notes[i].has_start);
        if (!dod3_song_prompt_on_lane(travel)) continue;
        got[n].travel = travel;
        got[n].state = s_notes[i].state;
        n++;
    }
    for (int i = 1; i < n; i++) {
        const Dod3SongPrompt key = got[i];
        int j = i;
        while (j > 0 && got[j - 1].travel > key.travel) {
            got[j] = got[j - 1];
            j--;
        }
        got[j] = key;
    }
    if (max < 0) max = 0;
    const int copy = n < max ? n : max;
    if (out)
        for (int i = 0; i < copy; i++) out[i] = got[i];
    return n;
}

#ifdef DOD3_FN_SONG_PLACE
namespace {

float guest_float(uint32_t ea)
{
    const uint32_t w = vm_read32(ea);
    float f;
    memcpy(&f, &w, 4);
    return f;
}

/* The picture's update. Times are read first: the body writes the pose. */
void hook_song_place(ppu_context* ctx)
{
    const uint32_t note = (uint32_t)ctx->gpr[3];
    if (note && vm_read32(note + 0x64u) && vm_read32(note + 0x6Cu) && vm_read32(note + 0x70u)) {
        const float start = guest_float(note + 0x4Cu);
        const float hit = guest_float(note + 0x50u);
        const float song = guest_float(note + 0x58u);
        dod3_song_prompt_touch(note, song, hit, start, 1, -1);
    }
    DOD3_FN_SONG_PLACE(ctx);
    dod3_drain(ctx);
}

}  // namespace

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
#endif

void dod3_song_prompt_install()
{
#ifdef DOD3_FN_SONG_PLACE
    if (!dod3_song_prompts_wanted()) return;
    ppu_register_function(DOD3_A_SONG_PLACE, hook_song_place);
    fprintf(stderr, "[song] prompts: branch D's final song draws each note up to a line, on its time\n");
#endif
}
