/*
 * Cheats (the launcher's Cheats tab), after the PS3 code list for the
 * Japanese release (NetCheat/Artemis, BLJM61043 1.01; games24.blog.fc2.com),
 * found again in the 1.01 EBOOT by their byte patterns. Those codes rewrite
 * instructions; lifted code is not patched in memory, so here each is the
 * function the code patches, wrapped -- all are reached only through a vtable
 * (one through the script's table of natives), so the function registry
 * replaces them without a re-lift:
 *
 *   DOD3_CHEAT_HEALTH=1   the player's health stays full.
 *   DOD3_CHEAT_INTONER=1  the player's Intoner (blood) gauge stays full.
 *       A pawn's gauges are set through func_0095B0CC (r4 the gauge, 0-6;
 *       r5 the value, which it clamps to the gauge's range and stores at
 *       +0x7EC..+0x80C): gauge 0 is health (soldiers 210, Zero 300 in the
 *       prologue), gauge 5 the blood that fills the Intoner gauge as she
 *       fights. For the player's pawn it is asked for the largest value, so
 *       the game's own clamp makes it the maximum. The codes ("SP gauge does
 *       not decrease", "Intoner gauge max when changed") changed the store
 *       for every pawn, the enemies too; here only the pawn the player's
 *       controller holds (APawn::Controller, whose Pawn is this one): Zero,
 *       or the dragon in the sky.
 *   DOD3_CHEAT_ITEMS=1    items are not used up: RemoveItem(id, count)
 *       (func_00A6C560) takes a count of 0 -- the code nopped the subtraction.
 *       Those are the items carried into a mission; the pause menu's Item
 *       page takes one as it is used. The materials a weapon is upgraded with
 *       are not among them: they are five counts of the save data
 *       (m_iEvolutionBall), and the shop takes one in script alone, with an
 *       `i--` (Sqex03ShopManager.Enhance) -- no function of the game's own in
 *       between. So the script's `i--` (UObject::execSubtractSubtract_Int,
 *       called through GNatives) is wrapped as well: where the variable it
 *       counted down is one of those counts (the VM's GProperty is its
 *       property, GPropAddr where it is), the one is put back, before the
 *       script looks whether any is left. The native script interpreter runs
 *       that `i--` itself (decomp's op_count) and does not call the wrapped
 *       function, so with it the same check runs before the lower count is
 *       stored (dod3_undo_int_decrement). The upgrade's gold is paid as ever.
 *   DOD3_CHEAT_TIME=1     a mission's time limit stands still: its tick
 *       (func_009F3ED8), which takes the frame's time from the limit at +0xD4
 *       and uses it for nothing else, gets 0 -- the code nopped that fsubs.
 *
 * The list's other codes -- jump higher, the camera's pitch limit -- patch
 * functions with direct callers: those would need a re-lift (--insn-patches).
 * DOD3_CHEAT_LOG=1 says what each wrapped call was asked for.
 */
#include "cpu/ppu.h"
#include "cpu/eboot.h"   /* the EBOOT version's addresses */
#include "ppu_vm_page.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef DOD3_FN_GAUGE_SET
namespace {

enum { kHealth = 0, kBlood = 5, kGauges = 7 };
/* Where each gauge is kept (the setter's switch). */
const uint32_t kGaugeField[kGauges] = { 0x7EC, 0x7F4, 0x7FC, 0x800, 0x804, 0x808, 0x80C };

unsigned s_full;   /* bit n: the player's gauge n is kept full */

bool cheat_log()
{
    static int on = -1;
    if (on < 0) on = getenv("DOD3_CHEAT_LOG") ? 1 : 0;
    return on != 0;
}

bool cheat_on(const char* name)
{
    const char* e = getenv(name);
    return e && atoi(e) == 1;
}

bool readable(uint32_t a, uint32_t n)
{
    if (!a || a + n < a) return false;
    for (uint32_t p = a >> 16; p <= (a + n - 1) >> 16; p++)
        if (!(__atomic_load_n(&g_ppu_vm_page[p], __ATOMIC_RELAXED) & PPU_VM_PAGE_RD)) return false;
    return true;
}

/* Is this the pawn the player's controller holds? */
bool player_pawn(uint32_t pawn)
{
    if (!readable(pawn + DOD3_O_PAWN_CONTROLLER, 4)) return false;
    const uint32_t ctl = vm_read32(pawn + DOD3_O_PAWN_CONTROLLER);
    return readable(ctl, DOD3_O_CONTROLLER_PAWN + 4) && vm_read32(ctl) == DOD3_A_PLAYER_CONTROLLER_VTABLE &&
           vm_read32(ctl + DOD3_O_CONTROLLER_PAWN) == pawn;
}

void hook_gauge_set(ppu_context* ctx)
{
    const uint32_t pawn = (uint32_t)ctx->gpr[3];
    const unsigned type = (unsigned)(ctx->gpr[4] & 0xFF);
    const int32_t asked = (int32_t)ctx->gpr[5];
    const bool full = type < kGauges && (s_full >> type & 1) && player_pawn(pawn);
    if (full) ctx->gpr[5] = 0x7FFFFFFF;
    const bool log = cheat_log() && type < kGauges && readable(pawn + kGaugeField[type], 4);
    const int32_t before = log ? (int32_t)vm_read32(pawn + kGaugeField[type]) : 0;
    DOD3_FN_GAUGE_SET(ctx);
    dod3_drain(ctx);
    if (log) {
        const int32_t after = (int32_t)vm_read32(pawn + kGaugeField[type]);
        if (after != before || full)
            fprintf(stderr, "[cheat] %s %08X gauge %u: %d, asked %d -> %d%s\n", player_pawn(pawn) ? "player" : "pawn",
                    pawn, type, before, asked, after, full ? " (kept full)" : "");
    }
}

void hook_item_remove(ppu_context* ctx)
{
    if (cheat_log())
        fprintf(stderr, "[cheat] RemoveItem(%08X, %d)%s\n", (uint32_t)ctx->gpr[4], (int32_t)ctx->gpr[5],
                (int32_t)ctx->gpr[5] > 0 ? ": none taken" : "");
    if ((int32_t)ctx->gpr[5] > 0) ctx->gpr[5] = 0;
    DOD3_FN_ITEM_REMOVE(ctx);
    dod3_drain(ctx);
}

/* Is this object's name `want`? FName::Names is a pointer for each index; an
 * entry's characters start at +8 (wide ones, which no property's name has,
 * where its first word is odd). */
bool named(uint32_t obj, const char* want)
{
    if (!readable(obj + DOD3_O_OBJECT_NAME, 4)) return false;
    const uint32_t index = vm_read32(obj + DOD3_O_OBJECT_NAME), names = vm_read32(DOD3_A_GNAMES);
    if (index >= vm_read32(DOD3_A_GNAMES + 4) || !readable(names + index * 4, 4)) return false;
    const uint32_t entry = vm_read32(names + index * 4), n = (uint32_t)strlen(want) + 1;
    if (!readable(entry, 8 + n) || (vm_read32(entry) & 1)) return false;
    for (uint32_t i = 0; i < n; i++)
        if (vm_read8(entry + 8 + i) != (uint8_t)want[i]) return false;
    return true;
}

/* Is this property the save data's counts of upgrade materials? By its name,
 * whose index is kept once it has been seen. */
bool material_count(uint32_t prop)
{
    static uint32_t s_index;
    if (!readable(prop + DOD3_O_OBJECT_NAME, 4)) return false;
    if (s_index) return vm_read32(prop + DOD3_O_OBJECT_NAME) == s_index;
    if (!named(prop, "m_iEvolutionBall")) return false;
    s_index = vm_read32(prop + DOD3_O_OBJECT_NAME);
    return true;
}

void hook_int_post_decrement(ppu_context* ctx)
{
    DOD3_FN_INT_POST_DECREMENT(ctx);
    dod3_drain(ctx);
    const uint32_t prop = vm_read32(DOD3_A_GPROPERTY), at = vm_read32(DOD3_A_GPROPADDR);
    if (!prop || !material_count(prop) || !readable(at, 4)) return;
    const int32_t left = (int32_t)vm_read32(at) + 1;
    vm_write32(at, (uint32_t)left);
    if (cheat_log()) fprintf(stderr, "[cheat] upgrade material at %08X: none taken, %d left\n", at, left);
}

void hook_time_limit_tick(ppu_context* ctx)
{
    if (cheat_log()) {
        static unsigned n;
        const uint32_t w = vm_read32((uint32_t)ctx->gpr[3] + 0xD4u);
        float left;
        memcpy(&left, &w, 4);
        if (++n % 300 == 1) fprintf(stderr, "[cheat] time limit %08X: %.1f s left, held\n", (uint32_t)ctx->gpr[3], left);
    }
    ctx->fpr[1] = 0.0;
    DOD3_FN_TIME_LIMIT_TICK(ctx);
    dod3_drain(ctx);
}

}  // namespace

#if defined(DOD3_DECOMP)
extern "C" int (*dod3_undo_int_decrement)(uint32_t prop, uint32_t at);
/* The native interpreter's i-- asks this before it stores. 1: leave the count. */
extern "C" int dod3_cheat_keep_material(uint32_t prop, uint32_t at)
{
    if (!material_count(prop) || !readable(at, 4)) return 0;
    if (cheat_log())
        fprintf(stderr, "[cheat] upgrade material at %08X: none taken, %d left\n", at, (int)vm_read32(at));
    return 1;
}
#endif
#endif

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));

/* Is any cheat of the launcher's Cheats tab on, Final Song Auto-Play
 * (patches/song_autoplay.cpp) included? RecompLauncher's achievements count a
 * run with one as Casual (kernel/achievements.cpp). The settings, whatever
 * this build does with them. */
bool dod3_cheats_any()
{
    static const char* const kNames[] = { "DOD3_CHEAT_HEALTH", "DOD3_CHEAT_INTONER", "DOD3_CHEAT_ITEMS", "DOD3_CHEAT_TIME",
                                          "DOD3_SONG_AUTOPLAY" };
    for (const char* name : kNames) {
        const char* e = getenv(name);
        if (e && atoi(e) == 1) return true;
    }
    return false;
}

void dod3_cheats_install()
{
#ifdef DOD3_FN_GAUGE_SET
    if (cheat_on("DOD3_CHEAT_HEALTH")) s_full |= 1u << kHealth;
    if (cheat_on("DOD3_CHEAT_INTONER")) s_full |= 1u << kBlood;
    const bool items = cheat_on("DOD3_CHEAT_ITEMS"), time = cheat_on("DOD3_CHEAT_TIME");
    if (s_full || cheat_log()) ppu_register_function(DOD3_A_GAUGE_SET, hook_gauge_set);
    if (items) ppu_register_function(DOD3_A_ITEM_REMOVE, hook_item_remove);
    if (items) ppu_register_function(DOD3_A_INT_POST_DECREMENT, hook_int_post_decrement);
#ifdef DOD3_DECOMP
    /* The native interpreter's own i-- (it never enters the wrapped native). */
    dod3_undo_int_decrement = items ? dod3_cheat_keep_material : nullptr;
#endif
    if (time) ppu_register_function(DOD3_A_TIME_LIMIT_TICK, hook_time_limit_tick);
    if (s_full || items || time)
        fprintf(stderr, "[cheat] on:%s%s%s%s\n", (s_full >> kHealth & 1) ? " health" : "",
                (s_full >> kBlood & 1) ? " intoner gauge" : "", items ? " items" : "", time ? " time limits" : "");
#endif
}
