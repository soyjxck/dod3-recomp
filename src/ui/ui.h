/*
 * The setup's platform layer: everything the shared pages -- the installer
 * (src/ui/wizard.cpp) and the launcher (src/ui/launcher.cpp), both Dear
 * ImGui -- need from the platform, and nothing else. One implementation per
 * platform:
 *   src/ui/ui_win.cpp   Win32 window + Direct3D 12 (imgui_impl_win32/dx12),
 *                          IFileOpenDialog
 *   src/ui/ui_mac.mm    Cocoa window + Metal (imgui_impl_osx/metal),
 *                          NSOpenPanel
 * Dear ImGui is vendored in third_party/imgui (one pinned version for both).
 *
 * The pages own the ImGui context's contents (style, fonts: ui/look.h); the
 * platform owns the window, the device and the backends:
 *
 *   if (!ui_init("Drakengard 3 Recompiled", 1280, 720)) -> an alert
 *   while (ui_frame_begin()) { ...ImGui calls...; ui_frame_end(); }
 *   ui_shutdown();
 *
 * Keyboard and controller navigation are on (the backends feed gamepads:
 * XInput on Windows, GameController on the Mac).
 */
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace dod3setup {

/* Create the window -- `width` x `height` at the display's scale, made
 * smaller (its shape kept) on a screen without room for it -- the device and
 * ImGui's context and backends; load the font from `font_path` (a .ttf;
 * empty = ImGui's default) at `font_px` scaled by the display's DPI (the
 * pages add their own: ui/look.h). False if any of it fails -- the caller
 * then shows an alert with the command-line way to install. */
bool ui_init(const char* title, int width, int height, const std::string& font_path, float font_px);

/* Pump the platform's events and start an ImGui frame (the backends'
 * NewFrame, then ImGui::NewFrame). False once the window has been closed:
 * the pages treat that as Cancel / Quit. */
bool ui_frame_begin();

/* ImGui::Render, draw it, present (v-synced). */
void ui_frame_end();

/* Tear down the backends, the context, the device and the window. */
void ui_shutdown();

/* The window's safe area: how far in from each of its edges, in pixels, a
 * page keeps what matters -- a phone's camera cutout, rounded corners. A
 * window layer that knows (a phone's) calls ui_set_safe_insets whenever it
 * changes; without a call it is nothing on every side, as on a desktop and a
 * console. The pages lay out inside it (ui/look.h: Kit::edge_*; the art
 * behind them still fills the window). For tests,
 * DOD3_UI_SAFE=<left>,<top>,<right>,<bottom>, in the pages' units, stands
 * in for it. (Shared: src/ui/look.cpp has both functions.) */
void ui_set_safe_insets(float left, float top, float right, float bottom);
void ui_safe_insets(float* left, float* top, float* right, float* bottom);

/* The native pickers, modal over the window. Empty when cancelled.
 * `filters`: pairs of {description, "*.pkg;*.iso;*.elf"} (Windows syntax;
 * the Mac takes the extensions after the "*."). */
std::vector<std::filesystem::path> ui_pick_files(const char* title,
                                                 const std::vector<std::pair<std::string, std::string>>& filters);
std::filesystem::path ui_pick_folder(const char* title);

/* The whole installer (src/ui/wizard.cpp). `base` is where the game is
 * installed (beside the executable on Windows, Application Support on the
 * Mac). Returns 0 when the game is installed and ready to start, 1 if the
 * player quit, -1 if the UI could not start (show an alert instead). */
int run_installer(const std::filesystem::path& base);

/* The setup of a device with a pad or a touch screen and no file dialog
 * (src/ui/device_setup.cpp; install/device.h is its platform side): the
 * files are looked for in a few folders and shown as a checklist. A games
 * console's and a phone's whole setup, a desktop's with DOD3_DEVICE_UI=1
 * (run_installer then runs this). Returns as run_installer does. */
int run_device_setup(const std::filesystem::path& base);

/* The launcher (src/ui/launcher.cpp), shown at each start once the game is
 * installed: Play, the mods, the DLC and the settings in dod3.ini. Returns 0
 * to start the game, 1 if the player quit, 2 to run the installer (Game
 * Files), -1 if the UI could not start (start the game then). */
int run_launcher(const std::filesystem::path& base);

/* The launcher until the game is to start (0) or the player quits (1): Game
 * Files runs the installer, whose Play starts the game, and comes back to the
 * launcher. A launcher that cannot open starts the game. */
int run_launcher_loop(const std::filesystem::path& base);

/* Is the launcher to open: the dod3.ini the game reads says DOD3_LAUNCHER is
 * not 0 (the environment's first), or the player holds the key that asks for
 * it anyway (`key_held`: Shift on Windows, Option on the Mac). */
bool launcher_wanted(bool key_held);

}  // namespace dod3setup
