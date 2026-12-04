/* Photomode D3D12 ImGui overlay panel, framing guides, and logo renderer (src/ui/photomode_ui.cpp). */
#pragma once
#ifdef _WIN32

struct ImDrawList;
struct ImGuiContext;
struct ImGuiIO;
struct rsx_overlay_frame;

namespace dod3setup {
namespace look {
struct Fonts;
}
}  // namespace dod3setup

/* Snapshot Photomode state for this frame; returns true if anything (panel, letterbox,
 * grid, or logo) needs to be drawn. */
bool dod3_photomode_ui_prepare();
/* Reset ImGui mouse input state when the overlay has nothing to draw. */
void dod3_photomode_ui_idle(ImGuiContext* ctx);
/* Forward Win32 mouse/wheel input & RMB-drag orbit while the Photomode panel is open. */
void dod3_photomode_ui_begin_frame(const rsx_overlay_frame* f, ImGuiIO& io);
/* Draw background layers (letterbox, logo, composition grid). */
void dod3_photomode_ui_draw_background(ImDrawList* bg, float W, float H);
/* Draw the interactive Photomode side panel (if open). */
void dod3_photomode_ui_draw_panel(const dod3setup::look::Fonts& fonts, float W, float H);

#endif
