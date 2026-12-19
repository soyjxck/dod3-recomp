#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>

namespace dod3pad {
/* CELL_PAD_HOST_* order. Unknown controllers have Xbox prompts. */
inline constexpr const char* keys[] = { "", "DOD3_PAD_XBOX", "DOD3_PAD_PS3", "DOD3_PAD_PS4", "DOD3_PAD_PS5",
                                        "DOD3_PAD_SWITCH" };
inline constexpr const char* names[] = { "", "Xbox", "PS3", "PS4", "PS5", "Switch" };
inline constexpr const char* buttons[] = { "Select", "L3", "R3", "Start", "Up", "Right", "Down", "Left",
                                           "L2", "R2", "L1", "R1", "Triangle", "Circle", "Cross", "Square" };
inline const char* label(int family, int b)
{
    static constexpr const char* xbox[] = { "View", "LS", "RS", "Menu", "Up", "Right", "Down", "Left",
                                            "LT", "RT", "LB", "RB", "Y", "B", "A", "X" };
    static constexpr const char* sw[] = { "-", "LS", "RS", "+", "Up", "Right", "Down", "Left",
                                          "ZL", "ZR", "L", "R", "X", "A", "B", "Y" };
    if (family == 1) return xbox[b];
    if (family == 5) return sw[b];
    if (family == 3 || family == 4) {
        if (b == 0) return family == 3 ? "Share" : "Create";
        if (b == 3) return "Options";
    }
    return buttons[b];
}

struct Map {
    // Indexed by game button, in CELL_PAD_CTRL bit order.
    std::array<int, 16> physical{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
    void bind(int game, int source)
    {
        for (int& b : physical)
            if (b == source) {
                std::swap(b, physical[game]);
                return;
            }
    }
    std::string save() const
    {
        std::string s;
        for (int i = 0; i < 16; ++i)
            if (physical[i] != i) {
                if (!s.empty()) s += ',';
                s += buttons[i];
                s += ':';
                s += buttons[physical[i]];
            }
        return s;
    }
    static Map parse(const char* value)
    {
        if (!value || !*value) return {};
        std::string s(value);
        Map m;
        unsigned seen = 0;
        auto index = [](const std::string& name) {
            for (int i = 0; i < 16; ++i) if (buttons[i] == name) return i;
            return -1;
        };
        for (size_t pos = 0;;) {
            const auto end = s.find(',', pos), colon = s.find(':', pos);
            if (colon >= end) return {};
            int game = index(s.substr(pos, colon - pos));
            int src = index(s.substr(colon + 1, end - colon - 1));
            if (game < 0 || src < 0 || (seen & (1u << game))) return {};
            seen |= 1u << game;
            m.physical[game] = src;
            if (end == std::string::npos) break;
            pos = end + 1;
        }
        unsigned mask = 0;
        for (int b : m.physical) mask |= 1u << b;
        return mask == 0xffff ? m : Map{};
    }
    uint16_t game(uint16_t raw) const
    {
        uint16_t out = 0;
        for (int i = 0; i < 16; ++i)
            if (raw & (1u << physical[i])) out |= 1u << i;
        return out;
    }
    void apply(uint16_t& bits, uint8_t& l, uint8_t& r) const
    {
        const uint8_t pressure[] = { l, r };
        auto trigger = [&](int src) -> uint8_t {
            if (src == 8 || src == 9) return pressure[src - 8];
            return bits & (1u << src) ? 255 : 0;
        };
        l = trigger(physical[8]);
        r = trigger(physical[9]);
        bits = game(bits);
    }
};

inline const Map* profile(int kind)
{
#if defined(__ANDROID__) || defined(PS3RECOMP_HOST_CONSOLE)
    return nullptr;
#endif
    if (kind == 6) kind = 1;
    if (kind < 1 || kind > 5) return nullptr;
    static const auto profiles = [] {
        std::array<Map, 6> result;
        for (int i = 1; i <= 5; ++i) result[i] = Map::parse(std::getenv(keys[i]));
        return result;
    }();
    return profiles[kind].physical == Map{}.physical ? nullptr : &profiles[kind];
}
} // namespace dod3pad
