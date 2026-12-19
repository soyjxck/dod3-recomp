// c++ -std=c++17 -I src src/input/test_pad_map.cpp -o test_pad_map
#include "input/pad_map.h"
#include <cassert>
#include <cstring>

int main()
{
    using namespace dod3pad;
    const Map identity;
    for (int game = 0; game < 16; ++game) {
        for (int source = 0; source < 16; ++source) {
            Map m;
            m.bind(game, source);
            assert(Map::parse(m.save().c_str()).physical == m.physical);
            assert(m.game(1u << source) == (1u << game));
            assert(m.game(1u << game) == (1u << source));
            assert(m.game(0xffff) == 0xffff);
            m.bind(game, game);
            assert(m.save().empty());
        }
    }
    for (const auto* bad : {"Cross:Circle", "A:B", "Left:Right,Right:Left,", "Up:Down,Up:Up", "L3", ":Start"})
        assert(Map::parse(bad).physical == identity.physical);
    auto m = Map::parse("Cross:L2,L2:R2,R2:Cross");
    uint16_t bits = (1 << 14) | (1 << 9);
    uint8_t l = 0, r = 129;
    m.apply(bits, l, r);
    assert(l == 129 && r == 255 && bits == 0x300);
    bits = 1 << 8;
    l = 100;
    r = 0;
    m.apply(bits, l, r);
    assert(l == 0 && r == 0 && bits == (1 << 14));
    assert(!strcmp(label(1, 14), "A") && !strcmp(label(5, 14), "B"));
}
