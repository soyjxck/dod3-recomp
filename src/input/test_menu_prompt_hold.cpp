/* The menu prompt bar keeps Enter/Esc across a gap between menus.
 *
 * Switching Database pages (and the same between other menus) draws no cursor
 * for longer than the menu is counted as up, and the stick may still be
 * handed over through that gap. The bar was taking the gap for the play keys,
 * Space and E, then switching back. The lengths are kMenuGlyphHold and
 * kMenuGlyphPlay in menu_mouse.cpp.
 *
 *   g++ -std=c++17 -I src src/input/test_menu_prompt_hold.cpp -o test_menu_prompt_hold
 *   && ./test_menu_prompt_hold
 */
#include "input/menu_mouse.h"
#include <stdio.h>
#include <stdint.h>

static int fails;

static void expect(bool got, bool want, const char* what)
{
    if (got == want) return;
    fprintf(stderr, "fail: %s (got %d, want %d)\n", what, got, want);
    fails++;
}

static void expect_u(uint64_t got, uint64_t want, const char* what)
{
    if (got == want) return;
    fprintf(stderr, "fail: %s (got %llu, want %llu)\n", what, (unsigned long long)got, (unsigned long long)want);
    fails++;
}

int main()
{
    const uint64_t hold = 1500000;
    const uint64_t play_for = 1000000;
    uint64_t until = 0;
    uint64_t t = 1000000;

    expect(dod3_menu_prompt_menu_keys(false, false, 0, t, hold, play_for, &until), false, "no menu yet");
    expect_u(until, 0, "nothing held");

    expect(dod3_menu_prompt_menu_keys(true, false, 0, t, hold, play_for, &until), true, "a menu wants Enter/Esc");
    expect_u(until, t + hold, "held from that cursor");

    /* Longer than a menu counts as up (200ms), and the stick is already
     * handed over, but not for long enough to be play. */
    t += 500000;
    expect(dod3_menu_prompt_menu_keys(false, false, 500000, t, hold, play_for, &until), true,
           "the gap between menus");

    /* The stick kept, with no menu: the play keys. */
    expect(dod3_menu_prompt_menu_keys(false, false, play_for, t, hold, play_for, &until), false,
           "play has kept the stick");
    expect_u(until, 0, "the hold is dropped");

    expect(dod3_menu_prompt_menu_keys(true, false, 0, t, hold, play_for, &until), true, "a menu again");
    t += 100000;
    expect(dod3_menu_prompt_menu_keys(false, true, 0, t, hold, play_for, &until), false,
           "the controller settings page");

    expect(dod3_menu_prompt_menu_keys(true, false, 0, t, hold, play_for, &until), true, "back to a menu");
    t += hold;
    expect(dod3_menu_prompt_menu_keys(false, false, 0, t, hold, play_for, &until), false,
           "the gap outlasted the hold");

    /* A cursor in the gap starts the hold over. The stick's short run does not. */
    t += 1000;
    expect(dod3_menu_prompt_menu_keys(true, false, 0, t, hold, play_for, &until), true, "the next menu's cursor");
    uint64_t armed = until;
    t += hold - 1;
    expect(dod3_menu_prompt_menu_keys(false, false, 200000, t, hold, play_for, &until), true,
           "still inside the new hold");
    expect_u(until, armed, "the gap does not move the deadline");

    if (fails) {
        fprintf(stderr, "%d failed\n", fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
