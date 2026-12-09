#pragma once

/* The in-game layer over the Vulkan engine's frames (src/ui/overlay_vulkan.cpp):
 * on Linux (not Android) and on the games consoles. src/ui/overlay.cpp
 * composes what it shows; elsewhere there is none. */
#if (defined(__linux__) && !defined(__ANDROID__)) || defined(PS3RECOMP_HOST_CONSOLE)
#define DOD3_OVERLAY_VK 1
#endif

/* Puts the layer over the engine's frames (rsx_overlay_set); nothing where
 * there is no Vulkan layer. */
void dod3_overlay_vulkan_install();
