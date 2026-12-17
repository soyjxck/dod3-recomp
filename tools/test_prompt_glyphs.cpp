/* The menu prompt keys (src/input/menu_mouse.h): a change of menu draws no
 * cursor for longer than the mouse's 200ms window, and that gap was the play
 * keys on the bar. Each poll() is the glyph step inside dod3_menu_mouse_poll,
 * including the hold that step writes for the next poll. Compile and run:
 *   cl /nologo /EHsc /std:c++20 /I src tools/test_prompt_glyphs.cpp
 *   g++ -std=c++20 -I src tools/test_prompt_glyphs.cpp -o test_prompt_glyphs
 */
#include "input/menu_mouse.h"
#include <stdio.h>
#include <stdint.h>

static int g_failed;

static void expect(const char* name, bool got, bool want)
{
    if (got == want) return;
    fprintf(stderr, "FAIL %s: got %d want %d\n", name, (int)got, (int)want);
    g_failed++;
}

/* One pad poll's prompt decision, the call dod3_menu_mouse_poll makes. */
static bool poll(Dod3PromptGlyphHold* hold, uint64_t now, bool menu, bool play_glyphs, bool play, bool open)
{
    return dod3_menu_prompt_glyphs(menu, play_glyphs, play, open, now, hold);
}

int main()
{
    const uint64_t window = 200000; /* the mouse's menu window, which this must outlast */
    const uint64_t hold_us = kDod3PromptGlyphHold;

    {
        Dod3PromptGlyphHold hold;
        expect("cursor menu", poll(&hold, 0, true, false, false, false), true);
        expect("controller settings", poll(&hold, 0, true, true, false, false), false);
        expect("play", poll(&hold, 0, false, false, true, false), false);
        expect("play wins over a cursor", poll(&hold, 0, true, false, true, false), false);
    }

    /* The reported flap: the cursor has been gone for just over the mouse's
     * window, play has not started, and the bar must stay on Enter / Esc. */
    {
        Dod3PromptGlyphHold hold;
        expect("menu before the gap", poll(&hold, 0, true, false, false, false), true);
        expect("gap past the mouse window", poll(&hold, window, false, false, false, false), true);
        expect("gap just inside the hold", poll(&hold, hold_us - 1, false, false, false, false), true);
        expect("gap at the hold", poll(&hold, hold_us, false, false, false, false), false);
    }
    {
        Dod3PromptGlyphHold hold;
        expect("never a menu", poll(&hold, 0, false, false, false, false), false);
    }

    /* Returning to play ends the hold. The poll used to leave the timestamp
     * set, force the play keys on that one sample, then the next sample --
     * camera gone, gap still inside the hold -- turned the menu atlas back
     * on. The camera stops in a cutscene, on a loading screen, and whenever
     * SendOrder does not run for the mouse's window. */
    {
        Dod3PromptGlyphHold hold;
        expect("menu before play", poll(&hold, 0, true, false, false, false), true);
        expect("play ends the hold", poll(&hold, window, false, false, true, false), false);
        expect("play cleared the timestamp", !hold.menu && !hold.depart && !hold.controller, true);
        expect("camera gone during play", poll(&hold, window + window, false, false, false, false), false);
        expect("stale flag after play", poll(&hold, window + window + 1, false, true, false, false), false);
    }

    /* The controller settings page refreshes the departure time. After it
     * has been open past the hold, the next options page has not drawn its
     * cursor yet: the bar stays Enter / Esc, and does not flash Space / E. */
    {
        Dod3PromptGlyphHold hold;
        const uint64_t stayed = hold_us + window;
        expect("menu before controller settings", poll(&hold, 0, true, false, false, false), true);
        expect("controller cursor", poll(&hold, window, true, true, false, false), false);
        expect("controller still up past the hold", poll(&hold, stayed, true, true, false, false), false);
        expect("departure was refreshed", hold.depart_at == stayed, true);
        expect("leaving controller settings", poll(&hold, stayed + window, false, true, false, false), true);
    }

    /* A stale play-glyph flag must not keep Enter / Esc when the previous
     * menu is still inside the hold. The play keys last through that gap,
     * past the 200ms window. */
    {
        Dod3PromptGlyphHold hold;
        expect("earlier menu", poll(&hold, 0, true, false, false, false), true);
        expect("controller cursor inside the window", poll(&hold, 50000, true, true, false, false), false);
        expect("controller gap past 200ms", poll(&hold, window + 50000, false, true, false, false), false);
        expect("controller gap inside the earlier hold", poll(&hold, hold_us - 1, false, true, false, false), false);
    }

    /* The pause screen being open keeps the menu keys. The root and the
     * combo and item pages draw no cursor; once the last cursor menu is a
     * hold behind, the bar must not drop to Space / E while the page is up. */
    {
        Dod3PromptGlyphHold hold;
        const uint64_t later = hold_us + window;
        expect("pause submenu", poll(&hold, 0, true, false, false, false), true);
        expect("pause root still open", poll(&hold, later, false, false, false, true), true);
        expect("pause combos still open", poll(&hold, later + window, false, false, false, true), true);
        expect("pause items still open", poll(&hold, later + 2 * window, false, false, false, true), true);
    }
    {
        Dod3PromptGlyphHold hold;
        expect("controller before pause", poll(&hold, 0, true, true, false, false), false);
        expect("pause root after controller", poll(&hold, hold_us + window, false, true, false, true), true);
    }

    if (g_failed) {
        fprintf(stderr, "%d failed\n", g_failed);
        return 1;
    }
    printf("ok\n");
    return 0;
}
