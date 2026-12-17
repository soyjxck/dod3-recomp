/* The Infinite Items decision, without the game: the script opcode the native
 * interpreter runs itself, and the count it has to put back.
 *   clang++ -std=c++17 -o cheat_items_test src/patches/cheat_items_test.cpp
 */
#include "cheat_items.h"
#include <stdio.h>
#include <string.h>

static int g_fails;

static void expect(bool cond, const char* what)
{
    if (cond) return;
    fprintf(stderr, "FAIL %s\n", what);
    g_fails++;
}

int main()
{
    expect(dod3_cheat_post_dec_inlined(DOD3_CHEAT_POST_DEC_DESC, 0), "the built-in i-- still runs");
    expect(!dod3_cheat_post_dec_inlined(DOD3_CHEAT_POST_DEC_OPD, 0), "our descriptor calls the wrap");
    expect(!dod3_cheat_post_dec_inlined(0, 0), "an empty slot is not the built-in i--");

    Dod3CheatPostDec empty = dod3_cheat_post_dec_see(0, 0, 0, 0);
    expect(!empty.filled && !empty.unexpected, "not filled yet");

    Dod3CheatPostDec half = dod3_cheat_post_dec_see(DOD3_CHEAT_POST_DEC_DESC, 4, 0x000ECFE8u, 1);
    expect(!half.filled && !half.unexpected, "the adjust is not written yet");

    Dod3CheatPostDec ready = dod3_cheat_post_dec_see(DOD3_CHEAT_POST_DEC_DESC, 0, 0x000ECFE8u, 0x01920000u);
    expect(ready.filled && !ready.unexpected, "the opcode's descriptor is in place");
    expect(ready.code == 0x000ECFE8u && ready.toc == 0x01920000u, "the wrap is that function and its toc");

    Dod3CheatPostDec again = dod3_cheat_post_dec_see(DOD3_CHEAT_POST_DEC_OPD, 0, 0, 0);
    expect(again.filled && !again.unexpected && again.code == 0, "already pointed at ours");

    Dod3CheatPostDec other = dod3_cheat_post_dec_see(0x11111111u, 0, 0x000ECFE8u, 1);
    expect(!other.filled && other.unexpected, "some other descriptor is left alone");

    Dod3CheatPostDec nocode = dod3_cheat_post_dec_see(DOD3_CHEAT_POST_DEC_DESC, 0, 0, 1);
    expect(!nocode.filled && !nocode.unexpected, "the function word is not written yet");

    uint8_t ball[32];
    memcpy(ball, "m_iEvolutionBall", 17);
    expect(dod3_cheat_bytes_eq(ball, "m_iEvolutionBall"), "the material property");
    uint8_t gold[16];
    memcpy(gold, "m_iGold", 8);
    expect(!dod3_cheat_bytes_eq(gold, "m_iEvolutionBall"), "gold is still paid");
    uint8_t longer[32];
    memcpy(longer, "m_iEvolutionBalls", 18);
    expect(!dod3_cheat_bytes_eq(longer, "m_iEvolutionBall"), "a longer name");

    /* The opcode subtracts one. Only a material is put back, so 5 stays 5 and
     * any other count becomes 4. */
    const int32_t had = 5;
    expect(dod3_cheat_put_back(had - 1, true) == had, "a material is not used up");
    expect(dod3_cheat_put_back(had - 1, false) == had - 1, "any other i-- still counts down");
    expect(dod3_cheat_put_back(0 - 1, true) == 0, "a zero count stays zero");

    if (g_fails) {
        fprintf(stderr, "%d failed\n", g_fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
