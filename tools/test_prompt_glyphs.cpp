/* The menu prompt keys (src/input/menu_mouse.h): a change of menu draws no
 * cursor for longer than the mouse's 200ms window, and that gap was the play
 * keys on the bar. Compile and run:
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

int main()
{
    const uint64_t window = 200000; /* the mouse's menu window, which this must outlast */
    const uint64_t hold = kDod3PromptGlyphHold;

    expect("cursor menu", dod3_menu_prompt_glyphs(true, false, false, 0), true);
    expect("controller settings", dod3_menu_prompt_glyphs(true, true, false, 0), false);
    expect("play", dod3_menu_prompt_glyphs(false, false, true, 0), false);
    expect("play wins over a cursor", dod3_menu_prompt_glyphs(true, false, true, 0), false);

    /* The reported flap: the cursor has been gone for just over the mouse's
     * window, play has not started, and the bar must stay on Enter / Esc. */
    expect("gap past the mouse window", dod3_menu_prompt_glyphs(false, false, false, window), true);
    expect("gap just inside the hold", dod3_menu_prompt_glyphs(false, false, false, hold - 1), true);
    expect("gap at the hold", dod3_menu_prompt_glyphs(false, false, false, hold), false);
    expect("never a menu", dod3_menu_prompt_glyphs(false, false, false, UINT64_MAX), false);

    /* A stale play-glyph flag from an earlier cursor does not end the hold.
     * The flag counts only while that cursor is still the menu's. */
    expect("stale play flag during a gap", dod3_menu_prompt_glyphs(false, true, false, window), true);
    expect("play ends a short gap", dod3_menu_prompt_glyphs(false, false, true, window), false);

    if (g_failed) {
        fprintf(stderr, "%d failed\n", g_failed);
        return 1;
    }
    printf("ok\n");
    return 0;
}
