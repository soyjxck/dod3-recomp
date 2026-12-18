#pragma once
#include <stdint.h>

// FName entries have an eight-byte header. Bit zero marks wide strings.
template<class Span, class Word, class Byte>
bool dod3_material_property(uint32_t prop, uint32_t offset, uint32_t names,
                            Span valid, Word word, Byte byte)
{
    constexpr char name[] = "m_iEvolutionBall";
    if (!prop || prop > UINT32_MAX - offset || !valid(prop + offset, 4) || !valid(names, 8)) return false;
    const uint32_t index = word(prop + offset), base = word(names);
    if (!base || index >= word(names + 4) || index > (UINT32_MAX - base) / 4) return false;
    const uint32_t slot = base + index * 4;
    if (!valid(slot, 4)) return false;
    const uint32_t entry = word(slot);
    if (!entry || !valid(entry, 8 + sizeof name) || (word(entry) & 1)) return false;
    for (uint32_t i = 0; i < sizeof name; ++i)
        if (byte(entry + 8 + i) != name[i]) return false;
    return true;
}
