/* The native script interpreter's ++/-- (decomp/src/d3/count_step.h).
 * Infinite Items puts a material's decrement back: the count stays.
 *
 *   clang++ -std=c++17 -I decomp/src/d3 tools/test_count_step.cpp -o test_count_step
 */
#include "count_step.h"
#include <stdio.h>
#include <stdint.h>

static int g_fail;

static void expect(const char* name, D3CountStep s, uint32_t stored, uint32_t result)
{
    if (s.stored == stored && s.result == result) return;
    fprintf(stderr, "FAIL %s: stored %u (want %u), result %u (want %u)\n", name, s.stored, stored, s.result, result);
    g_fail = 1;
}

int main()
{
    const uint32_t dec = 0xFFFFFFFFu;
    /* Sqex03ShopManager.Enhance's i--: a count of 3, then of 1. */
    expect("post-dec off", d3_count_step(3, dec, false, 0), 2, 3);
    expect("post-dec on", d3_count_step(3, dec, false, 1), 3, 3);
    expect("post-dec on, one left", d3_count_step(1, dec, false, 1), 1, 1);
    expect("pre-dec off", d3_count_step(3, dec, true, 0), 2, 2);
    expect("pre-dec on", d3_count_step(3, dec, true, 1), 3, 3);
    /* An increment is not a material being spent. */
    expect("post-inc", d3_count_step(3, 1, false, 1), 4, 3);
    expect("pre-inc", d3_count_step(3, 1, true, 0), 4, 4);
    /* The gold and every other int still move. */
    expect("other int", d3_count_step(40, dec, false, 0), 39, 40);
    if (g_fail) return 1;
    printf("count_step: ok\n");
    return 0;
}
