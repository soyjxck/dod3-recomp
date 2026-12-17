/* Infinite Items and the shop's `i--` (patches/cheats.cpp).
 *
 * Opcode 0xA6 is UObject::execSubtractSubtract_Int. The native script
 * interpreter runs that opcode itself while GNatives still holds the
 * descriptor it was built for, and the wrap of the function never sees a
 * weapon's materials. Pointing the slot at another descriptor of the same
 * function makes the interpreter call the wrap. */
#pragma once
#include <stdint.h>

enum : uint32_t {
    DOD3_CHEAT_POST_DEC_OP = 0xA6u,
    DOD3_CHEAT_POST_DEC_DESC = 0x0192DB70u,
    /* Eight guest bytes (code, toc) between the sys_memory window
     * (..0x88000000) and the GCM window (0x8F000000). */
    DOD3_CHEAT_POST_DEC_OPD = 0x8E000000u,
};

/* The interpreter's own `i--` is the one that runs. */
inline bool dod3_cheat_post_dec_inlined(uint32_t desc, uint32_t adjust)
{
    return ((uint64_t)desc << 32 | adjust) == ((uint64_t)DOD3_CHEAT_POST_DEC_DESC << 32);
}

/* What the slot holds after GNatives is filled. `filled` with a code: retarget
 * it. `unexpected`: not this opcode's descriptor, so leave it. Neither: it is
 * not filled yet. */
struct Dod3CheatPostDec {
    bool filled;
    bool unexpected;
    uint32_t code;
    uint32_t toc;
};

inline Dod3CheatPostDec dod3_cheat_post_dec_see(uint32_t desc, uint32_t adjust, uint32_t code, uint32_t toc)
{
    Dod3CheatPostDec r{};
    if (desc == 0 || (desc == DOD3_CHEAT_POST_DEC_DESC && adjust != 0)) return r;
    if (desc == DOD3_CHEAT_POST_DEC_OPD) {
        r.filled = true;
        return r;
    }
    if (desc != DOD3_CHEAT_POST_DEC_DESC || code == 0) {
        r.unexpected = desc != DOD3_CHEAT_POST_DEC_DESC;
        return r;
    }
    r.filled = true;
    r.code = code;
    r.toc = toc;
    return r;
}

/* The opcode has already subtracted one. A material count is put back. */
inline int32_t dod3_cheat_put_back(int32_t after, bool material)
{
    return material ? after + 1 : after;
}

inline bool dod3_cheat_bytes_eq(const uint8_t* got, const char* want)
{
    for (uint32_t i = 0;; i++) {
        if (got[i] != (uint8_t)want[i]) return false;
        if (!want[i]) return true;
    }
}
