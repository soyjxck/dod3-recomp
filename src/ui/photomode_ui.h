/* The photo mode's ImGui panel, framing guides and logo, in the in-game layer
 * (src/ui/photomode_ui.cpp): Direct3D 12, Metal and the Vulkan engine, so
 * every platform. The mouse works it where there is one, the pad everywhere. */
#pragma once
#include "ui/overlay_vulkan.h"   /* DOD3_OVERLAY_VK */
#if defined(_WIN32) || defined(__APPLE__) || defined(DOD3_OVERLAY_VK)
#define DOD3_PHOTOMODE_PANEL 1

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
/* The mouse (Win32's, the Metal window's or the Linux window's free cursor)
 * and the wheel to ImGui, the right-button drag's orbit, and the pad's
 * D-pad, Cross, Circle, L1 and R1, while the Photomode panel is open. */
void dod3_photomode_ui_begin_frame(const rsx_overlay_frame* f, ImGuiIO& io);
/* Draw background layers (letterbox, logo, composition grid). */
void dod3_photomode_ui_draw_background(ImDrawList* bg, float W, float H);
/* Draw the interactive Photomode side panel (if open). */
void dod3_photomode_ui_draw_panel(const dod3setup::look::Fonts& fonts, float W, float H);

/* The panel's place on the frame, in its pixels, as the last draw had it:
 * false while the panel is closed. The touch pad lets a touch that starts
 * here work the panel, not the buttons it covers (touchpad.c). */
bool dod3_photomode_ui_panel_rect(float* x0, float* y0, float* x1, float* y1);

#endif
