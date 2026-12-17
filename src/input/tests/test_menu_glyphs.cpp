/* The prompt bar's menu keys across a menu transition
 * (dod3_menu_prompt_glyphs, src/input/menu_mouse.h).
 *
 * A menu counts as up for 200 ms after its cursor. The prompt poll looks
 * every 250 ms. A transition that draws no cursor for longer than that was
 * sampled as the play keys (Space, E) and then the menu keys again, and the
 * log flipped between "keyboard" and "keyboard (menu)".
 *
 *   clang++ -std=c++20 -o test_menu_glyphs src/input/tests/test_menu_glyphs.cpp && ./test_menu_glyphs
 */
#include "../menu_mouse.h"
#include <assert.h>
#include <stdio.h>

struct State {
    uint64_t hold = 0;
};

bool step(State& s, uint64_t now, bool cursor, bool play_glyphs, bool play, bool rest)
{
    return dod3_menu_prompt_glyphs(cursor, play_glyphs, play, rest, now, &s.hold);
}

/* The rule the prompt bar used to follow: menu keys only while a cursor
 * that is not the play-key page was drawn lately. */
bool old_rule(bool cursor, bool play_glyphs) { return cursor && !play_glyphs; }

int main()
{
    /* Database, and the other menu-to-menu gaps: the cursor is gone for
     * longer than a menu counts as up, and the prompt poll samples the gap.
     * The bar stays on the menu keys, so the set never changes. */
    {
        State s;
        const uint64_t samples[] = { 0, 250000, 500000, 750000 };
        bool prev = false;
        bool have = false;
        for (uint64_t t : samples) {
            /* last cursor at t=0, the next at 700 ms: up for the first 200 ms only */
            const bool cursor = t < 200000 || t >= 700000;
            const bool g = step(s, t, cursor, false, false, false);
            if (t == 250000 || t == 500000) assert(!old_rule(cursor, false));
            assert(g);
            if (have) assert(g == prev);
            prev = g;
            have = true;
        }
    }

    /* Play takes the prompts back at once, and the gap after that does not
     * put the menu keys back. */
    {
        State s;
        assert(step(s, 0, true, false, false, false));
        assert(!step(s, 300000, false, false, true, false));
        assert(s.hold == 0);
        assert(!step(s, 400000, false, false, false, false));
    }

    /* The controller settings show the play keys, including through the gap
     * after that page. */
    {
        State s;
        assert(step(s, 0, true, false, false, false));
        assert(!step(s, 100000, true, true, false, false));
        assert(s.hold == 0);
        assert(!step(s, 200000, false, false, false, false));
    }

    /* A pause page at rest, with no cursor, is the play keys. The slide
     * after it has already ended them does not bring the menu keys back. */
    {
        State s;
        assert(step(s, 0, true, false, false, false));
        assert(!step(s, 300000, false, false, false, true));
        assert(s.hold == 0);
        assert(!step(s, 400000, false, false, false, false));
    }

    /* A slide that has not come to rest is still the transition. */
    {
        State s;
        assert(step(s, 0, true, false, false, false));
        assert(step(s, 300000, false, false, false, false));
        assert(step(s, 1500000, false, false, false, false));
    }

    /* The grace runs out. A menu that then appears is the menu keys again. */
    {
        State s;
        assert(step(s, 1000000, true, false, false, false));
        assert(s.hold == 1000000 + kMenuGlyphHoldUs);
        assert(step(s, 1000000 + kMenuGlyphHoldUs - 1, false, false, false, false));
        assert(!step(s, 1000000 + kMenuGlyphHoldUs, false, false, false, false));
        assert(step(s, 1000000 + kMenuGlyphHoldUs + 50000, true, false, false, false));
    }

    /* No menu yet: the play keys, in play and out of it. */
    {
        State s;
        assert(!step(s, 500000, false, false, false, false));
        assert(!step(s, 500000, false, false, true, false));
        assert(!step(s, 500000, false, false, false, true));
    }

    printf("menu glyph prompts: ok\n");
    return 0;
}
