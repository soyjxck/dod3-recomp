/* The in-game layer: Dear ImGui drawn over the game's own frames, through the
 * renderer's present-time overlay (ps3recomp rsx_overlay_set: Direct3D 12,
 * Metal, and Vulkan on Windows, Linux, Android and the consoles), and what it
 * shows -- a trophy's pop-up when the game unlocks one
 * (ps3recomp's sceNpTrophy reads the disc's trophy pack, keeps the unlocks
 * and tells us, trophy_host.h).
 *
 * The pop-up is the launcher's look (ui/look.h): Inter, the panel colour, the
 * trophy's own icon from the pack, the grade's colour. One at a time, from
 * the top right of the window: slid in, held, slid out; a platinum the
 * unlock completes follows its trophy.
 *
 * It also draws the photo mode's panel (src/ui/photomode_ui.cpp), on Windows
 * (either renderer) and macOS, where the panel has its mouse.
 *
 * Over the Vulkan engine (src/ui/overlay_vulkan.cpp: Windows' RSX_BACKEND=
 * vulkan, Linux, Android, the games consoles) it draws what it draws
 * elsewhere. DOD3_VULKAN_LAYER=0 (dod3.ini; not on Windows) keeps the
 * "Preparing shaders" bar alone, and the layer is then taken off once the bar
 * is over, for a console short of memory. Off Windows the layer takes no
 * input: a console's pad is the game's.
 *
 * DOD3_TROPHY_POPUPS=0 (dod3.ini) leaves the pop-ups out; the trophies are
 * still kept. Tests: PS3_TROPHY_PREVIEW=<id>[,<id>] shows those pop-ups
 * at boot without unlocking anything; RSX_OVERLAY=0 turns the layer off.
 *
 * The same layer draws the performance read-out, a strip at the top left:
 * DOD3_PERF_OVERLAY=fps is the frame rate (the mean of the last half
 * second's presents), =full adds the frame time, the longest of the last 180
 * frames and their graph (the line is 16.7 ms).
 *
 * And, during branch D's final song, a prompt for each note
 * (src/patches/song_prompts.cpp): the button prompts' glyph, or a white
 * disc when the game's own art is left as it is, travelling to a line.
 * DOD3_SONG_PROMPTS=0 leaves it out. The song's own timing is unchanged.
 *
 * And the "Preparing shaders" bar at the bottom left while the renderer
 * builds its pipeline list at start-up (ui/warmup_bar.h; DOD3_SHADER_BAR=0
 * leaves it out).
 *
 * And the game's message dialogs (ps3recomp msgdialog_host.h), which the
 * console's system software draws and the HLE only answers: each is logged
 * ([msgdialog]) and drawn in the middle of the window. One without buttons
 * that the player cannot cancel -- the game's "disc read error", which stops
 * it -- stays until the game takes it down, as on the console; one with a
 * progress bar too; others show for a few seconds with the answer given.
 * Where the layer does not draw it (the Vulkan layer with the bar alone),
 * one that stays goes into the system's message box after three
 * seconds on Windows, Linux and Android (DOD3_MSGDIALOG_BOX=0 leaves it out);
 * macOS and the consoles log it only. */
#pragma once

/* main.cpp, before the game starts: the layer, the trophy and dialog
 * listeners, and the sync's client name. */
void dod3_overlay_install();
/* The layer that draws the photo mode's panel could draw in the last second
 * (Windows or macOS, and it started). False elsewhere, where the layer has no
 * panel. Any thread. */
bool dod3_overlay_live();
