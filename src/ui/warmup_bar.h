/* The "Preparing shaders" bar: while the renderer builds its shipped list of
 * pipelines in the background at start-up (ps3recomp rsx_warmup.h), a small
 * panel at the bottom left of the window says how far it has got, over
 * whatever the game shows meanwhile -- the boot logos, the title. Nothing
 * waits for it: the game goes on, and a pipeline it needs first is built
 * when it comes, as without the list. A warm-up over within 0.75 s, or
 * with less than a second left then at its pace so far, shows no bar at
 * all (no bar that fades in only to fade out); a longer one's bar fades in,
 * fills, and fades out at the end.
 *
 * Escape skips the warm-up (the rest are built when first drawn) while the
 * bar is on the screen; that press is the bar's, not the game's Start. No
 * pad button skips it: a pad's buttons all go to the game.
 *
 * Drawn by each platform's in-game layer with its own ImGui backend
 * (src/ui/overlay.cpp on Direct3D 12), or where a platform's game window has
 * no layer, by its launcher in a footer (the compact form, or the text):
 * only ImGui, the launcher's look (ui/look.h) and the toolkit's warm-up are
 * used here. One caller a process: the state below is its thread's.
 *
 *   DOD3_SHADER_BAR=0   no bar, and Escape is Start as ever (dod3.ini) */
#pragma once
#include <string>

struct ImDrawList;
namespace dod3setup {
namespace look {
struct Fonts;   /* ui/look.h */
}
}  // namespace dod3setup

/* Is there a bar to show this frame? Ask once a frame, before deciding
 * whether to draw a frame at all; it moves the bar's time on. */
bool dod3_warmup_bar_wanted();

/* The bar as a panel, into ImGui's foreground list, at the bottom left of
 * a W x H target; between ImGui::NewFrame and ImGui::Render, after
 * dod3_warmup_bar_wanted said yes. With the Escape hint where the keyboard
 * is the port's (src/input/kbm.cpp). */
void dod3_warmup_bar_draw(const dod3setup::look::Fonts& F, float W, float H);

/* The bar for a footer: "Preparing shaders" and the count on one line from
 * (x0, y0) to x1, the bar under them, no panel and no hint; `scale` is the
 * design unit in pixels (look::Kit::s). After dod3_warmup_bar_wanted said
 * yes. Returns the height drawn. */
float dod3_warmup_bar_draw_compact(ImDrawList* dl, const dod3setup::look::Fonts& F, float x0, float y0, float x1,
                                   float scale);

/* "Preparing shaders: 1,203 / 2,031", or "" when there is no bar to show
 * (after dod3_warmup_bar_wanted); and how far, 0 to 1, with how visible (0
 * to 1: its fades) -- for a caller that draws its own. */
std::string dod3_warmup_status_text();
float dod3_warmup_bar_fraction();
float dod3_warmup_bar_alpha();

/* Is the bar over for good: shown and faded out, or the warm-up was over
 * before it was worth a bar, or none registered in the first 10 s of
 * frames (a backend without a list), or DOD3_SHADER_BAR=0? Then
 * dod3_warmup_bar_wanted says no until a mission's precache holds the load
 * (patches/shader_precache.h), which shows the centre panel again. A layer
 * may stop asking once this says yes. */
bool dod3_warmup_bar_finished();

/* The keyboard's Escape went down (src/input/kbm.cpp): true when the bar is
 * on the screen and took it -- the warm-up is skipped. Any thread. */
bool dod3_warmup_bar_escape();
