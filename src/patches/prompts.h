/* The button prompts in another pad's glyphs: src/patches/prompts.cpp. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

/* At start-up: the renderer asks from then on. */
void dod3_prompts_install();
/* DOD3_PROMPTS, player 1's pad or RSX_SCALE may have changed: called from the
 * frame clock (it looks four times a second) and by the settings page (now). */
void dod3_prompts_poll(bool now = false);
/* The large Cross of the set now shown, RGBA, for a prompt the port draws
 * itself (the final song's notes). False when the game's own art is left
 * as it is, which has no sheet of ours, and when that sheet did not decode. */
bool dod3_prompts_play_glyph(std::vector<uint8_t>& rgba, int& w, int& h);

/* An 8-bit RGBA, non-interlaced PNG (the ones tools/ draws and the build
 * embeds) as w * h * 4 bytes, and its "tiles" text if it has one and it is
 * asked for. For the menus' pointer too (src/input/menu_mouse.cpp). */
bool dod3_png_rgba(const uint8_t* png, size_t n, std::vector<uint8_t>& out, uint32_t& w, uint32_t& h,
                   std::string* tiles = nullptr);
