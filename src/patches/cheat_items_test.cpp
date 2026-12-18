#include "cheat_items.h"
#include <cassert>
#include <cstring>

int main()
{
    unsigned char mem[512]{};
    auto valid = [&](uint32_t a, uint32_t n) { return a <= sizeof mem - n; };
    auto word = [&](uint32_t a) { uint32_t v; memcpy(&v, mem + a, 4); return v; };
    auto put = [&](uint32_t a, uint32_t v) { memcpy(mem + a, &v, 4); };
    auto material = [&](uint32_t p) {
        return dod3_material_property(p, 44, 8, valid, word, [&](uint32_t a) { return mem[a]; });
    };
    put(8, 32); put(12, 2); put(64 + 44, 1); put(36, 128);
    strcpy((char*)mem + 136, "m_iEvolutionBall");
    assert(material(64));
    assert(!material(0) && !material(UINT32_MAX));
    put(128, 1); assert(!material(64));
    put(128, 0); mem[152] = 's'; assert(!material(64));
    strcpy((char*)mem + 136, "m_iGold"); assert(!material(64));
    put(36, 510); assert(!material(64));
    put(8, UINT32_MAX); assert(!material(64));
}
