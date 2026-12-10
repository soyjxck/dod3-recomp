#pragma once

/* The in-game layer over the Vulkan engine's frames (src/ui/overlay_vulkan.cpp),
 * wherever the game runs on it: Linux, Android, the games consoles, and
 * Windows with RSX_BACKEND=vulkan (a build with the Vulkan SDK's headers:
 * DOD3_VK_HEADERS). src/ui/overlay.cpp composes what it shows. */
#if defined(__linux__) || defined(PS3RECOMP_HOST_CONSOLE) || (defined(_WIN32) && defined(DOD3_VK_HEADERS))
#define DOD3_OVERLAY_VK 1
#endif

struct rsx_overlay_frame;

/* Puts the layer over the engine's frames (rsx_overlay_set); nothing where
 * there is no Vulkan layer. */
void dod3_overlay_vulkan_install();

/* The layer's part of a frame the Vulkan engine presents (an rsx_overlay_fn):
 * for Windows, whose layer takes both renderers' frames (overlay.cpp). */
void dod3_overlay_vulkan_frame(const struct rsx_overlay_frame* f, void* user);
