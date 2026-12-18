/* Rhythm prompts for the song of branch D's final mission.
 *
 * The mission already asks for a press at each note's time (the judge in
 * patches/song_autoplay.cpp: note +0x50, the song's time in f2). What it
 * draws -- the rings -- is not that time, which is why the song is played
 * by ear. This keeps the times and the in-game layer draws them down a lane
 * to a line, so the press is where the note meets the line.
 *
 * Any of the eight buttons the judge accepts still counts: one lane, not
 * eight. DOD3_SONG_PROMPTS=1 enables the lane.
 * DOD3_SONG_PROMPTS_LEAD is how many seconds of notes the lane holds
 * (0.75 to 6; unset is 2.4). The judge supplies the active notes.
 * No search through neighbouring objects is needed.
 *
 * The lane hides within a second and a half of the judge going quiet, so it
 * is not on screen for the rest of the game. It does not press anything.
 */
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "cpu/ppu.h"
#include "patches/song_chart.h"
#include "patches/song_prompts.h"
#include "util.h"
#include <atomic>
#include <mutex>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ppu_vm_page.h"

namespace {

std::mutex g_mu;
float g_times[256];
int g_count;
bool g_logged;
float g_song;
float g_lead = 2.4f;
uint64_t g_last_us;
std::atomic<uint64_t> g_seen_us{ 0 };   /* so the overlay can skip the lock until a note is judged */

int enabled_cached()
{
    static const bool on = [] {
        const char* e = getenv("DOD3_SONG_PROMPTS");
        return e && strcmp(e, "1") == 0;
    }();
    return on;
}

float lead_seconds()
{
    const char* e = getenv("DOD3_SONG_PROMPTS_LEAD");
    if (!e || !*e) return 2.4f;
    char* end = nullptr;
    const float x = strtof(e, &end);
    if (end == e || !(x >= 0.75f && x <= 6.f)) return 2.4f;
    return x;
}

// Only inspect guest pages the runtime allows the inline reader to access.
int guest_span(uint32_t ea, uint32_t n)
{
    if (!vm_base || !n || ea < 0x10000u || (uint64_t)ea + n > 0xE0000000ull) return 0;
    for (uint32_t p = ea >> 16; p <= (ea + n - 1) >> 16; ++p)
        if (!(__atomic_load_n(&g_ppu_vm_page[p], __ATOMIC_RELAXED) & PPU_VM_PAGE_RD)) return 0;
    return 1;
}

float mem_rf(uint32_t ea)
{
    const uint32_t w = vm_read32(ea);
    float f;
    memcpy(&f, &w, 4);
    return f;
}

}  // namespace

bool dod3_song_prompts_enabled()
{
    return enabled_cached() != 0;
}

void dod3_song_prompts_note(uint32_t note, float song)
{
    if (!enabled_cached()) return;
    if ((note & 3u) || !guest_span(note, 0x54u)) return;
    const float nt = chart_seconds(mem_rf(note + 0x50u));
    song = chart_seconds(song);
    if (!(nt >= 0.f && nt < 900.f && song >= -1.f && song < 900.f)) return;

    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_last_us) g_lead = lead_seconds();
    if (song < g_song - 1.f) {
        g_count = 0;
        g_logged = false;
    }
    g_last_us = dod3_now_us();
    g_song = song;
    g_count = chart_remember(g_times, g_count, 256, nt);
    g_seen_us.store(g_last_us, std::memory_order_release);
    if (!g_logged && g_count >= 8) {
        g_logged = true;
        fprintf(stderr, "[song] prompts: %d notes, %.2f s to %.2f s\n", g_count, g_times[0], g_times[g_count - 1]);
    }
}

bool dod3_song_prompts_view(Dod3SongPromptView* out)
{
    *out = Dod3SongPromptView{};
    out->next_dt = -1.f;
    if (!enabled_cached()) return false;
    const uint64_t now = dod3_now_us();
    const uint64_t seen = g_seen_us.load(std::memory_order_acquire);
    if (!seen || now - seen > 1500000ull) return false;
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_last_us || g_count <= 0) return false;
    const uint64_t age = now - g_last_us;
    if (age > 1500000ull) return false;
    out->lead = g_lead;
    out->count = chart_window(g_times, g_count, g_song, g_lead, 0.12f, out->dt, 24, &out->next_dt);
    out->show = chart_should_show(out->count, out->next_dt, 8.f);
    return out->show != 0;
}
