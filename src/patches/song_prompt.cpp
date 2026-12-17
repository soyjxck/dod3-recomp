/* The lane for branch D's final song (src/patches/song_prompt.h).
 *
 * A note is judged by func_0091D8F0, which this tree links: r3 the note,
 * f2 the song's time. The 1.01 auto-play patch's fcmpu cr0, f2, f1 is at
 * 0x0091DA38, and its blt +0x15C at 0x0091DA3C lands at 0x0091DB98, inside
 * that function. The lane hooks the function, and reads the hit at +0x50,
 * the owner at +0x54 and the song time at +0x58 — the words the judge uses.
 * The judge takes any of eight buttons, so the lane says when, and the line
 * is that time.
 *
 * DOD3_SONG_PROMPTS=0 leaves it out. DOD3_SONG_PROMPTS_LOG=1 prints each
 * note as it joins the lane.
 */
#include "patches/song_prompt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mutex>

static_assert(kSongPromptHook == 0x0091D8F0u, "the lane hooks the judge this tree links");
static_assert(kSongJudgeFcmpu == 0x0091DA38u, "the auto-play patch's fcmpu");
static_assert(kSongJudgeBlt == kSongJudgeFcmpu + 4u, "the blt follows the fcmpu");
static_assert(kSongJudgeBlt + kSongJudgeBltDisp == 0x0091DB98u, "the branch lands inside the judge");
static_assert(kSongJudgeBlt + kSongJudgeBltDisp + 0x48u == 0x0091DBE0u, "the old address is past that landing");
static_assert(kSongPromptHook != 0x0091DBE0u, "that address is not the hook");
static_assert(kSongNoteHit == 0x50u && kSongNoteOwner == 0x54u && kSongNoteSong == 0x58u, "the judge's note fields");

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
float s_quiet;
int s_heard;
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

bool shown(float hit, float start, int has_start)
{
    if (s_song > hit + 0.28f) return false;
    const float travel = dod3_song_prompt_travel(s_song, hit, start, has_start);
    return dod3_song_prompt_on_lane(travel) != 0;
}

bool keep_note(const Note& n)
{
    const bool stalled = s_song > n.song_at + 0.45f && s_song + 0.02f < n.hit;
    if (stalled) return false;
    return shown(n.hit, n.start, n.has_start);
}

void compact_locked()
{
    int w = 0;
    for (int i = 0; i < s_n; i++)
        if (keep_note(s_notes[i])) s_notes[w++] = s_notes[i];
    s_n = w;
}

void apply_note(Note& n, uint32_t ea, float song, float hit, float start, int has_start, int state)
{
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

void touch_locked(uint32_t ea, float song, float hit, float start, int has_start, int state)
{
    s_heard = 1;
    if (song + 1.0f < s_song) {
        s_n = 0;
        s_song = song;
    } else if (song > s_song) {
        s_song = song;
    }
    compact_locked();
    const int approach = has_start ? 1 : 0;
    int slot = -1;
    for (int i = 0; i < s_n; i++) {
        if (s_notes[i].ea == ea) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        if (!shown(hit, start, approach)) return;
        if (s_n < kMax) {
            slot = s_n++;
        } else {
            /* Full: a later hit must not take the place of a sooner one. */
            int latest = 0;
            for (int i = 1; i < s_n; i++)
                if (s_notes[i].hit > s_notes[latest].hit) latest = i;
            if (!(hit < s_notes[latest].hit)) return;
            slot = latest;
        }
        s_notes[slot] = Note{};
        if (prompt_log()) fprintf(stderr, "[song] prompt: note %08X at %.3f\n", ea, hit);
    }
    apply_note(s_notes[slot], ea, song, hit, start, approach, state);
    if (!keep_note(s_notes[slot])) {
        s_notes[slot] = s_notes[s_n - 1];
        s_n--;
    }
}

}  // namespace

static uint32_t be_word(const uint8_t* p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3];
}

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

void dod3_song_prompt_from_words(uint32_t ea, uint32_t hit_bits, uint32_t owner, uint32_t song_bits, int state)
{
    float hit, song;
    memcpy(&hit, &hit_bits, 4);
    memcpy(&song, &song_bits, 4);
    /* The judge follows the owner to the pad. With none, the note is still
     * the one it was called with, and the lane still says when. */
    if (owner == 0 && prompt_log())
        fprintf(stderr, "[song] prompt: note %08X judged with no owner\n", ea);
    dod3_song_prompt_touch(ea, song, hit, 0, 0, state);
}

Dod3SongNoteWords dod3_song_note_words(const uint8_t* note, uint32_t bytes)
{
    Dod3SongNoteWords w{};
    if (!note || bytes < kSongNoteSong + 4u) return w;
    const uint32_t hit_bits = be_word(note + kSongNoteHit);
    const uint32_t song_bits = be_word(note + kSongNoteSong);
    memcpy(&w.hit, &hit_bits, 4);
    memcpy(&w.song, &song_bits, 4);
    w.owner = be_word(note + kSongNoteOwner);
    return w;
}

void dod3_song_prompt_from_note(uint32_t ea, const uint8_t* note, uint32_t bytes, int state)
{
    if (!note || bytes < kSongNoteSong + 4u) return;
    dod3_song_prompt_from_words(ea, be_word(note + kSongNoteHit), be_word(note + kSongNoteOwner),
                                be_word(note + kSongNoteSong), state);
}

void dod3_song_prompt_advance(float seconds)
{
    if (!dod3_song_prompts_wanted()) return;
    if (!(seconds > 0.0f)) return;
    std::lock_guard<std::mutex> lk(s_mu);
    if (!s_n) {
        s_quiet = 0;
        s_heard = 0;
        return;
    }
    /* The frame that carried a note is the song still playing. */
    if (s_heard) {
        s_heard = 0;
        s_quiet = 0;
        return;
    }
    s_quiet += seconds;
    if (s_quiet >= kSongPromptSilence) {
        s_n = 0;
        s_quiet = 0;
    }
}

int dod3_song_prompt_notes(Dod3SongPrompt* out, int max)
{
    if (!dod3_song_prompts_wanted()) return 0;
    std::lock_guard<std::mutex> lk(s_mu);
    compact_locked();
    Dod3SongPrompt got[kMax];
    int n = 0;
    for (int i = 0; i < s_n; i++) {
        const float travel = dod3_song_prompt_travel(s_song, s_notes[i].hit, s_notes[i].start, s_notes[i].has_start);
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

void dod3_song_prompt_install()
{
    if (!dod3_song_prompts_wanted()) return;
    fprintf(stderr, "[song] prompts: branch D's final song draws each note up to a line, on its time\n");
}
