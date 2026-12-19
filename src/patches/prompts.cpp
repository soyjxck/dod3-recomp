/*
 * The button prompts, in the glyphs of the pad the player holds.
 *
 * Every button the game draws -- inline in its text (the message tables'
 * control code 1, then the button's number), in the menus' help bar, in the
 * HUD -- is a sprite of one layout, HUD_COMMON.menu.icon_button, over one
 * 256x128 DXT5 atlas of DualShock 3 buttons, HUD_COMMON.Texture.icon_button.
 * The cooker put the same bytes in seven packages (HUD_COMMON, HUD_BATTLE,
 * HUD_RESULT, their French twins and RESULT_DLC), so one hash of its content
 * names it wherever it was loaded from.
 *
 * The renderer asks the port about every texture it uploads
 * (rsx_draw_engine_set_texture_standin). For that atlas the answer is another
 * one with the same 28 rectangles (src/res/prompts/<set>.png, drawn by
 * tools/prompt_atlas.py at four times the size and built in as
 * gen/prompts_data.h). The layout's rectangles reach the GPU as normalised
 * coordinates, so the larger atlas only makes the glyphs sharper; it is
 * handed over at the internal resolution's scale, as the game samples it
 * without mip levels.
 *
 * The keyboard and mouse's atlas is made here, not drawn ahead: the keys are
 * the player's own (src/input/kbm.cpp), so the first key bound to each
 * button is laid into its rectangles from a sheet of key caps
 * (src/res/prompts/keys.png, each tile named in the PNG's "tiles" text) --
 * the four keys of a stick or of the D-pad in a plus, the mouse for the
 * camera; for L3 and R3 the first key that presses that one alone (a key
 * bound to both is Intoner Mode). A second keyboard atlas has the menu keys
 * (Enter, Esc) for Cross and Circle, and keys rather than mouse buttons for
 * Square and Triangle (Z, T): it is shown while a menu with the
 * game's cursor is up (input/menu_mouse.cpp), and kept across the gap
 * before the next menu's cursor, but not on a page that shows
 * the buttons' uses in play (the controller settings). With the port's
 * keyboard off (DOD3_KEYBOARD=0) there are no bindings to draw, and the
 * game's own art stays.
 *
 * A few prompts are not sprites of that atlas, and each has its own answer
 * (kTarget lists them, by the hash of the game's texture):
 *
 *   - words in a texture: the title screen's "Press the START Button"
 *     (hud_title.Texture.font_start) and the cutscenes' "Press START to
 *     Skip" (HUD_BATTLE.Texture.demo_skip, with the loading line under it),
 *     in English and French. The same sentences with the button's name on
 *     the pad held -- OPTIONS, MENU, + -- are tiles of
 *     src/res/prompts/words_<set>.png (tools/prompt_words.py); the
 *     keyboard's have a gap, and the cap of a key bound to Start goes
 *     into it: Enter when it is one of them (as it is unless rebound), since
 *     "Press Esc" on a title reads as "leave", else the first;
 *   - a button drawn into a picture: the Circle on the bar that calls the
 *     dragon (HUD_BATTLE.Texture.d_icon, and the tutorial's picture of it),
 *     and the pad on the controller settings page
 *     (hud_pause.Texture.icon_option_config) with its four shoulder tags
 *     and four face buttons. The picture stays the game's: it is decoded as
 *     it is uploaded and the set's own glyphs, out of its atlas, are laid
 *     over those buttons. A DualShock 4 and a DualSense have the same
 *     buttons there, and keep the pictures as they are.
 *
 * And a few lines of text name a control in words. The text's two ways out
 * of a message table (USqex03DataMessage's GetString and GetMessageData,
 * virtuals, so the function registry replaces them without a re-lift) hand
 * the line on with those words changed (kRule): "the START button" becomes
 * the button's own glyph, by the code the other lines draw buttons with, and
 * on the keyboard "the left stick" and "the right stick" become the glyphs
 * of the keys and the mouse that stand for them, and "L3 and R3" (Intoner
 * Mode, both pressed at once) the one key that presses both.
 *
 *   DOD3_PROMPTS   unset: by player 1's pad (the keyboard's keys with none,
 *                  or when the keyboard was touched last)
 *                  ps3 (the game's own art and text, untouched), ps4, ps5,
 *                  xbox, switch, keyboard
 *   DOD3_PROMPTS_TEXT=0            the text as the game has it
 *   DOD3_PROMPTS_CYCLE=<seconds>   step through every set, to look at them
 *   DOD3_PROMPTS_LOG=1             each texture answered and each line
 *                  changed, once; 2: also the hash of every texture of a
 *                  listed size that is none of them
 */
#include "cpu/ppu.h"
#include "cpu/eboot.h"   /* the EBOOT version's addresses */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <zlib.h>
#include "input/kbm.h"
#include "patches/prompts.h"
#include "input/pad_map.h"
#include "prompts_data.h"   /* gen/: kPromptPng_<set>, from src/res/prompts */
#include "rsx_draw_engine.h"
#include "util.h"

extern "C" int cellPad_host_kind(uint32_t port);   /* ps3recomp/libs/input/cellPad.h, and its values: */
enum { PAD_NONE, PAD_XBOX, PAD_PS3, PAD_PS4, PAD_PS5, PAD_SWITCH, PAD_OTHER };
#ifdef __ANDROID__
extern "C" int tp_controls_shown(void);   /* os/android/touchpad/touchpad.c: the on-screen pad */
#endif
extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));

/* USqex03DataMessage's GetString and GetMessageData, slots 0x128 and 0x130
 * of its vtable (0x016FE548 in 1.01): where the exec thunks of the script's
 * natives of those names call. Defined here when src/cpu/eboot.h does not
 * list them. */
#if DOD3_EBOOT == 101 && !defined(DOD3_FN_MESSAGE_GET_STRING)
#define DOD3_FN_MESSAGE_GET_STRING func_009202B8
#define DOD3_A_MESSAGE_GET_STRING  0x009202B8u
#define DOD3_FN_MESSAGE_GET_DATA   func_0092045C
#define DOD3_A_MESSAGE_GET_DATA    0x0092045Cu
#endif

namespace {

/* icon_button: 256x128, CELL_GCM_TEXTURE_COMPRESSED_DXT45, one level. */
const uint32_t kAtlasW = 256, kAtlasH = 128;
const uint32_t kMasterScale = 4;   /* the PNGs: four times the game's textures */

enum Set { kOriginal, kPs4, kPs5, kXbox, kSwitch, kKeyboard, kKeyboardMenu, kStyles,
           kSets = kStyles + 5 * 5 };

// Keep forced artwork independent of the attached controller. Each pair
// owns immutable texels, so switching devices never invalidates a draw.
int style(int set) { return set < kStyles ? set : (set - kStyles) % 5; }
int family(int set) { return set < kStyles ? 0 : 1 + (set - kStyles) / 5; }
int mapped(int set, int kind)
{
    if (kind == PAD_OTHER) kind = PAD_XBOX;
    if (set >= kKeyboard || !dod3pad::profile(kind)) return set;
    return kStyles + (kind - 1) * 5 + set;
}
const struct {
    const char* value;   /* DOD3_PROMPTS */
    const char* name;
    const unsigned char* png;   /* the atlas */
    size_t png_bytes;
    const unsigned char* words;   /* the sheet of worded prompts */
    size_t words_bytes;
    const char16_t* start;   /* what the Start button is called on it */
} kSet[kStyles] = {
    { "ps3", "PlayStation 3", kPromptPng_ps4, sizeof kPromptPng_ps4, kPromptPng_words_keys,
      sizeof kPromptPng_words_keys, u"START" },
    { "ps4", "PlayStation 4", kPromptPng_ps4, sizeof kPromptPng_ps4, kPromptPng_words_ps, sizeof kPromptPng_words_ps,
      u"OPTIONS" },
    { "ps5", "PlayStation 5", kPromptPng_ps5, sizeof kPromptPng_ps5, kPromptPng_words_ps, sizeof kPromptPng_words_ps,
      u"OPTIONS" },
    { "xbox", "Xbox", kPromptPng_xbox, sizeof kPromptPng_xbox, kPromptPng_words_xbox, sizeof kPromptPng_words_xbox,
      u"MENU" },
    { "switch", "Nintendo Switch", kPromptPng_switch, sizeof kPromptPng_switch, kPromptPng_words_switch,
      sizeof kPromptPng_words_switch, u"+" },
    /* the atlas made from the bindings (compose_keyboard), the words with the bound key's cap */
    { "keyboard", "keyboard", nullptr, 0, kPromptPng_words_keys, sizeof kPromptPng_words_keys, nullptr },
    /* the same in a menu: Cross and Circle are the menu keys */
    { "keyboard-menu", "keyboard (menu)", nullptr, 0, kPromptPng_words_keys, sizeof kPromptPng_words_keys, nullptr },
};

bool keyboard_set(int set) { return set == kKeyboard || set == kKeyboardMenu; }

/* ---- what stands in for which of the game's textures ---- */

enum Kind { kAtlas, kWords, kPicture };
enum { kDisc, kBox, kGlyph };

/* Something laid over one of the game's pictures, in the picture's texels. */
struct Lay {
    uint8_t what;
    float x, y;           /* its middle */
    float w, h;           /* a disc's radius (w); a box's size; the height a glyph's box is drawn at (h) */
    uint8_t sprite;       /* a glyph: the sprite of the set's atlas, */
    float gx, gy;         /* and how far round its box is taken with it (a wide key's cap) */
    uint8_t r, g, b, a;   /* a disc's or a box's colour: it takes the place of what is there */
};

/* The Circle in its socket at the end of the dragon's bar: the socket's own
 * grey over the red ring, then the set's button. The middle is the target's. */
const Lay kCircleLays[] = {
    { kDisc, 0, 0, 8.6f, 0, 0, 0, 0, 52, 52, 56, 255 },
    { kGlyph, 0, 0, 0, 18.5f, 0, 2.5f, 0, 0, 0, 0, 0 },
};

/* The pad of the controller settings page. HUD_Pause.menu.icon_option_config
 * lights the button being set at these places (its markers, less the
 * picture's corner): the tags of L1, L2, R1 and R2 and the four face
 * buttons. The maker's name and mark go, the tags' panel is cleared to its
 * own translucent black, and the set's glyphs stand where the pad's did. */
const Lay kPadLays[] = {
    { kBox, 124.0f, 116.0f, 38.0f, 9.0f, 0, 0, 0, 24, 25, 32, 255 },
    { kDisc, 124.5f, 145.5f, 6.5f, 0, 0, 0, 0, 38, 41, 46, 255 },
    { kBox, 62.5f, 60.0f, 34.0f, 46.0f, 0, 0, 0, 13, 13, 13, 92 },
    { kBox, 186.0f, 60.5f, 34.0f, 47.0f, 0, 0, 0, 13, 13, 13, 92 },
    { kGlyph, 62.5f, 47.5f, 0, 17.0f, 4, 0, 2.0f, 0, 0, 0, 0 },
    { kGlyph, 62.5f, 68.5f, 0, 17.0f, 5, 0, 2.0f, 0, 0, 0, 0 },
    { kGlyph, 186.0f, 48.0f, 0, 17.0f, 6, 0, 2.0f, 0, 0, 0, 0 },
    { kGlyph, 186.0f, 69.5f, 0, 17.0f, 7, 0, 2.0f, 0, 0, 0, 0 },
    { kDisc, 204.0f, 130.0f, 8.5f, 0, 0, 0, 0, 14, 14, 20, 255 },
    { kGlyph, 204.0f, 130.0f, 0, 16.0f, 0, 2.5f, 0, 0, 0, 0, 0 },
    { kDisc, 187.0f, 146.0f, 8.5f, 0, 0, 0, 0, 14, 14, 20, 255 },
    { kGlyph, 187.0f, 146.0f, 0, 16.0f, 1, 2.5f, 0, 0, 0, 0, 0 },
    { kDisc, 187.0f, 114.0f, 8.5f, 0, 0, 0, 0, 14, 14, 20, 255 },
    { kGlyph, 187.0f, 114.0f, 0, 16.0f, 2, 2.5f, 0, 0, 0, 0, 0 },
    { kDisc, 169.0f, 130.0f, 8.5f, 0, 0, 0, 0, 14, 14, 20, 255 },
    { kGlyph, 169.0f, 130.0f, 0, 16.0f, 3, 2.5f, 0, 0, 0, 0, 0 },
};

/* The game's textures that have an answer: each DXT5 with one level, so
 * w * h bytes, named by the FNV-1a 64 of those bytes as the package holds
 * them (which is how they are uploaded: the atlas's was checked in a run). */
const struct Target {
    const char* name;
    uint32_t w, h;
    uint64_t hash;
    uint8_t kind;
    const char* tile;     /* kWords: its tile in the set's sheet */
    const Lay* lays;      /* kPicture: what is laid over it, */
    uint8_t nlays;
    float ox, oy;         /* moved by this much, */
    uint8_t top;          /* and the largest scale it is made at */
} kTarget[] = {
    { "icon_button", kAtlasW, kAtlasH, 0xE1FE6B19A377E5DAull, kAtlas, nullptr, nullptr, 0, 0, 0, 4 },
    { "hud_title font_start", 512, 32, 0x0FA486D521005DCEull, kWords, "title_en", nullptr, 0, 0, 0, 4 },
    { "hud_title_fra font_start", 512, 32, 0xB84B1C946D93C14Bull, kWords, "title_fr", nullptr, 0, 0, 0, 4 },
    { "HUD_BATTLE demo_skip", 256, 128, 0x612186D56324DA89ull, kWords, "skip_en", nullptr, 0, 0, 0, 4 },
    { "HUD_BATTLE demo_skip (the DLC maps')", 256, 128, 0xD48110F9BB7E0E07ull, kWords, "skip_en2", nullptr, 0, 0, 0,
      4 },
    { "hud_battle_fra demo_skip", 256, 128, 0x90870235A3EDF85Cull, kWords, "skip_fr", nullptr, 0, 0, 0, 4 },
    { "HUD_BATTLE d_icon", 256, 256, 0xF4A272ACCD2719D8ull, kPicture, nullptr, kCircleLays, 2, 23.5f, 237.5f, 4 },
    { "hud_battle_fra d_icon", 256, 256, 0xEB42DFDF640F5E29ull, kPicture, nullptr, kCircleLays, 2, 23.5f, 237.5f, 4 },
    { "HUD_Tutorial tutorial_pic57", 1024, 256, 0x3B57951F6C937D07ull, kPicture, nullptr, kCircleLays, 2, 453.5f,
      139.0f, 2 },
    { "hud_tutorial_fra tutorial_pic57", 1024, 256, 0x5ECB70EB6DD61467ull, kPicture, nullptr, kCircleLays, 2, 439.5f,
      139.0f, 2 },
    { "hud_pause icon_option_config", 256, 256, 0xEA65E34EB9245DB8ull, kPicture, nullptr, kPadLays,
      (uint8_t)(sizeof kPadLays / sizeof kPadLays[0]), 0, 0, 4 },
};
const int kTargets = (int)(sizeof kTarget / sizeof kTarget[0]);

std::atomic<int> s_set{ kOriginal };   /* the set shown */
std::atomic<int> s_scale{ 1 };         /* 1, 2 or 4 times the game's textures */
int s_log;                             /* DOD3_PROMPTS_LOG */
std::mutex s_mu;                       /* the pixels below */
std::vector<uint8_t> s_master[kSets];  /* the atlas PNG's RGBA, 1024x512 */
bool s_master_bad[kSets];
std::vector<uint8_t> s_texels[kTargets][kSets][3];   /* guest A8R8G8B8 at 1x, 2x, 4x: made once, never moved */
bool s_bad[kTargets][kSets];

uint64_t fnv1a64(const uint8_t* p, size_t n)
{
    uint64_t h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* An 8-bit RGBA, non-interlaced PNG (what tools/prompt_atlas.py and
 * tools/prompt_words.py write), and its "tiles" text if it has one and it is
 * asked for. */
bool png_rgba(const uint8_t* p, size_t n, std::vector<uint8_t>& out, uint32_t& w, uint32_t& h,
              std::string* tiles = nullptr)
{
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    if (n < 8 || memcmp(p, sig, 8)) return false;
    std::vector<uint8_t> idat;
    w = h = 0;
    for (size_t o = 8; o + 12 <= n;) {
        const uint32_t len = be32(p + o);
        const uint8_t* type = p + o + 4;
        const uint8_t* data = p + o + 8;
        if (len > n - o - 12) return false;
        if (!memcmp(type, "IHDR", 4) && len >= 13) {
            w = be32(data);
            h = be32(data + 4);
            if (data[8] != 8 || data[9] != 6 || data[12] != 0) return false;   /* depth, colour type, interlace */
        } else if (!memcmp(type, "IDAT", 4)) {
            idat.insert(idat.end(), data, data + len);
        } else if (tiles && !memcmp(type, "tEXt", 4) && len > 6 && !memcmp(data, "tiles", 6)) {
            tiles->assign((const char*)data + 6, len - 6);
        } else if (!memcmp(type, "IEND", 4)) {
            break;
        }
        o += 12 + (size_t)len;
    }
    if (!w || !h || w > 4096 || h > 4096) return false;
    const size_t stride = (size_t)w * 4;
    std::vector<uint8_t> raw((stride + 1) * h);
    uLongf got = (uLongf)raw.size();
    if (uncompress(raw.data(), &got, idat.data(), (uLong)idat.size()) != Z_OK || got != raw.size()) return false;
    out.assign(stride * h, 0);
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t* src = raw.data() + (stride + 1) * y;
        uint8_t* row = out.data() + stride * y;
        const uint8_t* up = y ? row - stride : nullptr;
        const int filter = *src++;
        for (size_t x = 0; x < stride; x++) {
            const int a = x >= 4 ? row[x - 4] : 0, b = up ? up[x] : 0, c = (up && x >= 4) ? up[x - 4] : 0;
            int pred = 0;
            switch (filter) {
            case 1: pred = a; break;
            case 2: pred = b; break;
            case 3: pred = (a + b) / 2; break;
            case 4: {
                const int q = a + b - c, pa = abs(q - a), pb = abs(q - b), pc = abs(q - c);
                pred = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
                break;
            }
            default: break;
            }
            row[x] = (uint8_t)(src[x] + pred);
        }
    }
    return true;
}

/* ---- sheets of tiles: the key caps, a set's worded prompts ---- */

struct Tile {
    int x, y, w, h;   /* in the sheet's pixels */
};

/* A PNG with a "tiles" text, a line a tile: its name and its rectangle. */
struct Sheet {
    std::vector<uint8_t> px;
    uint32_t w = 0, h = 0;
    std::map<std::string, Tile> tiles;

    bool load(const unsigned char* png, size_t n)
    {
        std::string text;
        tiles.clear();
        if (!png || !png_rgba(png, n, px, w, h, &text)) return false;
        for (size_t p = 0; p < text.size();) {
            size_t e = text.find('\n', p);
            if (e == std::string::npos) e = text.size();
            char name[32];
            Tile t;
            if (sscanf(text.substr(p, e - p).c_str(), "%31s %d %d %d %d", name, &t.x, &t.y, &t.w, &t.h) == 5 &&
                t.x >= 0 && t.y >= 0 && t.w > 0 && t.h > 0 && (uint32_t)(t.x + t.w) <= w && (uint32_t)(t.y + t.h) <= h)
                tiles[name] = t;
            p = e + 1;
        }
        return true;
    }
    const Tile* find(const std::string& name) const
    {
        const auto it = tiles.find(name);
        return it == tiles.end() ? nullptr : &it->second;
    }
    /* a key's cap by the key's name in dod3.ini; an unbound button's, or an unknown key's, is the "?" */
    const Tile* key(const char* name) const
    {
        const Tile* t = find(name ? name : "Unbound");
        return t ? t : find("Unbound");
    }
};

Sheet s_words;            /* the worded prompts of s_words_set: one set's at a time */
int s_words_set = -1;

/* ---- the keyboard's atlas, from the bindings ---- */

/* The layout's sprites (HUD_COMMON.menu.icon_button; 12 is a glow on a
 * texture of its own): the cell, and the glyph's box inside it, in the
 * atlas's texels. */
const struct {
    int16_t cx, cy, cw, ch, x0, y0, x1, y1;
} kSprite[29] = {
    { 32, 31, 31, 32, 3, 4, 28, 29 },  { 0, 31, 31, 32, 3, 4, 28, 29 },   { 32, 0, 31, 32, 3, 4, 28, 29 },
    { 0, 0, 31, 32, 3, 4, 28, 29 },    { 0, 63, 45, 25, 5, 3, 40, 22 },   { 0, 89, 45, 38, 5, 9, 40, 28 },
    { 63, 1, 45, 25, 5, 3, 40, 22 },   { 63, 27, 45, 38, 5, 9, 40, 28 },  { 46, 66, 31, 28, 1, 1, 29, 27 },
    { 79, 66, 36, 28, 1, 2, 35, 27 },  { 50, 97, 26, 26, 2, 2, 24, 24 },  { 76, 97, 26, 26, 2, 2, 24, 24 },
    { 0, 0, 0, 0, 0, 0, 0, 0 },        { 109, 0, 34, 33, 5, 5, 28, 28 },  { 143, 0, 33, 33, 5, 5, 28, 28 },
    { 177, 0, 33, 33, 5, 5, 28, 28 },  { 147, 64, 30, 29, 1, 1, 28, 28 }, { 115, 64, 30, 29, 1, 1, 28, 28 },
    { 147, 33, 30, 29, 1, 1, 28, 28 }, { 115, 33, 30, 29, 1, 1, 28, 28 }, { 102, 97, 26, 26, 2, 2, 24, 24 },
    { 128, 97, 26, 26, 2, 2, 24, 24 }, { 181, 35, 26, 26, 3, 4, 22, 22 }, { 180, 61, 18, 16, 3, 2, 15, 14 },
    { 224, 94, 31, 32, 1, 2, 30, 31 }, { 192, 94, 31, 32, 1, 2, 30, 31 }, { 159, 94, 31, 31, 1, 2, 30, 31 },
    { 224, 63, 31, 32, 1, 2, 30, 31 }, { 180, 78, 18, 16, 3, 2, 15, 14 },
};

enum { kPlain, kPressed, kLit };

/* One tile into a box of a picture of mw x mh pixels (the tile keeps its
 * shape and sits in the middle): each pixel the average of what it covers,
 * the alpha weighted in, and where nothing opaque is under it the plain
 * average -- the edge colour the sheet carries there. */
void put_tile(std::vector<uint8_t>& m, uint32_t mw, uint32_t mh, const Sheet& sheet, const Tile& t, float bx0,
              float by0, float bx1, float by1, int mode)
{
    const float k =
        (bx1 - bx0) / (float)t.w < (by1 - by0) / (float)t.h ? (bx1 - bx0) / (float)t.w : (by1 - by0) / (float)t.h;
    const float dw = (float)t.w * k, dh = (float)t.h * k;
    const int ox = (int)((bx0 + bx1 - dw) / 2 + 0.5f), oy = (int)((by0 + by1 - dh) / 2 + 0.5f);
    const int w = (int)(dw + 0.5f), h = (int)(dh + 0.5f);
    if (w < 1 || h < 1) return;
    const float sx = (float)t.w / (float)w, sy = (float)t.h / (float)h;   /* sheet pixels a pixel */
    for (int j = 0; j < h; j++) {
        const float v0 = (float)j * sy, v1 = v0 + sy;
        for (int i = 0; i < w; i++) {
            const float u0 = (float)i * sx, u1 = u0 + sx;
            float a = 0, pr = 0, pg = 0, pb = 0, r = 0, g = 0, b = 0, area = 0;
            for (int y = (int)v0; y < t.h && (float)y < v1; y++) {
                const float wy = ((float)(y + 1) < v1 ? (float)(y + 1) : v1) - ((float)y > v0 ? (float)y : v0);
                for (int x = (int)u0; x < t.w && (float)x < u1; x++) {
                    const float wx = ((float)(x + 1) < u1 ? (float)(x + 1) : u1) - ((float)x > u0 ? (float)x : u0);
                    const uint8_t* s = &sheet.px[((size_t)(t.y + y) * sheet.w + (size_t)(t.x + x)) * 4];
                    const float wt = wx * wy;
                    area += wt;
                    a += wt * s[3];
                    pr += wt * s[0] * s[3];
                    pg += wt * s[1] * s[3];
                    pb += wt * s[2] * s[3];
                    r += wt * s[0];
                    g += wt * s[1];
                    b += wt * s[2];
                }
            }
            const int px = ox + i, py = oy + j;
            if (area <= 0 || px < 0 || py < 0 || px >= (int)mw || py >= (int)mh) continue;
            float c[4] = { a > 0 ? pr / a : r / area, a > 0 ? pg / a : g / area, a > 0 ? pb / a : b / area, a / area };
            if (mode == kPressed) {          /* the pale one the game shows as a button goes down */
                for (int q = 0; q < 3; q++) c[q] += (255.0f - c[q]) * 0.45f;
                c[3] *= 0.9f;
            } else if (mode == kLit) {       /* the D-pad's lit arms */
                c[0] *= 0.42f;
                c[2] *= 0.9f;
            }
            uint8_t* d = &m[((size_t)py * mw + (size_t)px) * 4];
            for (int q = 0; q < 4; q++) d[q] = (uint8_t)(c[q] < 0 ? 0 : c[q] > 255 ? 255 : c[q] + 0.5f);
        }
    }
}

/* The keyboard and mouse's atlas: the first key bound to each button in the
 * button's rectangles; `menu`: Cross and Circle are the menu keys, where
 * they are bound. Under s_mu. */
bool compose_keyboard(std::vector<uint8_t>& m, bool menu)
{
    Sheet sheet;
    if (!sheet.load(kPromptPng_keys, sizeof kPromptPng_keys)) return false;
    const uint32_t mw = kAtlasW * kMasterScale, mh = kAtlasH * kMasterScale;
    m.assign((size_t)mw * mh * 4, 0);
    const float S = (float)kMasterScale;
    /* a sprite's box, grown by gx and gy texels each way but never out of its cell */
    auto box = [&](int sprite, float gx, float gy, float* b) {
        const auto& s = kSprite[sprite];
        float x0 = s.x0 - gx, y0 = s.y0 - gy, x1 = s.x1 + gx, y1 = s.y1 + gy;
        if (x0 < 0.5f) x0 = 0.5f;
        if (y0 < 0.5f) y0 = 0.5f;
        if (x1 > s.cw - 0.5f) x1 = s.cw - 0.5f;
        if (y1 > s.ch - 0.5f) y1 = s.ch - 0.5f;
        b[0] = (s.cx + x0) * S;
        b[1] = (s.cy + y0) * S;
        b[2] = (s.cx + x1) * S;
        b[3] = (s.cy + y1) * S;
    };
    auto key = [&](int sprite, const char* name, float gx, float gy, int mode) {
        float b[4];
        box(sprite, gx, gy, b);
        if (const Tile* t = sheet.key(name)) put_tile(m, mw, mh, sheet, *t, b[0], b[1], b[2], b[3], mode);
    };
    /* four keys in a plus: up, down, left, right; `lit` a mask of them */
    auto plus = [&](int sprite, Dod3Bind up, float grow, int lit) {
        float b[4];
        box(sprite, grow, grow, b);
        const float k = (b[2] - b[0]) / 3, cx = (b[0] + b[2]) / 2, cy = (b[1] + b[3]) / 2;
        static const int dx[4] = { 0, 0, -1, 1 }, dy[4] = { -1, 1, 0, 0 };
        for (int d = 0; d < 4; d++)
            if (const Tile* t = sheet.key(dod3_kbm_key((Dod3Bind)(up + d)))) {
                const float x = cx + dx[d] * k, y = cy + dy[d] * k;
                put_tile(m, mw, mh, sheet, *t, x - k / 2, y - k / 2, x + k / 2, y + k / 2,
                         (lit >> d) & 1 ? kLit : kPlain);
            }
    };
    static const struct {
        Dod3Bind bind;
        int small, pressed, large;
    } face[4] = {
        { kBindCircle, 0, 16, 24 }, { kBindCross, 1, 17, 25 }, { kBindTriangle, 2, 18, 26 }, { kBindSquare, 3, 19, 27 }
    };
    for (const auto& f : face) {
        /* in a menu the mouse's buttons are the menus' own: the keys */
        const char* k = menu ? dod3_kbm_key_not_mouse(f.bind) : dod3_kbm_key(f.bind);
        if (menu && f.bind == kBindCross && dod3_kbm_key(kBindMenuConfirm)) k = dod3_kbm_key(kBindMenuConfirm);
        if (menu && f.bind == kBindCircle && dod3_kbm_key(kBindMenuBack)) k = dod3_kbm_key(kBindMenuBack);
        key(f.small, k, 2.5f, 0, kPlain);      /* a wide key may use the cell's width */
        key(f.pressed, k, 1, 0, kPressed);
        key(f.large, k, 1, 0, kPlain);
    }
    key(4, dod3_kbm_key(kBindL1), 0, 2, kPlain);
    key(5, dod3_kbm_key(kBindL2), 0, 2, kPlain);
    key(6, dod3_kbm_key(kBindR1), 0, 2, kPlain);
    key(7, dod3_kbm_key(kBindR2), 0, 2, kPlain);
    key(8, dod3_kbm_key(kBindStart), 0, 0, kPlain);
    key(9, dod3_kbm_key(kBindSelect), 0, 0, kPlain);
    plus(10, kBindMoveUp, 1, 0);
    if (dod3_kbm_mouse_look())
        key(11, "MouseMove", 1, 1, kPlain);
    else
        plus(11, kBindLookUp, 1, 0);
    plus(13, kBindUp, 2, 0);
    plus(14, kBindUp, 2, 1 | 2);
    plus(15, kBindUp, 2, 4 | 8);
    key(20, dod3_kbm_solo_key(kBindL3, kBindR3), 1, 1, kPlain);
    key(21, dod3_kbm_solo_key(kBindR3, kBindL3), 1, 1, kPlain);
    key(22, "Star", 0, 0, kPlain);
    key(23, "Registered", 0, 0, kPlain);
    key(28, "Copyright", 0, 0, kPlain);
    return true;
}

Tile pad_tile(int sprite)
{
    const auto& r = kSprite[sprite];
    constexpr int k = (int)kMasterScale;
    return {r.cx * k, r.cy * k, r.cw * k, r.ch * k};
}

void compose_pad(std::vector<uint8_t>& m, uint32_t w, uint32_t h, int set, const dod3pad::Map& map)
{
    constexpr int sprites[] = {9, 20, 21, 8, -1, -1, -1, -1, 5, 7, 4, 6, 2, 0, 1, 3};
    auto clear = [&](Tile t) {
        for (int y = t.y; y < t.y + t.h; ++y)
            memset(&m[((size_t)y * w + t.x) * 4], 0, t.w * 4);
    };
    // The PS3 has the same face and shoulder symbols but a triangle
    // and a rectangle in place of Options and Share.
    if (style(set) == kOriginal) {
        for (int i : {8, 9}) {
            const Tile t = pad_tile(i);
            clear(t);
            for (int y = -30; y <= 30; ++y)
                for (int x = -39; x <= 39; ++x)
                    if (i == 9 || x <= 39 - abs(y) * 2.6f)
                        memset(&m[((size_t)(t.y + t.h / 2 + y) * w + t.x + t.w / 2 + x) * 4], 255, 4);
        }
    }
    Sheet src, arrows;
    src.px = m;
    src.w = w;
    src.h = h;
    auto draw = [&](int b, Tile dst, int mode) {
        int sprite = sprites[b];
        if (sprite < 0) {
            if (arrows.px.empty() && !arrows.load(kPromptPng_keys, sizeof kPromptPng_keys)) return;
            if (const auto* t = arrows.key(dod3pad::buttons[b]))
                put_tile(m, w, h, arrows, *t, dst.x, dst.y, dst.x + dst.w, dst.y + dst.h, mode);
        } else {
            put_tile(m, w, h, src, pad_tile(sprite), dst.x, dst.y, dst.x + dst.w, dst.y + dst.h, mode);
        }
    };
    bool dpad = false;
    for (int b = 0; b < 16; ++b) {
        if (map.physical[b] == b) continue;
        if (sprites[b] < 0) { dpad = true; continue; }
        for (int offset : {0, 16, 24}) {
            if (offset && b < 12) continue;
            Tile dst = pad_tile(sprites[b] + offset);
            clear(dst);
            draw(map.physical[b], dst, offset == 16 ? kPressed : kPlain);
        }
    }
    if (!dpad) return;
    for (int i = 13; i <= 15; ++i) {
        const Tile t = pad_tile(i);
        clear(t);
        const int k = std::min(t.w, t.h) / 3;
        constexpr int dx[] = {1,2,1,0}, dy[] = {0,1,2,1};
        for (int d = 0; d < 4; ++d)
            draw(map.physical[d+4], {t.x + dx[d]*k, t.y + dy[d]*k, k, k},
                 i == 14 + d % 2 ? kLit : kPlain);
    }
}

/* The set's atlas at four times the game's, RGBA: the PNG, or the keyboard's
 * made from the bindings. Under s_mu. */
const std::vector<uint8_t>* atlas_master(int set)
{
    std::vector<uint8_t>& m = s_master[set];
    if (!m.empty()) return &m;
    if (s_master_bad[set]) return nullptr;
    uint32_t w = kAtlasW * kMasterScale, h = kAtlasH * kMasterScale;
    const bool ok = keyboard_set(set) && dod3_kbm_present()
                        ? compose_keyboard(m, set == kKeyboardMenu)
                        : kSet[style(set)].png && png_rgba(kSet[style(set)].png, kSet[style(set)].png_bytes, m, w, h);
    if (!ok || w != kAtlasW * kMasterScale || h != kAtlasH * kMasterScale) {
        fprintf(stderr, "[prompts] the %s atlas does not decode\n", kSet[style(set)].name);
        m.clear();
        s_master_bad[set] = true;
        return nullptr;
    }
    if (const auto* map = dod3pad::profile(family(set))) compose_pad(m, w, h, set, *map);
    return &m;
}

/* ---- the worded prompts ---- */

/* The key a sentence names for Start: Enter when it is one of Start's keys,
 * else the first bound to it (the atlas's Start glyph is always the first:
 * Esc for the pause menu). NULL when none is. */
const char* start_key()
{
    return dod3_kbm_bound(kBindStart, "Enter") ? "Enter" : dod3_kbm_key(kBindStart);
}

/* The set's sentence for one of the game's worded textures, at four times
 * the texture's size: its tile out of the set's sheet, and for the keyboard
 * the cap of a key bound to Start (start_key) in the sentence's gap. The
 * title's texture also holds the white the title's flash is drawn with, past
 * its line. Under s_mu. */
bool make_words(const Target& t, int set, std::vector<uint8_t>& m)
{
    if (keyboard_set(set) && !dod3_kbm_present()) return false;   /* no bindings to show: the game's own stays */
    if (s_words_set != set) {
        s_words_set = -1;
        const auto* map = dod3pad::profile(family(set));
        const auto& words = kSet[map && map->physical[3] != 3 ? kKeyboard : style(set)];
        if (!s_words.load(words.words, words.words_bytes)) return false;
        s_words_set = set;
    }
    const Tile* tile = s_words.find(t.tile);
    if (!tile) return false;
    const uint32_t mw = t.w * kMasterScale, mh = t.h * kMasterScale;
    m.assign((size_t)mw * mh * 4, 0);
    const uint32_t cw = (uint32_t)tile->w < mw ? (uint32_t)tile->w : mw,
                   ch = (uint32_t)tile->h < mh ? (uint32_t)tile->h : mh;
    for (uint32_t y = 0; y < ch; y++)
        memcpy(&m[(size_t)y * mw * 4], &s_words.px[((size_t)(tile->y + y) * s_words.w + tile->x) * 4], (size_t)cw * 4);
    if (t.h == 32)   /* font_start: columns 480 to 511 are white */
        for (uint32_t y = 0; y < mh; y++)
            memset(&m[((size_t)y * mw + 480 * kMasterScale) * 4], 0xFF, (size_t)32 * kMasterScale * 4);
    if (const Tile* slot = s_words.find(std::string("slot_") + t.tile)) {
        Sheet keys;
        if (family(set)) {
            const auto* atlas = atlas_master(set);
            if (!atlas) return false;
            keys.px = *atlas;
            keys.w = kAtlasW * kMasterScale;
            keys.h = kAtlasH * kMasterScale;
            int x = slot->x - tile->x, y = slot->y - tile->y;
            put_tile(m, mw, mh, keys, pad_tile(8), x, y, x + slot->w, y + slot->h, kPlain);
            return true;
        }
        if (!keys.load(kPromptPng_keys, sizeof kPromptPng_keys)) return false;
        if (const Tile* cap = keys.key(start_key()))
            put_tile(m, mw, mh, keys, *cap, (float)(slot->x - tile->x), (float)(slot->y - tile->y),
                     (float)(slot->x - tile->x + slot->w), (float)(slot->y - tile->y + slot->h), kPlain);
    }
    return true;
}

/* ---- the game's pictures with the set's glyphs laid over ---- */

/* A DXT5 picture's texels, RGBA. */
void dxt5_rgba(const uint8_t* src, uint32_t w, uint32_t h, std::vector<uint8_t>& out)
{
    out.assign((size_t)w * h * 4, 0);
    for (uint32_t by = 0; by < h / 4; by++)
        for (uint32_t bx = 0; bx < w / 4; bx++, src += 16) {
            uint8_t a[8] = { src[0], src[1] };
            if (a[0] > a[1]) {
                for (int i = 1; i < 7; i++) a[i + 1] = (uint8_t)(((7 - i) * a[0] + i * a[1]) / 7);
            } else {
                for (int i = 1; i < 5; i++) a[i + 1] = (uint8_t)(((5 - i) * a[0] + i * a[1]) / 5);
                a[6] = 0;
                a[7] = 255;
            }
            uint64_t abits = 0;
            for (int i = 0; i < 6; i++) abits |= (uint64_t)src[2 + i] << (8 * i);
            const uint32_t c0 = (uint32_t)src[8] | (uint32_t)src[9] << 8,
                           c1 = (uint32_t)src[10] | (uint32_t)src[11] << 8;
            uint8_t c[4][3];
            const uint32_t pair[2] = { c0, c1 };
            for (int i = 0; i < 2; i++) {
                const uint32_t r = pair[i] >> 11 & 31, g = pair[i] >> 5 & 63, b = pair[i] & 31;
                c[i][0] = (uint8_t)(r << 3 | r >> 2);
                c[i][1] = (uint8_t)(g << 2 | g >> 4);
                c[i][2] = (uint8_t)(b << 3 | b >> 2);
            }
            for (int q = 0; q < 3; q++) {
                c[2][q] = (uint8_t)((2 * c[0][q] + c[1][q]) / 3);
                c[3][q] = (uint8_t)((c[0][q] + 2 * c[1][q]) / 3);
            }
            const uint32_t bits =
                (uint32_t)src[12] | (uint32_t)src[13] << 8 | (uint32_t)src[14] << 16 | (uint32_t)src[15] << 24;
            for (int i = 0; i < 16; i++) {
                uint8_t* d = &out[((size_t)(by * 4 + (uint32_t)(i >> 2)) * w + bx * 4 + (uint32_t)(i & 3)) * 4];
                const uint8_t* col = c[bits >> (2 * i) & 3];
                d[0] = col[0];
                d[1] = col[1];
                d[2] = col[2];
                d[3] = a[abits >> (3 * i) & 7];
            }
        }
}

/* The picture s times larger, each pixel between its texels as the GPU's
 * filter would have it. */
void enlarge(const std::vector<uint8_t>& src, uint32_t w, uint32_t h, uint32_t s, std::vector<uint8_t>& out)
{
    if (s <= 1) {
        out = src;
        return;
    }
    const uint32_t ow = w * s, oh = h * s;
    out.resize((size_t)ow * oh * 4);
    for (uint32_t y = 0; y < oh; y++) {
        float fy = ((float)y + 0.5f) / (float)s - 0.5f;
        if (fy < 0) fy = 0;
        const uint32_t y0 = (uint32_t)fy, y1 = y0 + 1 < h ? y0 + 1 : h - 1;
        const float ty = fy - (float)y0;
        for (uint32_t x = 0; x < ow; x++) {
            float fx = ((float)x + 0.5f) / (float)s - 0.5f;
            if (fx < 0) fx = 0;
            const uint32_t x0 = (uint32_t)fx, x1 = x0 + 1 < w ? x0 + 1 : w - 1;
            const float tx = fx - (float)x0;
            const uint8_t* p00 = &src[((size_t)y0 * w + x0) * 4];
            const uint8_t* p01 = &src[((size_t)y0 * w + x1) * 4];
            const uint8_t* p10 = &src[((size_t)y1 * w + x0) * 4];
            const uint8_t* p11 = &src[((size_t)y1 * w + x1) * 4];
            uint8_t* d = &out[((size_t)y * ow + x) * 4];
            for (int q = 0; q < 4; q++) {
                const float top = p00[q] + (p01[q] - p00[q]) * tx, bot = p10[q] + (p11[q] - p10[q]) * tx;
                d[q] = (uint8_t)(top + (bot - top) * ty + 0.5f);
            }
        }
    }
}

/* One thing laid over a picture of mw x mh pixels, s of them a texel; the
 * set's atlas for a glyph. */
void lay(std::vector<uint8_t>& m, uint32_t mw, uint32_t mh, float s, const Lay& l, float ox, float oy,
         const std::vector<uint8_t>& atlas)
{
    const float cx = (l.x + ox) * s, cy = (l.y + oy) * s;
    const uint8_t col[4] = { l.r, l.g, l.b, l.a };
    auto clampi = [](float v, uint32_t hi) { return v<0 ? 0 : v>(float) hi ? (int)hi : (int)v; };
    if (l.what == kDisc) {   /* its colour in place of what is there, the rim eased in */
        const float r = l.w * s;
        for (int y = clampi(cy - r - 1, mh); y < clampi(cy + r + 2, mh); y++)
            for (int x = clampi(cx - r - 1, mw); x < clampi(cx + r + 2, mw); x++) {
                const float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
                float cov = r - sqrtf(dx * dx + dy * dy) + 0.5f;
                if (cov <= 0) continue;
                if (cov > 1) cov = 1;
                uint8_t* d = &m[((size_t)y * mw + (size_t)x) * 4];
                for (int q = 0; q < 4; q++) d[q] = (uint8_t)((float)d[q] + ((float)col[q] - (float)d[q]) * cov + 0.5f);
            }
        return;
    }
    if (l.what == kBox) {
        for (int y = clampi(cy - l.h * s / 2 + 0.5f, mh); y < clampi(cy + l.h * s / 2 + 0.5f, mh); y++)
            for (int x = clampi(cx - l.w * s / 2 + 0.5f, mw); x < clampi(cx + l.w * s / 2 + 0.5f, mw); x++)
                memcpy(&m[((size_t)y * mw + (size_t)x) * 4], col, 4);
        return;
    }
    /* A glyph: the sprite's box out of the atlas, with what is round it as
     * far as (gx, gy) but never out of its cell, drawn l.h texels tall over
     * what is there. */
    const auto& sp = kSprite[l.sprite];
    float x0 = sp.x0 - l.gx, y0 = sp.y0 - l.gy, x1 = sp.x1 + l.gx, y1 = sp.y1 + l.gy;
    if (x0 < 0.5f) x0 = 0.5f;
    if (y0 < 0.5f) y0 = 0.5f;
    if (x1 > sp.cw - 0.5f) x1 = sp.cw - 0.5f;
    if (y1 > sp.ch - 0.5f) y1 = sp.ch - 0.5f;
    const float M = (float)kMasterScale;
    const float au0 = (sp.cx + x0) * M, av0 = (sp.cy + y0) * M, au1 = (sp.cx + x1) * M, av1 = (sp.cy + y1) * M;
    const float k = l.h / (y1 - y0);          /* the picture's texels an atlas texel */
    const float step = M / (k * s);           /* the atlas's pixels a pixel of the picture */
    const float dx0 = cx - (x1 - x0) * k * s / 2, dy0 = cy - l.h * s / 2;
    const uint32_t aw = kAtlasW * kMasterScale;
    for (int y = clampi(floorf(dy0), mh); y < clampi(ceilf(dy0 + l.h * s), mh); y++)
        for (int x = clampi(floorf(dx0), mw); x < clampi(ceilf(dx0 + (x1 - x0) * k * s), mw); x++) {
            /* the pixel's square in the atlas, kept to the glyph's rectangle */
            float u0 = au0 + ((float)x - dx0) * step, v0 = av0 + ((float)y - dy0) * step, u1 = u0 + step,
                  v1 = v0 + step;
            if (u0 < au0) u0 = au0;
            if (v0 < av0) v0 = av0;
            if (u1 > au1) u1 = au1;
            if (v1 > av1) v1 = av1;
            float a = 0, pr = 0, pg = 0, pb = 0;
            for (int v = (int)v0; (float)v < v1; v++) {
                const float wy = ((float)(v + 1) < v1 ? (float)(v + 1) : v1) - ((float)v > v0 ? (float)v : v0);
                for (int u = (int)u0; (float)u < u1; u++) {
                    const float wx = ((float)(u + 1) < u1 ? (float)(u + 1) : u1) - ((float)u > u0 ? (float)u : u0);
                    const uint8_t* p = &atlas[((size_t)v * aw + (size_t)u) * 4];
                    const float wt = wx * wy * p[3];
                    a += wt;
                    pr += wt * p[0];
                    pg += wt * p[1];
                    pb += wt * p[2];
                }
            }
            if (a <= 0) continue;
            float sa = a / (step * step * 255.0f);   /* what the glyph covers of the pixel */
            if (sa > 1.0f) sa = 1.0f;
            const float src[3] = { pr / a, pg / a, pb / a };
            uint8_t* d = &m[((size_t)y * mw + (size_t)x) * 4];
            const float da = (float)d[3] / 255.0f * (1.0f - sa), oa = sa + da;
            for (int q = 0; q < 3; q++) d[q] = (uint8_t)((src[q] * sa + (float)d[q] * da) / oa + 0.5f);
            d[3] = (uint8_t)(oa > 1.0f ? 255 : oa * 255.0f + 0.5f);
        }
}

/* One of the game's pictures, as its bytes were handed over, with the set's
 * buttons laid over the ones drawn into it: s times its size. Under s_mu. */
bool make_picture(const Target& t, int set, const uint8_t* dxt, uint32_t s, std::vector<uint8_t>& m)
{
    /* the pictures show the buttons' uses in play: the play keys */
    const std::vector<uint8_t>* atlas = atlas_master(set == kKeyboardMenu ? kKeyboard : set);
    if (!atlas) return false;
    std::vector<uint8_t> own;
    dxt5_rgba(dxt, t.w, t.h, own);
    enlarge(own, t.w, t.h, s, m);
    for (int i = 0; i < t.nlays; i++) lay(m, t.w * s, t.h * s, (float)s, t.lays[i], t.ox, t.oy, *atlas);
    return true;
}

/* ---- the answers ---- */

/* RGBA of mw x mh pixels as guest A8R8G8B8, f x f of them a texel: averaged
 * with the alpha weighted in. A texel with nothing opaque under it keeps the
 * plain average, the edge colour the picture carries there for the bilinear
 * taps that reach it. */
void to_guest(const std::vector<uint8_t>& m, uint32_t mw, uint32_t mh, uint32_t f, std::vector<uint8_t>& out)
{
    const uint32_t w = mw / f, h = mh / f;
    out.resize((size_t)w * h * 4);
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            uint32_t sa = 0, pr = 0, pg = 0, pb = 0, r = 0, g = 0, b = 0;
            for (uint32_t j = 0; j < f; j++)
                for (uint32_t i = 0; i < f; i++) {
                    const uint8_t* s = &m[((size_t)(y * f + j) * mw + (x * f + i)) * 4];
                    sa += s[3];
                    pr += s[0] * s[3];
                    pg += s[1] * s[3];
                    pb += s[2] * s[3];
                    r += s[0];
                    g += s[1];
                    b += s[2];
                }
            uint8_t* d = &out[((size_t)y * w + x) * 4];
            d[0] = (uint8_t)(sa / (f * f));
            d[1] = (uint8_t)(sa ? pr / sa : r / (f * f));
            d[2] = (uint8_t)(sa ? pg / sa : g / (f * f));
            d[3] = (uint8_t)(sa ? pb / sa : b / (f * f));
        }
}

/* The set's stand-in for a target at 1, 2 or 4 times the game's texture
 * (`bytes`: the game's own, for a picture). Under s_mu. */
const std::vector<uint8_t>* texels(int ti, int set, uint32_t scale, const uint8_t* bytes)
{
    const Target& t = kTarget[ti];
    const int slot = scale >= 4 ? 2 : scale >= 2 ? 1 : 0;
    std::vector<uint8_t>& out = s_texels[ti][set][slot];
    if (!out.empty()) return &out;
    if (s_bad[ti][set]) return nullptr;
    const uint32_t f = kMasterScale >> slot;   /* master pixels a texel of the answer, each way */
    bool ok = false;
    if (t.kind == kAtlas) {
        if (const std::vector<uint8_t>* m = atlas_master(set)) {
            to_guest(*m, t.w * kMasterScale, t.h * kMasterScale, f, out);
            ok = true;
        }
    } else if (t.kind == kWords) {
        std::vector<uint8_t> m;
        if ((ok = make_words(t, set, m))) to_guest(m, t.w * kMasterScale, t.h * kMasterScale, f, out);
    } else {
        std::vector<uint8_t> m;
        if ((ok = make_picture(t, set, bytes, 1u << slot, m))) to_guest(m, t.w << slot, t.h << slot, 1, out);
    }
    if (!ok) {
        if (t.kind != kAtlas) fprintf(stderr, "[prompts] no %s stand-in for %s\n", kSet[style(set)].name, t.name);
        out.clear();
        s_bad[ti][set] = true;
        return nullptr;
    }
    if (s_log) fprintf(stderr, "[prompts] %s: the %s one, %ux%u\n", t.name, kSet[style(set)].name, t.w << slot, t.h << slot);
    return &out;
}

int standin(void*, uint32_t fmt, uint32_t w, uint32_t h, uint32_t levels, const uint8_t* bytes, uint32_t span,
            rsx_texture_standin* out)
{
    (void)levels;
    const int set = s_set.load(std::memory_order_relaxed);
    if (set == kOriginal) return 0;
    if ((fmt & 0x9Fu) != 0x88u || span != w * h) return 0;   /* DXT5 with one level */
    bool sized = false;
    for (const Target& t : kTarget) sized |= t.w == w && t.h == h;
    if (!sized) return 0;
    const uint64_t hash = fnv1a64(bytes, span);
    int ti = -1;
    for (int i = 0; i < kTargets; i++)
        if (kTarget[i].w == w && kTarget[i].h == h && kTarget[i].hash == hash) ti = i;
    if (ti < 0) {
        if (s_log >= 2) {
            static std::mutex mu;
            static std::set<uint64_t> seen;
            std::lock_guard<std::mutex> lk(mu);
            if (seen.insert(hash).second)
                fprintf(stderr, "[prompts] a %ux%u DXT5 texture of hash 0x%016llX has no stand-in\n", w, h,
                        (unsigned long long)hash);
        }
        return 0;
    }
    const Target& t = kTarget[ti];
    /* a DualShock 4's and a DualSense's buttons are the ones in the pictures */
    if (t.kind == kPicture && (set == kPs4 || set == kPs5)) return 0;
    uint32_t scale = (uint32_t)s_scale.load(std::memory_order_relaxed);
    if (scale > t.top) scale = t.top;
    std::lock_guard<std::mutex> lk(s_mu);
    const std::vector<uint8_t>* tex = texels(ti, set, scale, bytes);
    if (!tex) return 0;
    scale = scale >= 4 ? 4 : scale >= 2 ? 2 : 1;
    out->bytes = tex->data();
    out->fmt = 0x85u | 0x20u;   /* CELL_GCM_TEXTURE_A8R8G8B8, linear rows */
    out->w = t.w * scale;
    out->h = t.h * scale;
    out->levels = 1;
    out->pitch = out->w * 4;
    return 1;
}

/* The set DOD3_PROMPTS asks for; unset or unknown, the one for player 1's pad. */
std::atomic<int> s_requested{ -1 };
std::atomic<int> s_requested_scale{ 1 };
int wanted_set(int kind)
{
    const int i = s_requested.load();
    if (i >= 0) return i == kKeyboard && dod3_kbm_menu_keys() ? kKeyboardMenu : i;
#ifdef __ANDROID__
    /* The on-screen pad is a DualShock 3 to the player: its buttons are the
     * PlayStation ones, so the game keeps its own art. Its input reaches the
     * game through the host's keyboard fallback, which leaves the kind NONE
     * whenever the pad was touched last. A real pad still names itself while
     * it is the one in use. */
    if (kind == PAD_NONE && tp_controls_shown()) return kOriginal;
#endif
    switch (kind) {
    case PAD_PS3: return kOriginal;
    case PAD_PS4: return kPs4;
    case PAD_PS5: return kPs5;
    case PAD_SWITCH: return kSwitch;
    case PAD_XBOX:
    case PAD_OTHER: return kXbox;   /* what a pad of no known family is laid out as */
    default:   /* nothing plugged in, or the keyboard touched last: the keys */
        return !dod3_kbm_present() ? kOriginal : dod3_kbm_menu_keys() ? kKeyboardMenu : kKeyboard;
    }
}

/* ---- the lines of text that name a control in words ---- */

#ifdef DOD3_FN_MESSAGE_GET_STRING

/* A line is the game's string: its letters, 5 for a new line, and 1 then a
 * number for a button's glyph (Sqex03GameHUDBase.DrawPictogram: 5 the D-pad,
 * 7 START, 10 L3, 13 R3, 14 the left stick, 15 the right one). In a rule's
 * new words U+E000 is the Start button's name on the set (the key bound to
 * it on the keyboard), U+E001 and U+E002 the keys bound to the D-pad's up
 * and down, and U+E003 the key that presses L3 and R3 at once (Intoner
 * Mode); a rule that needs a key no button is bound to is left out. */
enum { kAnySet = 1, kPads = 2, kKeys = 4, kWhole = 8 };
const struct Rule {
    const char16_t* from;
    const char16_t* to;
    int when;   /* the sets it is for; kWhole: only a line that is these words and no more */
} kRule[] = {
    /* English: title_menu 5; mission_tips 7 and 23; Tutorial 3, 19, 21, 23, 65 and 97 */
    { u"Press the START Button", u"Press the \uE000 Button", kPads | kWhole },
    { u"Press the START Button", u"Press \uE000", kKeys | kWhole },
    { u"the START button", u"\x01\x07", kAnySet },
    { u"the up button", u"the \uE001 key", kKeys },
    { u"the down button", u"the \uE002 key", kKeys },
    { u"the left stick", u"\x01\x0E", kKeys },
    { u"the right stick", u"\x01\x0F", kKeys },
    { u"the button that corresponds", u"the key that corresponds", kKeys },
    { u"the attack\x05"
      u"button",
      u"the attack\x05key", kKeys },
    /* Intoner Mode, L3 and R3 at once: Tutorial and mission_tips */
    { u"\x01\x0A + \x01\x0D", u"\uE003", kKeys },
    { u"\x01\x0A and \x01\x0D simultaneously to activate Intoner Mode.\x05"
      u"Press them again",
      u"\uE003 to activate Intoner Mode.\x05Press it again", kKeys },
    /* French: title_menu 5; mission_tips 7; Tutorial 19, 21, 23, 65 and 97 */
    { u"Appuyez sur START", u"Appuyez sur \uE000", kAnySet | kWhole },
    { u"de la\x05touche START", u"de\x05\x01\x07", kAnySet },
    { u"du joystick gauche", u"de \x01\x0E", kKeys },
    { u"le joystick gauche", u"\x01\x0E", kKeys },
    { u" le\x05joystick droit", u"\x05\x01\x0F", kKeys },
    { u"\x01\x0A et \x01\x0D pour activer le\x05Mode Invoqueuse. Pour le quitter, appuyez de\x05"
      u"nouveau sur ces touches.",
      u"\uE003 pour activer le\x05Mode Invoqueuse. Pour le quitter, appuyez de\x05nouveau sur cette touche.", kKeys },
    { u"en m\u00EAme temps sur \x01\x0A et \x01\x0D pour activer\x05"
      u"ce mode. Utilisez ces m\u00EAmes touches",
      u"sur \uE003 pour activer\x05"
      u"ce mode. Utilisez cette m\u00EAme touche", kKeys },
    { u"\x01\x0A et \x01\x0D en m\u00EAme temps pour activer\x05"
      u"ce mode. Utilisez ces m\u00EAmes touches",
      u"\uE003 pour activer\x05"
      u"ce mode. Utilisez cette m\u00EAme touche", kKeys },
};

bool s_text = true;   /* DOD3_PROMPTS_TEXT=0: the text as the game has it */

const uint32_t kLongest = 1024;   /* letters: a longer line is not looked at */

/* Whether a line may have a rule's words in it: each rule's have "START",
 * "utton", "stick" or L3's glyph. Nearly every line the game fetches has
 * none. */
bool may_match(const char16_t* p, uint32_t n)
{
    for (uint32_t i = 1; i < n; i++)
        if (p[i - 1] == 1 && p[i] == 10) return true;
    for (uint32_t i = 4; i < n; i++) {
        const char16_t c = p[i];
        if (c != u'T' && c != u'n' && c != u'k') continue;
        const char16_t* w = c == u'T' ? u"STAR" : c == u'n' ? u"utto" : u"stic";
        if (p[i - 4] == w[0] && p[i - 3] == w[1] && p[i - 2] == w[2] && p[i - 1] == w[3]) return true;
    }
    return false;
}

/* A rule's new words for the set; false when a key it names is not bound. */
bool rule_words(const Rule& r, int set, std::u16string& out)
{
    out.clear();
    for (const char16_t* p = r.to; *p; p++) {
        if (*p < 0xE000 || *p > 0xE003) {
            out += *p;
            continue;
        }
        if (*p == 0xE000 && kSet[style(set)].start) {
            const auto* map = dod3pad::profile(family(set));
            if (map && map->physical[3] != 3) {
                const int kinds[] = {PAD_PS3, PAD_PS4, PAD_PS5, PAD_XBOX, PAD_SWITCH};
                const char* label = dod3pad::label(kinds[style(set)], map->physical[3]);
                while (*label) out += *label++;
            } else out += kSet[style(set)].start;
            continue;
        }
        const char* key = *p == 0xE000   ? start_key()
                          : *p == 0xE003 ? dod3_kbm_intoner_key()
                                         : dod3_kbm_key(*p == 0xE001 ? kBindUp : kBindDown);
        if (!key || !*key) return false;
        for (; *key; key++) out += (char16_t)(unsigned char)*key;
    }
    return true;
}

/* The line with the set's words; false when it has none of a rule's. */
bool reword(std::u16string& t, int set)
{
    size_t len = t.size();   /* without the zeros a message's letters end with */
    while (len && !t[len - 1]) len--;
    if (len < 13) return false;
    bool changed = false;
    std::u16string with;
    for (const Rule& r : kRule) {
        if (!(r.when & kAnySet) && !(r.when & (keyboard_set(set) ? kKeys : kPads))) continue;
        const std::u16string_view from(r.from);
        if (r.when & kWhole) {
            if (len != from.size() || t.compare(0, len, from) || !rule_words(r, set, with)) continue;
            t.replace(0, len, with);
            len = with.size();
            changed = true;
            continue;
        }
        for (size_t at = t.find(from); at != std::u16string::npos && at < len; at = t.find(from, at)) {
            if (!rule_words(r, set, with)) break;
            t.replace(at, from.size(), with);
            len = len - from.size() + with.size();
            at += with.size();
            changed = true;
        }
    }
    if (changed && s_log) {
        static std::mutex mu;
        static std::set<std::u16string> seen;
        std::lock_guard<std::mutex> lk(mu);
        if (seen.insert(t).second) {
            std::string shown;
            for (size_t i = 0; i < len; i++) {
                char one[8];
                if (t[i] >= 0x20 && t[i] < 0x7F)
                    snprintf(one, sizeof one, "%c", (char)t[i]);
                else
                    snprintf(one, sizeof one, "<%u>", (unsigned)t[i]);
                shown += one;
            }
            fprintf(stderr, "[prompts] a line for the %s set: %s\n", kSet[style(set)].name, shown.c_str());
        }
    }
    return changed;
}

uint32_t app_realloc(ppu_context* ctx, uint32_t p, uint32_t size)
{
    ctx->gpr[3] = p;
    ctx->gpr[4] = size;
    ctx->gpr[5] = 8;
    DOD3_FN_APP_REALLOC(ctx);
    dod3_drain(ctx);
    return (uint32_t)ctx->gpr[3];
}

/* USqex03DataMessage::GetString(FString& out, int index): out is the
 * message's line, a string of 16-bit letters in storage of its own (data,
 * count with the zero, room). */
void hook_get_string(ppu_context* ctx)
{
    const uint32_t out = (uint32_t)ctx->gpr[3];
    DOD3_FN_MESSAGE_GET_STRING(ctx);
    dod3_drain(ctx);
    const int set = s_set.load(std::memory_order_relaxed);
    if (set == kOriginal || !out) return;
    uint32_t data = vm_read32(out);
    const uint32_t num = vm_read32(out + 4);
    if (!data || num < 14 || num > kLongest) return;
    char16_t line[kLongest];
    for (uint32_t i = 0; i + 1 < num; i++) line[i] = (char16_t)vm_read16(data + 2 * i);
    if (!may_match(line, num - 1)) return;
    std::u16string t(line, num - 1);
    if (!reword(t, set)) return;
    const uint64_t lr = ctx->lr, r2 = ctx->gpr[2], r3 = ctx->gpr[3];
    const uint32_t n = (uint32_t)t.size() + 1;
    if (n > vm_read32(out + 8)) {
        data = app_realloc(ctx, data, n * 2);
        vm_write32(out, data);
        vm_write32(out + 8, n);
    }
    for (uint32_t i = 0; i + 1 < n; i++) vm_write16(data + 2 * i, (uint16_t)t[i]);
    vm_write16(data + 2 * (n - 1), 0);
    vm_write32(out + 4, n);
    ctx->lr = lr;
    ctx->gpr[2] = r2;
    ctx->gpr[3] = r3;
}

/* USqex03DataMessage::GetMessageData(FMessageData& out, int index): the
 * message's record, with its letters as an array of ints at +0x20 (data,
 * count, room), in storage of its own. */
void hook_get_message_data(ppu_context* ctx)
{
    const uint32_t out = (uint32_t)ctx->gpr[3];
    DOD3_FN_MESSAGE_GET_DATA(ctx);
    dod3_drain(ctx);
    const int set = s_set.load(std::memory_order_relaxed);
    if (set == kOriginal || !out) return;
    uint32_t data = vm_read32(out + 0x20);
    const uint32_t num = vm_read32(out + 0x24);
    if (!data || num < 13 || num > kLongest) return;
    char16_t line[kLongest];
    for (uint32_t i = 0; i < num; i++) {
        const uint32_t c = vm_read32(data + 4 * i);
        if (c > 0xFFFFu) return;
        line[i] = (char16_t)c;
    }
    if (!may_match(line, num)) return;
    std::u16string t(line, num);
    if (!reword(t, set)) return;
    const uint64_t lr = ctx->lr, r2 = ctx->gpr[2], r3 = ctx->gpr[3];
    const uint32_t n = (uint32_t)t.size();
    if (n > vm_read32(out + 0x28)) {
        data = app_realloc(ctx, data, n * 4);
        vm_write32(out + 0x20, data);
        vm_write32(out + 0x28, n);
    }
    for (uint32_t i = 0; i < n; i++) vm_write32(data + 4 * i, (uint32_t)t[i]);
    vm_write32(out + 0x24, n);
    ctx->lr = lr;
    ctx->gpr[2] = r2;
    ctx->gpr[3] = r3;
}

#endif /* DOD3_FN_MESSAGE_GET_STRING */

} // namespace

void dod3_prompts_poll(bool now)
{
    static std::atomic<uint64_t> next{ 0 };
    const uint64_t t = dod3_now_us();
    if (!now && t < next.load(std::memory_order_relaxed)) return;
    next.store(t + 250000, std::memory_order_relaxed);

    /* Only boot and the settings writer refresh the environment snapshot.
     * Periodic input polling must not hold a pointer across a settings edit. */
    if (now) {
        int choice = -1;
        if (const char* value = getenv("DOD3_PROMPTS"))
            for (int i = 0; i < kStyles; ++i)
                if (!strcmp(value, kSet[i].value)) { choice = i; break; }
        const char* value = getenv("RSX_SCALE");
        const double rs = value ? atof(value) : 1.0;
        s_requested_scale.store(rs > 2.0 ? 4 : rs > 1.0 ? 2 : 1);
        s_requested.store(choice);
    }
    const int kind = cellPad_host_kind(0);
    int set = mapped(wanted_set(kind), kind);
    static const int cycle = [] {
        const char* e = getenv("DOD3_PROMPTS_CYCLE");
        return e ? atoi(e) : 0;
    }();
    if (cycle > 0) set = (int)(t / 1000000ull / (uint64_t)cycle % kStyles);

    /* The textures are sampled without mip levels: no larger than the
     * picture they are drawn into needs. */
    const int scale = s_requested_scale.load();

    if (set == s_set.load() && scale == s_scale.load()) return;
    const bool said = set != s_set.load();
    s_set.store(set);
    s_scale.store(scale);
    rsx_draw_engine_texture_standins_changed();
    if (said) fprintf(stderr, "[prompts] button prompts: %s\n", kSet[style(set)].name);
}

bool dod3_png_rgba(const uint8_t* png, size_t n, std::vector<uint8_t>& out, uint32_t& w, uint32_t& h,
                   std::string* tiles)
{ return png_rgba(png, n, out, w, h, tiles); }

void dod3_prompts_install()
{
    if (const char* e = getenv("DOD3_PROMPTS_LOG")) s_log = atoi(e);
#ifdef DOD3_FN_MESSAGE_GET_STRING
    if (const char* e = getenv("DOD3_PROMPTS_TEXT")) s_text = strcmp(e, "0") != 0;
    if (s_text) {
        ppu_register_function(DOD3_A_MESSAGE_GET_STRING, hook_get_string);
        ppu_register_function(DOD3_A_MESSAGE_GET_DATA, hook_get_message_data);
    }
#endif
    rsx_draw_engine_set_texture_standin(standin, nullptr);
    dod3_prompts_poll(true);
}
