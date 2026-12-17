/* Rhythm prompts for the song of branch D's final mission.
 *
 * The mission already asks for a press at each note's time (the judge in
 * patches/song_autoplay.cpp: note +0x50, the song's time in f2). What it
 * draws -- the rings -- is not that time, which is why the song is played
 * by ear. This keeps the times and the in-game layer draws them down a lane
 * to a line, so the press is where the note meets the line.
 *
 * Any of the eight buttons the judge accepts still counts: one lane, not
 * eight. DOD3_SONG_PROMPTS=0 leaves the mission as it is. Unset is on.
 * DOD3_SONG_PROMPTS_LEAD is how many seconds of notes the lane holds
 * (0.75 to 6; unset is 2.4). The list is read once from the note's owner
 * when it is a TArray of notes, or from notes packed in a row; until then
 * each note is recorded as the judge sees it (patches/song_chart.h).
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

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#if defined(__linux__) || defined(__APPLE__)
#include <sys/mman.h>
#endif
#endif

namespace {

std::mutex g_mu;
float g_times[256];
int g_count;
bool g_from_list;
bool g_logged;
int g_tries;
float g_song;
float g_lead = 2.4f;
uint64_t g_last_us;
std::atomic<uint64_t> g_seen_us{ 0 };   /* so the overlay can skip the lock until a note is judged */

int enabled_cached()
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("DOD3_SONG_PROMPTS");
        on = !(e && e[0] == '0');
    }
    return on;
}

float lead_seconds()
{
    const char* e = getenv("DOD3_SONG_PROMPTS_LEAD");
    if (!e || !*e) return 2.4f;
    char* end = nullptr;
    const float x = strtof(e, &end);
    if (end == e || x < 0.75f || x > 6.f) return 2.4f;
    return x;
}

size_t host_page()
{
    static size_t p;
    if (!p) {
#ifdef _WIN32
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        p = si.dwPageSize ? si.dwPageSize : 4096;
#else
        const long n = sysconf(_SC_PAGESIZE);
        p = n > 0 ? (size_t)n : 4096;
#endif
    }
    return p;
}

/* A read here must not be the first touch of a reserved page: on Windows
 * that commits it. Only pages the game has already committed are answered. */
int guest_span(uint32_t ea, uint32_t n)
{
    if (!n || !vm_base) return 0;
    if ((uint64_t)ea + n > 0xE0000000ull) return 0;
    const size_t page = host_page();
    uint32_t at = ea;
    const uint32_t end = ea + n;
    while (at < end) {
#ifdef _WIN32
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(vm_base + at, &mbi, sizeof mbi)) return 0;
        if (mbi.State != MEM_COMMIT) return 0;
        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
#else
#if defined(__linux__) || defined(__APPLE__)
        unsigned char vec = 0;
        void* host = (void*)((uintptr_t)(vm_base + at) & ~(uintptr_t)(page - 1));
        if (mincore(host, page, &vec) != 0 || (vec & 1) == 0) return 0;
#else
        if (at < 0x10000u) return 0;
#endif
#endif
        const uint32_t base = at & ~(uint32_t)(page - 1);
        const uint32_t next = base + (uint32_t)page;
        if (next <= at) return 0;
        at = next;
    }
    return 1;
}

uint32_t mem_r32(uint32_t ea, void*) { return vm_read32(ea); }

float mem_rf(uint32_t ea, void*)
{
    const uint32_t w = vm_read32(ea);
    float f;
    memcpy(&f, &w, 4);
    return f;
}

int mem_ok(uint32_t ea, uint32_t n, void*) { return guest_span(ea, n); }

}  // namespace

bool dod3_song_prompts_enabled()
{
    return enabled_cached() != 0;
}

void dod3_song_prompts_note(uint32_t note, float song)
{
    if (!enabled_cached()) return;
    if (!note || (note & 3u)) return;
    if (!(song == song) || song < -1.f || song > 1200.f) return;
    if (!guest_span(note + 0x50u, 4u)) return;
    const float nt = mem_rf(note + 0x50u, nullptr);
    if (!chart_time_ok(nt)) return;

    std::lock_guard<std::mutex> lk(g_mu);
    if (g_tries == 0) g_lead = lead_seconds();
    g_last_us = dod3_now_us();
    g_song = song;
    if (!g_from_list && g_tries < 180) {
        g_tries++;
        float found[256];
        const ChartMem mem{ mem_r32, mem_rf, mem_ok, nullptr };
        const uint32_t owner = guest_span(note + 0x54u, 4u) ? vm_read32(note + 0x54u) : 0;
        const int n = chart_discover(mem, note, nt, owner, found, 256);
        if (n >= 12 && n > g_count) {
            chart_replace(g_times, &g_count, 256, found, n);
            g_from_list = true;
        }
    }
    g_count = chart_remember(g_times, g_count, 256, nt);
    g_seen_us.store(g_last_us, std::memory_order_release);
    if (!g_logged && g_count >= 8) {
        g_logged = true;
        fprintf(stderr, "[song] prompts: %d notes, %.2f s to %.2f s%s\n", g_count, g_times[0], g_times[g_count - 1],
                g_from_list ? "" : " (as the song judges them)");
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
    float extra = (float)age / 1000000.f;
    if (extra > 0.20f) extra = 0.20f;
    out->lead = g_lead;
    out->count = chart_window(g_times, g_count, g_song + extra, g_lead, 0.12f, out->dt, 24, &out->next_dt);
    out->show = chart_should_show(out->count, out->next_dt, 8.f);
    return out->show != 0;
}
