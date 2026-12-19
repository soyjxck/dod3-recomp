/* The launcher: what the player sees at each start once the game is
 * installed (ui/ui.h, run_launcher). The game's own key art (PS3_GAME/PIC1.PNG
 * from the player's install; nothing of the game's ships with the port)
 * fills the window, the title and a menu on its left -- Play, Mods, DLC,
 * Settings, Quit -- and each section opens as a panel over the art:
 *
 *   Mods      the fan-made additions the setup knows (the Spanish translation,
 *             the DLC Undub) and any other installed: what is in, a switch to
 *             turn one off and on again (not the undub: it follows the game's
 *             Voice option), Remove, and Add Files / Add Folder for more
 *             (install/install.h does the work)
 *   DLC       the 20 packs, which are in, and Add DLC Packages
 *   Settings  dod3.ini: the in-game Settings pages' rows (src/ui/settings_menu.cpp,
 *             one list for both), a few that are only in the file (window size,
 *             mouse camera, camera speed, this launcher), the keyboard's keys
 *             and the cheats (src/patches/cheats.cpp, song_autoplay.cpp,
 *             song_prompts.cpp).
 *             A change is saved at once, the file's comments kept (ui/ini.h).
 *   Trophies  the disc's trophy list with what this install has earned
 *             (ui/trophies.h)
 *   Update    Windows: a newer release the launcher found on GitHub as it
 *             opened (install/update.h), offered by a line in the footer:
 *             its notes, and Install Update, which replaces the program's
 *             files and starts the new one
 * The footer has the version, Game Files (the setup, for the disc or the
 * update), Credits (a panel: whose work the port is built on, each with its
 * owner's line; the vendors' upscalers among them) and, at the right, links
 * to the port's page on GitHub and to its author's on Ko-fi, each with its
 * icon.
 *
 * The look -- Inter, the colours, the art, the widgets -- is the installer's
 * too (ui/look.h). Keyboard, mouse and controller all work (the backends feed
 * ImGui's navigation).
 *
 * Tests: DOD3_LAUNCHER_OPEN=mods|dlc|settings[:<n>]|trophies|update|credits opens a panel at start
 * (n: the settings tab, 0 Display to 5 Experimental), DOD3_LAUNCHER_ADD=
 * '<file>|<file>' adds files as Add Files would, and DOD3_SETUP_GRAB=<prefix>
 * saves the window as <prefix>_0.ppm once it has settled (the platform's
 * grab); DOD3_LAUNCHER_AUTO=quit then closes it, =install presses Install (or
 * Remove) and closes it when that is done, =update installs the release the
 * check finds (install/update.h has its own test switches) and starts it, or
 * closes on a failure. DOD3_LAUNCHER_REMOVE=spanish|undub|<a mod's id>
 * starts removing one; DOD3_LAUNCHER_SWITCH=spanish:off|spanish:on (or <a
 * mod's id>:off|on) switches the translation, or that mod, at start, and
 * prints why not if it is refused; DOD3_LAUNCHER_KEYS='Down,Down,Space,...'
 * presses those keys, one every 12 frames (a key a player presses, as ImGui
 * gets it from the platform); DOD3_LAUNCHER_SCROLL=<n> shows the settings
 * list scrolled n units down. DOD3_LAUNCHER_OPEN also takes drivers (the GPU
 * driver page). On Android, DOD3_DRIVER_IMPORT=<a package's .zip>,
 * DOD3_DRIVER_SELECT=<a folder under files/drivers> and
 * DOD3_DRIVER_FETCH=<owner/repo[:name of an asset]> install, choose and
 * download a GPU driver at start, without the page's pickers.
 * The first start's language page (ui/setup_shared.h)
 * is not shown with DOD3_UI_LANGUAGE in the environment. */
#include "ui/ui.h"
#include "ui/ini.h"
#include "ui/look.h"           /* the type, the colours, the art, the widgets */
#include "ui/setup_shared.h"   /* the files added and the install, on their own threads */
#include "ui/trophies.h"       /* the Trophies panel */
#include "install/install.h"
#include "input/pad_map.h"
#include "ui/pad_keys.h"
#include "patches/sysset.h"    /* Dod3RowSpec, dod3_setting_rows */
#include "cpu/eboot.h"         /* what this EBOOT's build can patch */
#include "lang.h"              /* tr: the text in the player's language */
#include "util.h"
#include "app_version.h"       /* generated: the port's version label */
#include "ui/link_icons.h"     /* generated: the footer links' icons, as outlines */

#include "imgui_internal.h"    /* SetKeyOwner */
#ifdef __ANDROID__
#include "os/android/touchpad/touchpad_bridge.h"
#include "os/android/gpu_drivers.h"
#endif

/* The launcher's own updates from GitHub (install/update.h): Windows' and
 * Linux's files in the program's folder, the Mac's app bundle, Android's APK. */
#if defined(_WIN32) || defined(__APPLE__) || (defined(__linux__) && !defined(PS3RECOMP_HOST_CONSOLE))
#define DOD3_SELF_UPDATE 1
#include "install/update.h"    /* the newest release, installed in place */
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>

const char* dod3_settings_path_now();   /* main.cpp: the dod3.ini the game will read (UTF-8) */

namespace dod3setup {

namespace {

using namespace look;
using dod3::tr;
using dod3::trc;
using dod3::trf;
using dod3::trnf;

const char kSep[] = " \xC2\xB7 ";   /* " · ", between the parts of a line */

std::string join(const std::vector<std::string>& parts)
{
    std::string t;
    for (const std::string& p : parts) t += (t.empty() ? "" : kSep) + p;
    return t;
}

/* ---- the settings ------------------------------------------------------------ */

enum Tab { kDisplay, kGraphics, kControls, kSystem, kCheats, kExperimental, kTabs };
const char* const kTabNames[kTabs] = { TR_NOOP("Display"), TR_NOOP("Graphics"), TR_NOOP("Controls"), TR_NOOP("System"),
                                       TR_NOOP("Cheats"),  TR_NOOP("Experimental") };

/* The rows only the file has (the in-game pages have the rest). */
void extra_rows(std::vector<Dod3RowSpec>& rows)
{
/* a console has no window and no mouse; an app has the whole screen, and no mouse has been tried there */
#if !defined(PS3RECOMP_HOST_CONSOLE) && !defined(__ANDROID__)
    rows.push_back({ .key = "RSX_WINDOW",
                     .label = TR_NOOP("Window Size"),
                     .desc = TR_NOOP("The window's size when the display mode is Windowed."),
                     .choices = { { "1280x720", "1280x720" },
                                  { "1600x900", "1600x900" },
                                  { "1920x1080", "1920x1080" },
                                  { "2560x1440", "2560x1440" },
                                  { "3840x2160", "3840x2160" } } });
    rows.push_back({ .key = "DOD3_MOUSE",
                     .label = TR_NOOP("Mouse Camera"),
                     .desc = TR_NOOP("The mouse turns the camera while the game is in front."),
                     .choices = { { nullptr, TR_NOOP("On") }, { "0", TR_NOOP("Off") } } });
#endif
    rows.push_back({ .key = "DOD3_CAMERA_SPEED",
                     .label = TR_NOOP("Camera Speed"),
                     .desc = TR_NOOP("Console keeps the stick's speed at any frame rate."),
                     .choices = { { nullptr, TR_NOOP("Console") }, { "original", TR_NOOP("Original") } } });
    rows.push_back({ .key = "DOD3_LANGUAGE",
                     .label = TR_NOOP("Language"),
                     .desc = TR_NOOP("The game's text and subtitles. The disc has English and French."),
                     .choices = { { nullptr, "English" }, { "fr", "Français" } } });
    /* this window's own language (lang.h): the system's, unless one is chosen;
     * each language under its own name */
    static const std::vector<dod3::Language> langs = dod3::languages();
    if (!langs.empty()) {
        Dod3RowSpec r{ .key = "DOD3_UI_LANGUAGE",
                       .label = TR_NOOP("Launcher Language"),
                       .desc = TR_NOOP("This launcher's and the setup's own text. Auto follows the system's language."),
                       .choices = { { nullptr, TR_NOOP("Auto") }, { "en", "English" } } };
        for (const dod3::Language& l : langs) r.choices.push_back({ l.code.c_str(), l.name.c_str() });
        rows.push_back(r);
    }
#ifdef _WIN32
    /* The upscalers (docs/PLAYING.md): the vendors' where their library is
     * beside the executable (the renderer loads them from there), the
     * renderer's own two always. DLSS in a build made with NVIDIA's SDK, on
     * a system with an NVIDIA card (what its licence allows, and where it
     * runs). */
    {
        Dod3RowSpec r{ .key = "RSX_UPSCALE",
                       .label = TR_NOOP("Upscaling"),
                       .desc = TR_NOOP("Draws the scene smaller and rebuilds it at the Resolution. The interface stays sharp."),
                       .choices = { { nullptr, TR_NOOP("Off") } } };
#ifdef DOD3_DLSS
        if (dod3::beside_exe("nvngx_dlss.dll") && dod3::nvidia_gpu()) r.choices.push_back({ "dlss", "DLSS" });
#endif
        if (dod3::beside_exe("amd_fidelityfx_loader_dx12.dll") && dod3::beside_exe("amd_fidelityfx_upscaler_dx12.dll"))
            r.choices.push_back({ "fsr3", "FSR 3" });
        if (dod3::beside_exe("libxess.dll")) r.choices.push_back({ "xess", "XeSS" });
        r.choices.push_back({ "taa", TR_NOOP("Built-in") });
        r.choices.push_back({ "fsr", "FSR 1.0" });
        rows.push_back(r);
    }
#elif defined(__APPLE__)
    /* The Mac's: Apple's MetalFX, temporal (rsx_metal_backend.m, "two sizes"). */
    rows.push_back({ .key = "RSX_UPSCALE",
                     .label = TR_NOOP("Upscaling"),
                     .desc = TR_NOOP("Draws the scene smaller and rebuilds it at the Resolution. The interface stays sharp."),
                     .choices = { { nullptr, TR_NOOP("Off") }, { "metalfx", "MetalFX" } } });
#elif (defined(PS3RECOMP_VULKAN_ENGINE_SDL) || defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)) && !defined(__ANDROID__)
    /* The Vulkan renderer's (Linux, the consoles: the toolkit's
     * rsx_vulkan_upscale.inc): AMD's FSR 3.1 where the build has it compiled
     * in (PS3RECOMP_VK_FSR3) and the renderer's own. Android adds RSX_UPSCALE
     * (including FSR 1.0 and SGSR2) and RSX_UPSCALE_QUALITY in
     * dod3_setting_rows (src/ui/settings_menu.cpp) so the launcher and the
     * in-game settings share one set of rows. */
    {
        Dod3RowSpec r{ .key = "RSX_UPSCALE",
                       .label = TR_NOOP("Upscaling"),
                       .desc = TR_NOOP("Draws the scene smaller and rebuilds it at the Resolution. The interface stays sharp."),
                       .choices = { { nullptr, TR_NOOP("Off") } } };
#ifdef PS3RECOMP_VK_FSR3
        r.choices.push_back({ "fsr3", "FSR 3" });
#endif
        r.choices.push_back({ "taa", TR_NOOP("Built-in") });
        rows.push_back(r);
    }
#endif
#if (defined(_WIN32) || defined(__APPLE__) || defined(PS3RECOMP_VULKAN_ENGINE_SDL) || \
     defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)) && \
    !defined(__ANDROID__)
    rows.push_back({ .key = "RSX_UPSCALE_QUALITY",
                     .label = TR_NOOP("Upscaling Quality"),
                     .desc = TR_NOOP("How much smaller the scene is drawn. Native keeps its size and only smooths edges."),
                     .choices = { { nullptr, TR_NOOP("Auto") },
                                  { "native", TR_NOOP("Native") },
                                  { "quality", TR_NOOP("Quality") },
                                  { "balanced", TR_NOOP("Balanced") },
                                  { "performance", TR_NOOP("Performance") },
                                  { "ultra", TR_NOOP("Ultra Performance") } } });
#endif
#ifdef _WIN32
    /* the sharpening after any upscaler (the Direct3D 12 engine's: FSR's own,
     * the others' by the engine's pass, the built-in one's too) */
    rows.push_back({ .key = "RSX_UPSCALE_SHARPNESS",
                     .label = TR_NOOP("Upscaling Sharpness"),
                     .desc = TR_NOOP("How much an upscaled picture is sharpened."),
                     .choices = { { nullptr, TR_NOOP("Default") },
                                  { "0", TR_NOOP("Off") },
                                  { "0.2", "20%" },
                                  { "0.4", "40%" },
                                  { "0.6", "60%" },
                                  { "0.8", "80%" },
                                  { "1", "100%" } } });
#endif
#ifdef _WIN32
    /* Frame generation: AMD's (any GPU) where its library is there; NVIDIA's
     * DLSS Frame Generation through Streamline (an RTX 40 or 50; the renderer
     * finds out which, and falls back to FSR's where it does not run) in a
     * build made with Streamline's headers, its files beside the executable,
     * on an NVIDIA card. Reflex with Streamline on any NVIDIA card. */
    {
        const bool fsr_fg = dod3::beside_exe("amd_fidelityfx_loader_dx12.dll") &&
                            dod3::beside_exe("amd_fidelityfx_framegeneration_dx12.dll");
        bool sl = false, dlss_fg = false, reflex = false;
#ifdef DOD3_STREAMLINE
        sl = dod3::beside_exe("sl.interposer.dll") && dod3::beside_exe("sl.common.dll") && dod3::nvidia_gpu();
        dlss_fg = sl && dod3::beside_exe("sl.dlss_g.dll") && dod3::beside_exe("nvngx_dlssg.dll");
        reflex = sl && dod3::beside_exe("sl.reflex.dll") && dod3::beside_exe("sl.pcl.dll");
#endif
        if (fsr_fg || dlss_fg) {
            Dod3RowSpec r{ .key = "RSX_FRAMEGEN",
                           .label = TR_NOOP("Frame Generation"),
                           .desc = TR_NOOP("Shows generated frames between those the game draws. DLSS: RTX 40 and 50."),
                           .choices = { { nullptr, TR_NOOP("Off") } } };
            if (fsr_fg) r.choices.push_back({ "fsr", "FSR" });
            if (dlss_fg) r.choices.push_back({ "dlss", "DLSS" });
            rows.push_back(r);
        }
        if (dlss_fg)
            rows.push_back({ .key = "RSX_FRAMEGEN_MULT",
                             .label = TR_NOOP("Frame Generation Multiplier"),
                             .desc = TR_NOOP("DLSS: frames shown for each drawn. Auto follows the display's refresh rate."),
                             .choices = { { nullptr, "2x" }, { "3", "3x" }, { "4", "4x" }, { "6", "6x" },
                                          { "auto", TR_NOOP("Auto") } } });
        if (reflex)
            rows.push_back({ .key = "RSX_REFLEX",
                             .label = TR_NOOP("NVIDIA Reflex"),
                             .desc = TR_NOOP("Lower input latency. Always on while DLSS generates frames."),
                             .choices = { { nullptr, TR_NOOP("Off") }, { "on", TR_NOOP("On") },
                                          { "boost", TR_NOOP("On + Boost") } } });
    }
#endif
#if defined(_WIN32) && defined(DOD3_DLSS)
    /* the DLSS upscaler's model (rsx_upscalers_d3d12.cpp: RSX_DLSS_PRESET) */
    if (dod3::beside_exe("nvngx_dlss.dll") && dod3::nvidia_gpu())
        rows.push_back({ .key = "RSX_DLSS_PRESET",
                         .label = TR_NOOP("DLSS Model"),
                         .desc = TR_NOOP("Transformer looks best; CNN is lighter on an RTX 20 or 30."),
                         .choices = { { nullptr, TR_NOOP("NVIDIA Default") },
                                      { "k", TR_NOOP("Transformer (K)") },
                                      { "m", TR_NOOP("Transformer 2 (M)") },
                                      { "l", TR_NOOP("Transformer 2 (L)") },
                                      { "e", TR_NOOP("CNN (E)") } } });
#endif
    /* the in-game layer's (src/ui/overlay.h): every renderer draws it */
    rows.push_back({ .key = "DOD3_PERF_OVERLAY",
                     .label = TR_NOOP("Performance Overlay"),
                     .desc = TR_NOOP("The frame rate at the top left of the game. Detailed adds the frame times."),
                     .choices = { { nullptr, TR_NOOP("Off") },
                                  { "fps", TR_NOOP("Frame Rate") },
                                  { "full", TR_NOOP("Detailed") } } });
    rows.push_back({ .key = "DOD3_TROPHY_POPUPS",
                     .label = TR_NOOP("Trophy Pop-ups"),
                     .desc = TR_NOOP("Show a trophy at the top right of the game as you earn it."),
                     .choices = { { nullptr, TR_NOOP("On") }, { "0", TR_NOOP("Off") } } });
#ifndef __ANDROID__   /* there it opens only with DOD3_LAUNCHER=1 (dod3.env) for now */
    rows.push_back({ .key = "DOD3_LAUNCHER",
                     .label = TR_NOOP("Launcher at Start"),
#ifdef PS3RECOMP_HOST_CONSOLE
                     .desc = TR_NOOP("Open this at start. When it is off, hold R1 while the game starts to open it."),
#elif defined(__linux__)
                     .desc = TR_NOOP("Open this at start. Off, DOD3_LAUNCHER=1 in the environment opens it anyway."),
#else
                     .desc = TR_NOOP("Open this at start. Hold Shift (Option on a Mac) to open it anyway."),
#endif
                     .choices = { { nullptr, TR_NOOP("On") }, { "0", TR_NOOP("Off") } } });
#endif
    /* the Cheats tab (src/patches/cheats.cpp, src/patches/song_autoplay.cpp) */
#ifdef DOD3_FN_GAUGE_SET
    rows.push_back({ .key = "DOD3_CHEAT_HEALTH",
                     .label = TR_NOOP("Infinite Health"),
                     .desc = TR_NOOP("Your health stays full, Zero's or the dragon's. Enemies are hurt as usual."),
                     .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back({ .key = "DOD3_CHEAT_INTONER",
                     .label = TR_NOOP("Full Intoner Gauge"),
                     .desc = TR_NOOP("The Intoner gauge fills at the first blood and stays full, in Intoner mode too."),
                     .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back({ .key = "DOD3_CHEAT_ITEMS",
                     .label = TR_NOOP("Infinite Items"),
                     .desc = TR_NOOP("Items are not used up, and upgrading a weapon keeps its materials (the gold is still paid)."),
                     .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back({ .key = "DOD3_CHEAT_TIME",
                     .label = TR_NOOP("Frozen Time Limits"),
                     .desc = TR_NOOP("A mission's time limit does not count down."),
                     .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
#endif
#ifdef DOD3_FN_SONG_JUDGE
    rows.push_back({ .key = "DOD3_SONG_PROMPTS",
                     .label = TR_NOOP("Final Song Prompts"),
                     .desc = TR_NOOP("Branch D's final song draws each note down to a line, on the note's own time. Any of the song's buttons still counts."),
                     .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back({ .key = "DOD3_SONG_AUTOPLAY",
                     .label = TR_NOOP("Final Song Auto-Play"),
                     .desc = TR_NOOP("Branch D's final song presses every note for you, on its time."),
                     .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
#endif
#ifdef DOD3_SELF_UPDATE
    /* not while another launcher updates the game (install/update.h) */
    if (!updates_by_other_launcher())
        rows.push_back(
            { .key = "DOD3_UPDATE_CHECK",
              .label = TR_NOOP("Check for Updates"),
              .desc = TR_NOOP("Ask GitHub for a newer release when this opens; Update, at the bottom, installs it."),
              .choices = { { nullptr, TR_NOOP("On") }, { "0", TR_NOOP("Off") } } });
#endif
    /* the Experimental tab: Mali / mobile Vulkan & upscaler compatibility toggles */
    rows.push_back(
        { .key = "DOD3_LOW_RAM",
          .label = TR_NOOP("6 GB / Low RAM Mode"),
          .desc = TR_NOOP(
              "Applies memory-saving defaults (Low VRAM, 2 warmup/async threads, drop particle distortion) for 6 GB RAM devices."),
          .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back(
        { .key = "RSX_LOW_VRAM",
          .label = TR_NOOP("Low VRAM Mode"),
          .desc = TR_NOOP(
              "Uses smaller GPU memory blocks, frees empty blocks, and trims staging and texture caches. Recommended for Mali and 6\xE2\x80\x93"
              "8 GB RAM devices."),
          .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back(
        { .key = "RSX_SNAP_INCR",
          .label = TR_NOOP("Incremental Scene Snapshots"),
          .desc = TR_NOOP(
              "Forces incremental snapshot swap on Mali and PowerVR GPUs without conservative rasterization for higher FPS in boss fights."),
          .choices = { { nullptr, TR_NOOP("Default") },
                       { "0", TR_NOOP("Off") },
                       { "2", TR_NOOP("Force (No Conservative Raster)") } } });
#ifdef __ANDROID__
    rows.push_back({ .key = "DOD3_ALLOW_SGSR2",
                     .label = TR_NOOP("Allow SGSR2 on Non-Adreno GPUs"),
                     .desc = TR_NOOP("Enables Qualcomm SGSR2 upscaling on Mali, Xclipse, and PowerVR GPUs."),
                     .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back({ .key = "RSX_SKIP_OCCLUSION",
                     .label = TR_NOOP("Skip Occlusion Queries"),
                     .desc = TR_NOOP(
                         "Skips Vulkan occlusion queries on tile-based mobile GPUs (Mali/PowerVR/Adreno) to avoid render-pass splits and stalls."),
                     .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back({ .key = "DOD3_CPU_AFFINITY",
                     .label = TR_NOOP("Big/Prime Core Affinity"),
                     .desc = TR_NOOP(
                         "Pins the main, render, and encoder threads to big and prime CPU cores, keeping them off slow efficiency cores."),
                     .choices = { { nullptr, TR_NOOP("Auto") }, { "0", TR_NOOP("Off") } } });
#endif
    rows.push_back(
        { .key = "DOD3_HALF_RES_ALPHA",
          .label = TR_NOOP("Half-Res Translucency (Weak GPUs)"),
          .desc = TR_NOOP(
              "Renders translucent particle and alpha effects at half resolution to reduce fill-rate load on weak GPUs."),
          .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back(
        { .key = "DOD3_DROP_DISTORTION",
          .label = TR_NOOP("Disable Particle Distortion"),
          .desc = TR_NOOP(
              "Drops particle heat-haze and distortion passes to save GPU time and memory bandwidth."),
          .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back(
        { .key = "DOD3_LOW_LATENCY",
          .label = TR_NOOP("Low Latency Mode"),
          .desc = TR_NOOP(
              "Disables UE3's one-frame render-thread lag for lower input latency at the cost of some CPU/GPU overlap."),
          .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
    rows.push_back({ .key = "RSX_FSR3_WAVE",
                     .label = TR_NOOP("FSR 3 Wave / Subgroup Ops"),
                     .desc = TR_NOOP("Disable if FSR 3 shows artifacts on Mali Bifrost or Valhall subgroups."),
                     .choices = { { nullptr, TR_NOOP("Auto") }, { "0", TR_NOOP("Off (Mali Safe)") }, { "1", TR_NOOP("On") } } });
    rows.push_back({ .key = "RSX_FSR3_FP16",
                     .label = TR_NOOP("FSR 3 FP16 Precision"),
                     .desc = TR_NOOP("Forces full 32-bit float precision in FSR 3 passes if 16-bit floats glitch."),
                     .choices = { { nullptr, TR_NOOP("Auto") }, { "0", TR_NOOP("Off (FP32 Safe)") } } });
    rows.push_back({ .key = "RSX_VK_WARMUP_THREADS",
                     .label = TR_NOOP("Shader Warmup Threads"),
                     .desc = TR_NOOP("Limits parallel shader compilation threads to reduce RAM spikes and stalls on Mali."),
                     .choices = { { nullptr, TR_NOOP("Auto") }, { "2", TR_NOOP("2 (Low RAM)") }, { "1", "1" }, { "0", TR_NOOP("Off") } } });
    rows.push_back({ .key = "RSX_ASYNC_THREADS",
                     .label = TR_NOOP("Async Shader Compile Threads"),
                     .desc = TR_NOOP("Limits background shader compilation worker threads to reduce CPU contention and RAM usage on weak SoCs."),
                     .choices = { { nullptr, TR_NOOP("Auto") },
                                  { "1", TR_NOOP("1 (Weak CPU)") },
                                  { "2", TR_NOOP("2 (Low RAM)") },
                                  { "4", "4" } } });
    rows.push_back({ .key = "RSX_VK_ENCODER",
                     .label = TR_NOOP("Async Vulkan Encoder Thread"),
                     .desc = TR_NOOP("Disables the background command encoder thread for troubleshooting driver stalls or glitches."),
                     .choices = { { nullptr, TR_NOOP("On") }, { "0", TR_NOOP("Off (Safe)") } } });
    rows.push_back(
        { .key = "RSX_VK_NO_BC",
          .label = TR_NOOP("Software DXT Texture Decoding"),
          .desc = TR_NOOP("Forces CPU decoding of BC1\xE2\x80\x93"
                          "BC3 textures (useful for testing Mali behavior or broken driver DXT)."),
          .choices = { { nullptr, TR_NOOP("Auto") }, { "1", TR_NOOP("Force CPU") } } });
    rows.push_back(
        { .key = "RSX_VK_EDS",
          .label = TR_NOOP("Vulkan Extended Dynamic State (EDS)"),
          .desc = TR_NOOP(
              "Uses Vulkan Extended Dynamic State to reduce pipeline variants and hitching. Disable if a mobile driver glitches."),
          .choices = { { nullptr, TR_NOOP("Auto") }, { "1", TR_NOOP("On") }, { "0", TR_NOOP("Off") } } });
    rows.push_back(
        { .key = "RSX_PIPE_WAIT_MS",
          .label = TR_NOOP("Shader Compile Wait Budget"),
          .desc = TR_NOOP(
              "Maximum time in milliseconds to wait for an uncached pipeline compile before falling back to async."),
          .choices = { { nullptr, TR_NOOP("Auto (80 ms)") },
                       { "40", TR_NOOP("40 ms") },
                       { "80", TR_NOOP("80 ms") },
                       { "160", TR_NOOP("160 ms") },
                       { "0", TR_NOOP("0 ms (Async)") } } });
    rows.push_back(
        { .key = "RSX_VK_DYN_RENDER",
          .label = TR_NOOP("Vulkan Dynamic Rendering"),
          .desc = TR_NOOP(
              "Uses VK_KHR_dynamic_rendering instead of VkRenderPass where supported. Disable if a mobile driver glitches."),
          .choices = { { nullptr, TR_NOOP("Auto") }, { "0", TR_NOOP("Off (VkRenderPass)") }, { "1", TR_NOOP("On") } } });
    rows.push_back(
        { .key = "DOD3_PHYSICS_SUBSTEPS",
          .label = TR_NOOP("Max Physics Substeps"),
          .desc = TR_NOOP("Caps UE3 physics substeps per frame to reduce CPU load on weak SoCs during frame drops."),
          .choices = { { nullptr, TR_NOOP("Default") },
                       { "2", TR_NOOP("2 (Weak SoCs)") },
                       { "1", TR_NOOP("1 (Minimum)") },
                       { "3", "3" } } });
    rows.push_back(
        { .key = "DOD3_NPC_LOD",
          .label = TR_NOOP("NPC Distance LOD"),
          .desc = TR_NOOP("Tightens dynamic NPC LOD switch distances to lower CPU skinning and draw cost in large fights."),
          .choices = { { nullptr, TR_NOOP("Default") }, { "med", TR_NOOP("Medium") }, { "low", TR_NOOP("Low (Weak SoCs)") } } });
    rows.push_back(
        { .key = "DOD3_PARTICLE_CAP",
          .label = TR_NOOP("Particle Budget (Weak SoCs)"),
          .desc = TR_NOOP(
              "Reduces particle LOD, drops distortion, and downsamples translucency to ease fill-rate pressure on weak GPUs."),
          .choices = { { nullptr, TR_NOOP("Default") }, { "med", TR_NOOP("Medium") }, { "low", TR_NOOP("Low") } } });
    rows.push_back(
        { .key = "DOD3_DISABLE_POSTFX",
          .label = TR_NOOP("Disable Post-Processing (Weak GPUs)"),
          .desc = TR_NOOP("Disables bloom, depth of field, motion blur, radial blur, lens flares, fog volumes, and light shafts."),
          .choices = { { nullptr, TR_NOOP("Off") }, { "1", TR_NOOP("On") } } });
}

/* Each row's tab, in the order it is shown there; a row not listed goes on
 * Graphics, after these, in the order of the list (dod3_setting_rows: the
 * in-game Graphics page's, then Visual Settings' rows). */
const struct {
    const char* key;
    Tab tab;
} kPlaces[] = {
    { "RSX_DISPLAY", kDisplay },    { "RSX_WINDOW", kDisplay },      { "RSX_SCALE", kDisplay },
    { "DOD3_ASPECT", kDisplay },    { "DOD3_FPS", kDisplay },        { "RSX_VSYNC", kDisplay },
    { "RSX_HDR", kDisplay },        { "RSX_HDR_WHITE", kDisplay },   { "RSX_HDR_PEAK", kDisplay },
    { "RSX_HDR_CONTRAST", kDisplay }, { "RSX_HDR_SATURATION", kDisplay }, { "RSX_HDR_GAMMA", kDisplay },
    { "RSX_HDR_HUE", kDisplay },    { "RSX_HDR_HIGHLIGHTS", kDisplay },
    { "RSX_UPSCALE", kDisplay },    { "RSX_UPSCALE_QUALITY", kDisplay }, { "RSX_UPSCALE_SHARPNESS", kDisplay },
    { "RSX_DYNRES", kDisplay },
    { "RSX_DLSS_PRESET", kDisplay },
    { "RSX_FRAMEGEN", kDisplay },   { "RSX_FRAMEGEN_MULT", kDisplay }, { "RSX_REFLEX", kDisplay },
    { "DOD3_PERF_OVERLAY", kDisplay },
    { "DOD3_PROMPTS", kControls },  { "DOD3_MOUSE", kControls },     { "DOD3_MOUSE_SENS", kControls },
    { "DOD3_CAMERA_SPEED", kControls }, { "DOD3_LANGUAGE", kSystem }, { "DOD3_UI_LANGUAGE", kSystem },
    { "DOD3_SKIP_INTRO", kSystem }, { "DOD3_UNFOCUSED", kSystem },
    { "DOD3_TROPHY_POPUPS", kSystem }, { "DOD3_LAUNCHER", kSystem },
    { "DOD3_UPDATE_CHECK", kSystem },
    { "DOD3_CHEAT_HEALTH", kCheats }, { "DOD3_CHEAT_INTONER", kCheats }, { "DOD3_CHEAT_ITEMS", kCheats },
    { "DOD3_CHEAT_TIME", kCheats }, { "DOD3_SONG_PROMPTS", kCheats }, { "DOD3_SONG_AUTOPLAY", kCheats },
    { "DOD3_LOW_RAM", kExperimental }, { "RSX_LOW_VRAM", kExperimental }, { "RSX_SNAP_INCR", kExperimental },
    { "DOD3_ALLOW_SGSR2", kExperimental }, { "RSX_SKIP_OCCLUSION", kExperimental }, { "DOD3_CPU_AFFINITY", kExperimental },
    { "DOD3_HALF_RES_ALPHA", kExperimental }, { "DOD3_DROP_DISTORTION", kExperimental }, { "DOD3_LOW_LATENCY", kExperimental },
    { "RSX_FSR3_WAVE", kExperimental }, { "RSX_FSR3_FP16", kExperimental }, { "RSX_VK_WARMUP_THREADS", kExperimental },
    { "RSX_ASYNC_THREADS", kExperimental },
    { "RSX_VK_ENCODER", kExperimental }, { "RSX_VK_NO_BC", kExperimental },
    { "RSX_VK_EDS", kExperimental }, { "RSX_PIPE_WAIT_MS", kExperimental },
    { "RSX_VK_DYN_RENDER", kExperimental }, { "DOD3_PHYSICS_SUBSTEPS", kExperimental },
    { "DOD3_NPC_LOD", kExperimental }, { "DOD3_PARTICLE_CAP", kExperimental }, { "DOD3_DISABLE_POSTFX", kExperimental },
};

int place_of(const char* key)
{
    for (size_t i = 0; i < std::size(kPlaces); i++)
        if (!strcmp(kPlaces[i].key, key)) return (int)i;
    return (int)std::size(kPlaces);
}
Tab tab_of(const char* key)
{
    const int i = place_of(key);
    return i < (int)std::size(kPlaces) ? kPlaces[i].tab : kGraphics;
}

/* The keyboard's keys (src/input/kbm.cpp has the same names and defaults). */
struct Bind {
    const char* key;
    const char* label;
    const char* defaults;
};
const Bind kBinds[] = {
    { "KEY_MOVE_UP", TR_NOOP("Move Forward"), "W" },
    { "KEY_MOVE_DOWN", TR_NOOP("Move Back"), "S" },
    { "KEY_MOVE_LEFT", TR_NOOP("Move Left"), "A" },
    { "KEY_MOVE_RIGHT", TR_NOOP("Move Right"), "D" },
    { "KEY_CROSS", TR_NOOP("Cross"), "Space" },
    { "KEY_CIRCLE", TR_NOOP("Circle"), "E Backspace" },
    { "KEY_SQUARE", TR_NOOP("Square"), "Mouse1 Z" },
    { "KEY_TRIANGLE", TR_NOOP("Triangle"), "Mouse2 T" },
    { "KEY_L1", "L1", "Q Mouse3" },
    { "KEY_R1", "R1", "Shift" },
    { "KEY_L2", "L2", "R" },
    { "KEY_R2", "R2", "F" },
    { "KEY_L3", "L3", "C" },
    { "KEY_R3", "R3", "X" },
    /* TRANSLATORS: the key that presses the pad's L3 and R3 at once (both sticks in), which starts Intoner Mode */
    { "KEY_INTONER", TR_NOOP("Intoner Mode (L3 + R3)"), "V" },
    { "KEY_START", TR_NOOP("Start"), "Esc Enter" },
    { "KEY_SELECT", TR_NOOP("Select"), "Tab" },
    { "KEY_UP", TR_NOOP("D-Pad Up"), "Up 1" },
    { "KEY_DOWN", TR_NOOP("D-Pad Down"), "Down 3" },
    { "KEY_LEFT", TR_NOOP("D-Pad Left"), "Left 4" },
    { "KEY_RIGHT", TR_NOOP("D-Pad Right"), "Right 2" },
    { "KEY_LOOK_UP", TR_NOOP("Camera Up"), "none" },
    { "KEY_LOOK_DOWN", TR_NOOP("Camera Down"), "none" },
    { "KEY_LOOK_LEFT", TR_NOOP("Camera Left"), "WheelUp" },
    { "KEY_LOOK_RIGHT", TR_NOOP("Camera Right"), "WheelDown" },
    /* TRANSLATORS: keys that choose and go back in the game's menus (Cross and Circle there) */
    { "KEY_MENU_CONFIRM", TR_NOOP("Menus: Choose"), "Enter" },
    { "KEY_MENU_BACK", TR_NOOP("Menus: Back"), "Esc" },
};

/* An ImGui key as kbm.cpp names it; nullptr if it has no name there. */
const char* key_name(ImGuiKey k)
{
    static char one[8];
    if (k >= ImGuiKey_A && k <= ImGuiKey_Z) {
        one[0] = (char)('A' + (k - ImGuiKey_A));
        one[1] = 0;
        return one;
    }
    if (k >= ImGuiKey_0 && k <= ImGuiKey_9) {
        one[0] = (char)('0' + (k - ImGuiKey_0));
        one[1] = 0;
        return one;
    }
    if (k >= ImGuiKey_F1 && k <= ImGuiKey_F12) {
        snprintf(one, sizeof one, "F%d", 1 + (k - ImGuiKey_F1));
        return one;
    }
    if (k >= ImGuiKey_Keypad0 && k <= ImGuiKey_Keypad9) {
        snprintf(one, sizeof one, "Num%d", (int)(k - ImGuiKey_Keypad0));
        return one;
    }
    switch (k) {
    case ImGuiKey_Space: return "Space";
    case ImGuiKey_Enter:
    case ImGuiKey_KeypadEnter: return "Enter";
    case ImGuiKey_Tab: return "Tab";
    case ImGuiKey_Backspace: return "Backspace";
    case ImGuiKey_LeftShift:
    case ImGuiKey_RightShift: return "Shift";
    case ImGuiKey_LeftCtrl:
    case ImGuiKey_RightCtrl: return "Ctrl";
    case ImGuiKey_LeftAlt:
    case ImGuiKey_RightAlt: return "Alt";
    case ImGuiKey_UpArrow: return "Up";
    case ImGuiKey_DownArrow: return "Down";
    case ImGuiKey_LeftArrow: return "Left";
    case ImGuiKey_RightArrow: return "Right";
    case ImGuiKey_Insert: return "Insert";
    case ImGuiKey_Delete: return "Delete";
    case ImGuiKey_Home: return "Home";
    case ImGuiKey_End: return "End";
    case ImGuiKey_PageUp: return "PageUp";
    case ImGuiKey_PageDown: return "PageDown";
#ifndef __APPLE__
    case ImGuiKey_CapsLock: return "CapsLock";
#endif
    case ImGuiKey_Minus: return "Minus";
    case ImGuiKey_Equal: return "Equals";
    case ImGuiKey_LeftBracket: return "LBracket";
    case ImGuiKey_RightBracket: return "RBracket";
    case ImGuiKey_Semicolon: return "Semicolon";
    case ImGuiKey_Apostrophe: return "Quote";
    case ImGuiKey_Comma: return "Comma";
    case ImGuiKey_Period: return "Period";
    case ImGuiKey_Slash: return "Slash";
    case ImGuiKey_Backslash: return "Backslash";
    case ImGuiKey_GraveAccent: return "Grave";
    default: return nullptr;
    }
}

/* ---- the launcher -------------------------------------------------------------- */

enum class Panel { None, Mods, Dlc, Settings, Drivers, Trophies, Update, Credits };

#ifdef DOD3_SELF_UPDATE
/* A release's notes (GitHub Markdown) as the Update panel shows them: one
 * entry per paragraph, heading or list item; the emphasis and the links'
 * addresses left out. */
struct NoteLine {
    std::string text;
    bool heading = false, item = false;
};
std::vector<NoteLine> note_lines(const std::string& md)
{
    std::vector<NoteLine> out;
    for (size_t at = 0; at < md.size();) {
        size_t e = md.find('\n', at);
        if (e == std::string::npos) e = md.size();
        std::string l = md.substr(at, e - at);
        at = e + 1;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        const size_t s = l.find_first_not_of(" \t");
        if (s == std::string::npos) continue;
        l.erase(0, s);
        NoteLine n;
        if (!l.compare(0, 2, "- ") || !l.compare(0, 2, "* ")) {
            n.item = true;
            l.erase(0, 2);
        } else if (l[0] == '#') {
            n.heading = true;
            l.erase(0, std::min(l.size(), l.find_first_not_of("# ")));
        } else if (l.size() > 4 && !l.compare(0, 2, "**") && l.find("**", 2) == l.size() - 2) {
            n.heading = true;   /* a paragraph that is all bold: the notes' section headings */
        }
        for (size_t i = 0; i < l.size(); i++) {
            if (l[i] == '[') {   /* [text](address): the text */
                const size_t mid = l.find("](", i), end = mid == std::string::npos ? mid : l.find(')', mid);
                if (end != std::string::npos) {
                    n.text += l.substr(i + 1, mid - i - 1);
                    i = end;
                    continue;
                }
            }
            if (l[i] == '*' && i + 1 < l.size() && l[i + 1] == '*') {   /* **bold** */
                i++;
                continue;
            }
            if (l[i] != '`') n.text += l[i];
        }
        out.push_back(n);
    }
    return out;
}
#endif

const float kPanelSlide = 0.25f;   /* seconds a panel takes to come in */
/* the footer's links: the port's page, and where its author can be thanked */
const char kGithubUrl[] = "https://github.com/soyjxck/dod3-recomp";
const char kKofiUrl[] = "https://ko-fi.com/soyjack";
const char kOffNote[] = TR_NOOP("Switched off: the game starts without it. Its files are kept, to switch it on again.");
std::vector<std::pair<std::string, std::string>> mod_filter()
{
    return { { tr("Drakengard 3 packages and archives (.pkg, .zip)"), "*.pkg;*.zip" }, { tr("All files"), "*.*" } };
}

struct Launcher : Kit {
    fs::path base, ini;
    Status have;
    ImTextureData* art = nullptr;
    ImTextureData *icon_github = nullptr, *icon_kofi = nullptr;   /* the footer links', made at the size first drawn */

    /* the panel open, and the keyboard's or a pad's way in and out of it */
    Panel panel = Panel::None;
    double panel_at = kLongAgo;
    bool focus_panel = false;          /* opened by them: its first item takes the focus */
    Panel refocus = Panel::None;       /* closed by them: its menu entry takes the focus */

    /* adding or removing: the files being recognised, then the plan, then the install */
    enum class Flow { Idle, Review, Working, Done, Failed };
    Flow flow = Flow::Idle;
    FileChecks checks;
    InstallJob job;
    Plan plan;
    std::vector<std::string> notes, removing;
    bool remove_legacy = false;   /* a mod an older setup installed: removing it takes the update */
    struct ModState {
        bool on = true, switchable = false;
    };
    std::map<std::string, ModState> mod_states;   /* each installed mod's */
    std::map<std::string, ModInfo> mod_abouts;    /* what was kept of each mod package (install.h) */
    std::map<std::string, std::string> card_notes;   /* a card, by its title: why its switch did not turn */

    /* the settings */
    std::map<std::string, std::string> kv;   /* dod3.ini */
    TrophiesPanel trophies;
    LanguagePage ask;   /* the first start: which language */
    std::vector<Dod3RowSpec> rows;
#ifdef __ANDROID__
    /* the GPU driver page (src/os/android/gpu_drivers.h) */
    std::vector<dod3drivers::Driver> drivers;
    std::vector<dod3drivers::Asset> drv_assets;
    dod3drivers::Job drv_job;
    std::string drv_repo, drv_remove_ask;
    int drv_page = 0;   /* 0 installed, 1 repositories, 2 a repository's packages */
#endif
    int tab = kDisplay;
    const char* sliding = nullptr;          /* a range row whose slider the mouse is dragging (its key) */
    int capture = -1, capture_frames = 0;   /* a key binding being set */
    float bind_labels_w = 0;                /* the keyboard list's widest label, this frame */

#ifdef DOD3_SELF_UPDATE
    /* updates (install/update.h) */
    fs::path prog;                     /* what an update replaces: the program's own folder; the Mac's app */
    UpdateCheck upd;
    std::unique_ptr<UpdateJob> ujob;   /* made again for each try */
    bool upd_found = false;
    std::vector<NoteLine> upd_notes;
#endif

    /* tests (the header) */
    struct {
        std::string grab;
        bool quit = false, install = false, update = false;
        std::vector<ImGuiKey> keys;   /* DOD3_LAUNCHER_KEYS */
        size_t next_key = 0;
    } tests;

    bool working() const
    {
#ifdef DOD3_SELF_UPDATE
        if (ujob && ujob->running()) return true;
#endif
#ifdef __ANDROID__
        if (drv_job.busy()) return true;
#endif
        return flow == Flow::Working;
    }
    float panel_in() const { return panel == Panel::None ? 0.0f : ease_out((float)(now - panel_at) / kPanelSlide); }

    void open_panel(Panel p)
    {
#ifdef __ANDROID__
        if (p == Panel::Drivers) drivers_refresh();
#endif
        panel = p;
        panel_at = now;
        focus_panel = ImGui::GetIO().NavVisible;
    }

    void take_focus()
    {
        if (!focus_panel) return;
        ImGui::SetKeyboardFocusHere();
        focus_panel = false;
    }

    /* ---- adding and removing ---- */

    void add(const std::vector<fs::path>& paths)
    {
        if (paths.empty()) return;
        notes.clear();
        checks.add(paths);
        flow = Flow::Review;
    }

    void poll_checks()
    {
        for (const FileChecks::Finished& f : checks.take_finished()) {
            if (f.src.kind == SourceKind::Disc || f.src.kind == SourceKind::Eboot)
                notes.push_back(trf("{1}: this is the game itself. To install it again, use Game Files.", f.name));
            else if (!f.src.set())
                notes.push_back(f.name + ": " + f.err);
            else if (const std::string clash = mod_conflict(base, f.src); !clash.empty())
                notes.push_back(f.name + ": " + clash + ".");
            else
                plan_add(plan, f.src);
        }
    }

    bool plan_empty() const
    {
        return plan.dlc.empty() && plan.mods.empty() && !plan.update.set() && plan.remove_ids.empty() &&
               !plan.remove_mods;
    }
    bool remove_blocked() const { return remove_legacy && !plan.update.set(); }

    void start_remove(const std::vector<std::string>& ids, const std::string& name)
    {
        plan = Plan();
        notes.clear();
        removing = { name };
        remove_legacy = false;
        for (const std::string& id : ids) {
            if (mod_removable(base, id))
                plan.remove_ids.push_back(id);
            else
                remove_legacy = true;
        }
        if (remove_legacy) plan.remove_mods = true;   /* with the update, as the setup did */
        flow = Flow::Review;
    }

    void start_install()
    {
        job.start(base, plan);
        flow = Flow::Working;
    }

    void end_flow()
    {
        card_notes.clear();
        flow = Flow::Idle;
        plan = Plan();
        notes.clear();
        removing.clear();
        remove_legacy = false;
    }

    /* what is installed, read again */
    void refresh()
    {
        have = installed(base);
        mod_states.clear();
        mod_abouts.clear();
        for (const auto& m : have.mods) {
            mod_states[m.first] = { mod_enabled(base, m.first), mod_switchable(base, m.first) };
            if (!known_mod(m.first)) mod_abouts[m.first] = mod_info(base, m.first);
        }
    }
    /* are all of these on; can all of them be switched */
    bool all_on(const std::vector<std::string>& ids) const
    {
        for (const std::string& id : ids)
            if (const auto it = mod_states.find(id); it != mod_states.end() && !it->second.on) return false;
        return true;
    }
    bool all_switchable(const std::vector<std::string>& ids) const
    {
        for (const std::string& id : ids)
            if (const auto it = mod_states.find(id); it == mod_states.end() || !it->second.switchable) return false;
        return !ids.empty();
    }

    /* a mod's installed parts switched off or on: their files moved (no install) */
    void switch_mod(const std::vector<std::string>& ids, const std::string& name, bool on)
    {
        std::string err;
        bool moved = true;
        for (const std::string& id : ids) moved = moved && set_mod_enabled(base, id, on, &err);
        refresh();
        /* why not stays on the card: it is a sentence, and may name another mod to switch off */
        card_notes.erase(name);
        if (!moved) card_notes[name] = err + ".";
        const char* shown = tr(name.c_str());   /* a mod the setup knows by name: in the player's language */
        if (moved)
            say(on ? trf("{1} on", shown) : trf("{1} off", shown));
        else
            say(on ? trf("{1} was not switched on", shown) : trf("{1} was not switched off", shown));
    }

    /* ---- dod3.ini ---- */

    /* a key set in memory, or with nullptr back to its default. The process's
     * environment takes it too: the game is started by this process, and a
     * key already there (dod3.env's, or the one the app read before this
     * window) is one load_settings_file would leave as it was. */
    void put(const std::string& key, const char* v)
    {
        if (v)
            kv[key] = v;
        else
            kv.erase(key);
        if (key == "DOD3_UI_LANGUAGE")
            dod3::set_language(v ? v : "");   /* this window's own language, at once */
        else if (v)
            dod3_setenv(key.c_str(), v, 1);
        else
            dod3_unsetenv(key.c_str());
    }
    /* the keys written to the file; the toast says `said`, or that it failed */
    void save(const std::vector<std::pair<std::string, const char*>>& keys, const std::string& said = "")
    {
        say(!dod3::ini_write(ini, keys) ? tr("Could not save dod3.ini") : said.empty() ? tr("Saved") : said);
    }

    /* ---- the title's side: the menu, the footer ---- */

    std::string mods_summary() const
    {
        std::vector<std::string> parts;
        const std::vector<std::string> es = installed_parts(kSpanish, have);
        if (!es.empty()) parts.push_back(all_on(es) ? tr("Spanish translation") : tr("Spanish translation (off)"));
        const std::vector<std::string> ru = installed_parts(kRussian, have);
        if (!ru.empty()) parts.push_back(all_on(ru) ? tr("Russian translation") : tr("Russian translation (off)"));
        const auto turkish = installed_parts(kTurkish, have);
        if (!turkish.empty())
            parts.push_back(all_on(turkish) ? tr("Turkish translation") : tr("Turkish translation (off)"));
        if (has_mod(have, "UNDUB")) parts.push_back(tr("DLC Undub"));
        size_t other = 0;
        for (const auto& m : have.mods) other += !known_mod(m.first);
        if (other) parts.push_back(trnf(other, "{1} other", "{1} others", other));
        return parts.empty() ? tr("None installed") : join(parts);
    }

#ifdef __ANDROID__
    /* ---- the GPU driver page ------------------------------------------------ */

    std::string driver_selected() const
    {
        const auto it = kv.find("RSX_VULKAN_DRIVER");
        return it == kv.end() ? std::string() : it->second;
    }

    std::string drivers_summary() const
    {
        const std::string id = driver_selected();
        if (id.empty()) return tr("System");
        for (const dod3drivers::Driver& d : drivers)
            if (d.id == id) return d.name;
        return id;
    }

    void drivers_refresh() { drivers = dod3drivers::installed(); }

    void driver_select(const std::string& id)
    {
        std::string shown = id;
        for (const dod3drivers::Driver& d : drivers)
            if (d.id == id) shown = d.name;
        const std::string said = id.empty() ? tr("The system's driver at the next start")
                                            : trf("{1} at the next start", shown);
        if (id.empty()) {
            put("RSX_VULKAN_DRIVER", nullptr);
            save({ { "RSX_VULKAN_DRIVER", nullptr } }, said);
        } else {
            put("RSX_VULKAN_DRIVER", id.c_str());
            save({ { "RSX_VULKAN_DRIVER", id.c_str() } }, said);
        }
    }
#endif

    std::string settings_summary() const
    {
        std::vector<std::string> parts;
        for (const char* key : { "RSX_SCALE", "DOD3_FPS", "RSX_DISPLAY", "PS3_CONSOLE_MODE" })
            for (const Dod3RowSpec& r : rows)
                if (!strcmp(r.key, key)) {
                    std::string v = value_text(r);
                    const size_t paren = v.find(" (");
                    if (paren != std::string::npos) v.resize(paren);
                    if (!strcmp(key, "DOD3_FPS") && !v.empty() && v[0] >= '0' && v[0] <= '9') v = trf("{1} fps", v);
                    parts.push_back(v);
                }
        return join(parts);
    }

    /* the accent bar of a menu entry, grown in from the middle by `a` */
    void entry_bar(ImDrawList* dl, float x, float cy, float h, float a)
    {
        const float bh = h * 0.8f * a;
        if (a > 0.01f) dl->AddRectFilled(ImVec2(x - px(14), cy - bh / 2), ImVec2(x - px(11), cy + bh / 2), kAccent);
    }

    /* Play, the menu's big first entry, with its mark */
    bool play_item(float y, bool enabled)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float x = edge_l(72), h = px(64);
        ImGui::SetCursorScreenPos(ImVec2(x - px(20), y));
        ImGui::BeginDisabled(!enabled);
        const bool pressed = hit("##play", ImVec2(px(420), h)) && cooldown == 0;
        const bool hot = enabled && hot_item();
        ImGui::EndDisabled();
        float& a = anim_of(ImGui::GetItemID());
        approach(a, hot ? 1.0f : 0.0f, 16.0f);
        const char* play = tr("Play");
        const ImVec2 ls = text_size(F.display, 34, play);
        const float tx = x + px(12) * a, ty = y + (h - ls.y) / 2, cy = ty + ls.y / 2;
        entry_bar(dl, x, cy, ls.y, a);
        const float r = px(9);
        const ImVec2 c(tx + r * 0.6f, cy);
        dl->AddTriangleFilled(ImVec2(c.x - r * 0.55f, c.y - r), ImVec2(c.x - r * 0.55f, c.y + r), ImVec2(c.x + r, c.y),
                              mix(kAccent, kAccentHi, a));
        dl->AddText(F.display, px(34), ImVec2(tx + px(28), ty),
                    enabled ? mix(kText, IM_COL32(255, 255, 255, 255), a) : alpha(kText, 0.3f), play);
        return pressed && enabled;
    }

    /* one of the other entries, with a line under it (`sub`); true when chosen */
    bool menu_item(const char* id, const char* label, const char* sub, float y, bool active, bool enabled)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float x = edge_l(72), h = px(52);
        ImGui::SetCursorScreenPos(ImVec2(x - px(20), y));
        ImGui::BeginDisabled(!enabled);
        const bool pressed = hit(id, ImVec2(px(420), h)) && cooldown == 0;
        const bool hot = enabled && hot_item();
        ImGui::EndDisabled();
        float& a = anim_of(ImGui::GetItemID());
        approach(a, hot || active ? 1.0f : 0.0f, 16.0f);
        const ImVec2 ls = text_size(F.medium, 22, label);
        const float tx = x + px(12) * a, ty = y + (sub ? px(4) : (h - ls.y) / 2);
        entry_bar(dl, x, ty + ls.y / 2, ls.y, a);
        dl->AddText(F.medium, px(22), ImVec2(tx, ty),
                    enabled ? mix(alpha(kText, 0.72f), kText, a) : alpha(kText, 0.3f), label);
        if (sub && *sub)
            dl->AddText(F.regular, px(13), ImVec2(tx, ty + ls.y + px(1)), alpha(kDim, 0.65f + 0.35f * a),
                        fit_line(F.regular, px(13), sub, px(400)).c_str());
        return pressed && enabled;
    }

    int menu()
    {
        /* while files are being recognised, leaving would wait for them with the window still */
        const bool busy = working() || checks.pending() > 0;
        /* The entries after Play, which the footer's line must clear: the
         * footer's version and its Game Files and Credits links sit at
         * edge_b(52), and a menu entry's hit box is a row 420 wide by 52
         * high. Without the room, the last entry (Quit) takes the clicks
         * meant for the Game Files link above it. */
        int entries = 3;   /* Settings, Trophies, Quit */
#ifdef PS3RECOMP_HOST_CONSOLE
        entries += 1;      /* Game Files */
#else
        entries += 2;      /* Mods, DLC */
#endif
#ifdef __ANDROID__
        entries += 1;      /* GPU Drivers */
#endif
        const float menu_h = px(84) + (entries - 1) * px(62) + px(52);
        float y = std::min(H * 0.36f, edge_b(52) - px(14) - menu_h);
        int result = kGoOn;
#ifdef PS3RECOMP_HOST_CONSOLE
        const bool can_play = !busy && have.ready();   /* a console installs the game from here first */
#else
        const bool can_play = !busy;
#endif
        if (play_item(y, can_play)) result = kPlay;
        /* Enter, or a pad's confirm button, plays straight away when nothing
         * shows the focus yet (ImGui's first press only shows it) */
        if (!ImGui::GetIO().NavVisible && panel == Panel::None && can_play && capture < 0 && cooldown == 0 &&
            confirm_pressed())
            result = kPlay;
        y += px(84);
        auto open = [&](Panel p) {
            if (panel == p) {   /* its own entry again: closed, unless an install is running in it */
                if (!working()) panel = Panel::None;
                return;
            }
            open_panel(p);
        };
        auto back_here = [&](Panel p) {
            if (refocus != p) return;
            ImGui::SetKeyboardFocusHere();
            refocus = Panel::None;
        };
#ifdef PS3RECOMP_HOST_CONSOLE
        /* a console: the game, the DLC and mods are installed by the device
         * setup, from the title's install folder (src/ui/device_setup.cpp);
         * there are no file pickers for the Mods and DLC pages to add with */
        if (menu_item("##gamefiles", tr("Game Files"), setup_summary().c_str(), y, false, !busy) && cooldown == 0)
            result = kGameFiles;
        y += px(62);
#else
        back_here(Panel::Mods);
        if (menu_item("##mods", tr("Mods"), mods_summary().c_str(), y, panel == Panel::Mods, true)) open(Panel::Mods);
        y += px(62);
        const std::string dlc = trf("{1} of {2} installed", have.dlc.size(), known_dlc().size());
        back_here(Panel::Dlc);
        if (menu_item("##dlc", tr("DLC"), dlc.c_str(), y, panel == Panel::Dlc, true)) open(Panel::Dlc);
        y += px(62);
#endif
#ifdef __ANDROID__
        back_here(Panel::Drivers);
        if (menu_item("##drivers", tr("GPU Drivers"), drivers_summary().c_str(), y, panel == Panel::Drivers, true))
            open(Panel::Drivers);
        y += px(62);
#endif
        back_here(Panel::Settings);
        if (menu_item("##settings", tr("Settings"), settings_summary().c_str(), y, panel == Panel::Settings, true))
            open(Panel::Settings);
        y += px(62);
        back_here(Panel::Trophies);
        if (menu_item("##trophies", tr("Trophies"), trophies.summary().c_str(), y, panel == Panel::Trophies, true))
            open(Panel::Trophies);
        y += px(62);
        if (menu_item("##quit", tr("Quit"), nullptr, y, false, !working())) result = kQuit;
        return result;
    }

    /* a link of the footer, ending at `right`: its icon and its name, the page
     * opened in the browser; its left edge comes back */
    float link(const char* id, ImTextureData* icon, const char* name, const char* url, float right, float y)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 ts = text_size(F.semibold, 13, name);
        const float is = icon ? (float)icon->Width : px(16), gap = px(7);
        const ImVec2 p(std::floor(right - is - gap - ts.x), y);
        ImGui::SetCursorScreenPos(ImVec2(p.x - px(6), p.y - px(4)));
        const bool pressed = hit(id, ImVec2(is + gap + ts.x + px(12), ts.y + px(8)));
        const bool hot = hot_item();
        const ImU32 col = hot ? kText : alpha(kDim, 0.9f);
        const float iy = std::floor(p.y + (ts.y - is) / 2);
        if (icon)
            dl->AddImage(icon->GetTexRef(), ImVec2(p.x, iy), ImVec2(p.x + is, iy + is), ImVec2(0, 0), ImVec2(1, 1),
                         col);
        const float tx = p.x + is + gap;
        dl->AddText(F.semibold, px(13), ImVec2(tx, p.y), col, name);
        if (hot) dl->AddLine(ImVec2(tx, p.y + ts.y + px(1)), ImVec2(tx + ts.x, p.y + ts.y + px(1)), kAccent, px(1.5f));
        if (pressed && cooldown == 0) open_url(url);
        return p.x;
    }

    int footer()
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float y = edge_b(52);
        const std::string v = trf("Version {1}", DOD3_VERSION_SHOWN);
        dl->AddText(F.regular, px(13), ImVec2(edge_l(72), y), alpha(kDim, 0.8f), v.c_str());
        float x = edge_l(72) + text_size(F.regular, 13, v.c_str()).x + px(26);
#ifdef DOD3_SELF_UPDATE
        /* a newer release: its Update panel */
        if (upd_found) {
            const std::string t = trf("Update to {1}", upd.release.label);
            const ImVec2 us = text_size(F.semibold, 13, t.c_str());
            ImGui::SetCursorScreenPos(ImVec2(x - px(6), y - px(4)));
            const bool pressed = hit("##update", ImVec2(us.x + px(26), us.y + px(8)));
            const bool hot = hot_item();
            dl->AddCircleFilled(ImVec2(x + px(3), y + us.y / 2), px(3.5f), kAccentHi);
            dl->AddText(F.semibold, px(13), ImVec2(x + px(14), y), hot ? kText : kAccentHi, t.c_str());
            if (hot) dl->AddLine(ImVec2(x + px(14), y + us.y + px(1)), ImVec2(x + px(14) + us.x, y + us.y + px(1)), kAccent, px(1.5f));
            if (pressed && cooldown == 0) open_panel(Panel::Update);
            x += us.x + px(14) + px(26);
        }
#endif
#ifdef PS3RECOMP_HOST_CONSOLE
        /* a console: no installer window (Setup, in the menu, installs) */
        const ImVec2 gp(x - px(26), y), gs(0, 0);
        const bool pressed = false, busy = false;
#else
        /* Game Files: the installer, for the disc or the update */
        const char* gf = tr("Game Files");
        const ImVec2 gs = text_size(F.semibold, 13, gf);
        const ImVec2 gp(x, y);
        ImGui::SetCursorScreenPos(ImVec2(gp.x - px(6), gp.y - px(4)));
        const bool busy = working() || checks.pending() > 0;
        ImGui::BeginDisabled(busy);
        const bool pressed = hit("##gamefiles", ImVec2(gs.x + px(12), gs.y + px(8)));
        const bool hot = hot_item();
        ImGui::EndDisabled();
        dl->AddText(F.semibold, px(13), gp, busy ? alpha(kDim, 0.4f) : hot ? kText : alpha(kDim, 0.9f), gf);
        if (hot) dl->AddLine(ImVec2(gp.x, gp.y + gs.y + px(1)), ImVec2(gp.x + gs.x, gp.y + gs.y + px(1)), kAccent, px(1.5f));
#endif
        /* Credits: whose work the port is built on */
        {
            const char* cr = tr("Credits");
            const ImVec2 cs = text_size(F.semibold, 13, cr);
            const ImVec2 cp(gp.x + gs.x + px(26), y);
            ImGui::SetCursorScreenPos(ImVec2(cp.x - px(6), cp.y - px(4)));
            if (refocus == Panel::Credits) {
                ImGui::SetKeyboardFocusHere();
                refocus = Panel::None;
            }
            const bool cpressed = hit("##credits", ImVec2(cs.x + px(12), cs.y + px(8)));
            const bool chot = hot_item();
            dl->AddText(F.semibold, px(13), cp, chot ? kText : alpha(kDim, 0.9f), cr);
            if (chot) dl->AddLine(ImVec2(cp.x, cp.y + cs.y + px(1)), ImVec2(cp.x + cs.x, cp.y + cs.y + px(1)), kAccent, px(1.5f));
            if (cpressed && cooldown == 0 && !working()) {
                if (panel == Panel::Credits)
                    panel = Panel::None;
                else
                    open_panel(Panel::Credits);
            }
        }
#ifndef PS3RECOMP_HOST_CONSOLE   /* (a console has no browser to open them in) */
        /* at the right, the port's page on GitHub and its author's on Ko-fi */
        if (!icon_github) {
            const int size = std::clamp((int)std::lround(px(16)), 12, 128);
            icon_github = outline_texture(kIconGithubXY, kIconGithubCounts, (int)std::size(kIconGithubCounts), size);
            icon_kofi = outline_texture(kIconKofiXY, kIconKofiCounts, (int)std::size(kIconKofiCounts), size);
        }
        const float kofi_x = link("##kofi", icon_kofi, "Ko-fi", kKofiUrl, edge_r(56), y);
        link("##github", icon_github, "GitHub", kGithubUrl, kofi_x - px(26), y);
#endif
        return pressed && cooldown == 0 && !busy ? kGameFiles : kGoOn;
    }

#ifdef PS3RECOMP_HOST_CONSOLE
    /* ---- Game Files, on a console: what is installed ---- */

    std::string setup_summary() const
    {
        if (!have.disc) return tr("The game is needed");
        if (update_required() && !have.update) return tr("The update is needed");
        return trf("Installed{1}{2} of {3} DLC", kSep, have.dlc.size(), known_dlc().size());
    }
#endif

    /* ---- the Credits panel ---- */

    /* Whose work the port is built on: a name, what it does here (in the
     * player's language) and its owner's line, as THIRD_PARTY_NOTICES.md has
     * them; the vendors' upscalers where this build has them. */
    void credits_panel(ImVec2 body, ImVec2 size)
    {
        struct Credit {
            const char* name;
            const char* role;
            const char* owner;
        };
        static const Credit credits[] = {
            { "Drakengard 3 Recompiled", TR_NOOP("This port of the game."),
              "© 2026 soyjxck and the dod3-recomp contributors. MIT." },
            { "ps3recomp", TR_NOOP("The recompiler, the runtime and the PS3 libraries."),
              "© 2026 Ned Heller / sp00nznet. MIT." },
#ifdef _WIN32
#ifdef DOD3_DLSS
            { "NVIDIA DLSS", TR_NOOP("The DLSS upscaler, on NVIDIA RTX graphics cards."),
              "© NVIDIA Corporation. NVIDIA, NVIDIA RTX and GeForce RTX are trademarks of NVIDIA Corporation. "
              "NVIDIA RTX SDKs License." },
#endif
            { "AMD FidelityFX Super Resolution", TR_NOOP("The FSR upscalers and frame generation."),
              "© Advanced Micro Devices, Inc. MIT." },
            { "Intel XeSS", TR_NOOP("The XeSS upscaler."), "© Intel Corporation. Intel Simplified Software License." },
#endif
            { "Dear ImGui", TR_NOOP("The interface of this launcher and of the setup."),
              "© 2014-2026 Omar Cornut. MIT." },
            { "Inter", TR_NOOP("The typeface of this launcher and of the setup."),
              "© 2016 The Inter Project Authors. SIL Open Font License 1.1." },
#ifndef PS3RECOMP_HOST_CONSOLE
            { "SDL3, SDL_GameControllerDB", TR_NOOP("Controllers."), "The SDL authors and community. zlib licence." },
#endif
            { "zlib", TR_NOOP("Decompression."), "© Jean-loup Gailly and Mark Adler. zlib licence." },
#if defined(_WIN32) || defined(__APPLE__) || defined(__linux__)
            { "Recomp Achievements, rcheevos, cJSON", TR_NOOP("RecompLauncher's achievements."),
              "© 2026 Ripalda, its own licence. rcheevos, cJSON: MIT." },
#endif
            { "Roboto, Macondo", TR_NOOP("The letters of the button prompts."),
              "© Google, Apache-2.0. © John Vargas Beltrán, SIL Open Font License 1.1." },
            { "stb, minimp3, glslang, SPIRV-Tools, SPIRV-Cross, Octicons, Simple Icons",
              TR_NOOP("Images, sound tables, shader translation and the link icons."),
              "Their authors, under MIT, CC0, BSD-3-Clause, Apache-2.0 or public domain terms." },
        };
        const int n = (int)std::size(credits);
        const float foot = body.y + size.y - px(44);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddLine(ImVec2(body.x, foot - px(16)), ImVec2(body.x + size.x, foot - px(16)), kLine);
        foot_note(body.x, foot, body.x + size.x,
                  tr("The full notices and each licence's text are in the files beside the game. This project is not "
                     "affiliated with or endorsed by Square Enix, Access Games or Sony Interactive Entertainment."));
        const float gap = px(28), cw = (size.x - gap) / 2;
        for (int col = 0; col < 2; col++) {
            ImGui::SetCursorScreenPos(ImVec2(body.x + (float)col * (cw + gap), body.y));
            ImGui::BeginChild(col ? "##credits1" : "##credits0", ImVec2(cw, size.y - px(64)), ImGuiChildFlags_None,
                              ImGuiWindowFlags_NoBackground);
            drag_scroll();
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, px(3)));
            for (int i = col ? (n + 1) / 2 : 0; i < (col ? n : (n + 1) / 2); i++) {
                para(F.semibold, 15, kText, credits[i].name);
                para(F.regular, 13, kDim, tr(credits[i].role));
                para(F.regular, 12, kFaint, credits[i].owner);
                ImGui::Dummy(ImVec2(0, px(11)));
            }
            ImGui::PopStyleVar();
            ImGui::EndChild();
        }
    }

    /* ---- the Mods and DLC panels ---- */

    /* the switch at a card's top right, for the mod's installed parts `ids`;
     * false if they cannot be switched (the undub, or installed without a list) */
    bool card_switch(const std::vector<std::string>& ids, const std::string& name, float right, float y)
    {
        if (!all_switchable(ids)) return false;
        const bool on = all_on(ids);
        const ImVec2 back = ImGui::GetCursorScreenPos(), ts = toggle_size();
        ImGui::SetCursorScreenPos(ImVec2(right - ts.x, y));
        ImGui::PushID(name.c_str());
        if (toggle("##on", on)) switch_mod(ids, name, !on);
        ImGui::PopID();
        const char* t = on ? tr("On") : tr("Off");
        const ImVec2 ls = text_size(F.semibold, 13, t);
        ImGui::GetWindowDrawList()->AddText(F.semibold, px(13), ImVec2(right - ts.x - px(10) - ls.x, y + (ts.y - ls.y) / 2),
                                            on ? kText : kDim, t);
        ImGui::SetCursorScreenPos(back);
        return true;
    }

    void mod_card(const ModGroup& g)
    {
        const std::vector<std::string> ids = installed_parts(g, have);
        const int in = (int)ids.size();
        const bool on = all_on(ids);
        card_begin();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float right = card_x1 - px(18);
        label(F.semibold, 19, kText, tr(g.title));
        const ImVec2 tp = ImGui::GetItemRectMin();
        if (!(in > 0 && card_switch(ids, g.title, right, tp.y - px(1)))) {
            if (in == (int)g.parts.size())
                pill(dl, ImVec2(right, tp.y + px(2)), tr("Installed"), kOk);
            else if (in > 0)
                pill(dl, ImVec2(right, tp.y + px(2)), tr("Partly installed"), kWarn);
            else
                pill(dl, ImVec2(right, tp.y + px(2)), tr("Not installed"), kFaint);
        }
        para(F.medium, 13, kDim, tr(g.by));
        ImGui::Dummy(ImVec2(0, px(4)));
        para(F.regular, 14, alpha(kText, 0.82f), tr(g.about));
        if (in > 0 && !on) {
            ImGui::Dummy(ImVec2(0, px(4)));
            para(F.medium, 13, kWarn, tr(kOffNote));
        }
        if (const auto why = card_notes.find(g.title); why != card_notes.end()) {
            ImGui::Dummy(ImVec2(0, px(4)));
            para(F.medium, 13, kErr, why->second.c_str());
        }
        if (g.parts.size() > 1 || in < (int)g.parts.size()) {
            ImGui::Dummy(ImVec2(0, px(4)));
            for (const ModPart& p : g.parts) {
                const bool part_in = has_mod(have, p.id);
                list_row(part_in ? kTickMark : kRingMark, part_in && on ? kOk : kFaint, tr(p.name),
                         part_in && on ? kText : kDim, p.needs ? tr(p.needs) : nullptr);
            }
        }
        if (&g == &kUndub && !have.dlc.count("ADDJAPANESEVOICE")) {
            ImGui::Dummy(ImVec2(0, px(4)));
            para(F.medium, 13, kWarn, tr("Needs the Japanese Voice Pack: add its package on the DLC page first."));
        }
        if (in > 0) {
            ImGui::Dummy(ImVec2(0, px(8)));
            ImGui::PushID(g.title);
            if (button(tr("Remove"), 0, ButtonKind::Danger)) start_remove(ids, g.title);
            ImGui::PopID();
        }
        card_end();
    }

    /* a mod the setup does not know by name: any other package for the game,
     * or a movie archive */
    void other_mod_card(const std::string& id, const std::string& name)
    {
        const auto about = mod_abouts.find(id);
        card_begin();
        label(F.semibold, 17, kText, name.c_str());
        card_switch({ id }, name, card_x1 - px(18), ImGui::GetItemRectMin().y - px(2));
        if (about != mod_abouts.end()) {
            const std::string from = mod_source_line(about->second);
            if (!from.empty()) para(F.medium, 13, kDim, from.c_str());
        }
        if (!all_on({ id })) {
            ImGui::Dummy(ImVec2(0, px(2)));
            para(F.medium, 13, kWarn, tr(kOffNote));
        }
        if (const auto why = card_notes.find(name); why != card_notes.end()) {
            ImGui::Dummy(ImVec2(0, px(2)));
            para(F.medium, 13, kErr, why->second.c_str());
        }
        if (about != mod_abouts.end())
            for (const std::string& n : mod_notes(about->second)) {
                ImGui::Dummy(ImVec2(0, px(2)));
                para(F.regular, 13, alpha(kText, 0.82f), n.c_str());
            }
        ImGui::Dummy(ImVec2(0, px(6)));
        ImGui::PushID(id.c_str());
        if (button(tr("Remove"), 0, ButtonKind::Danger)) start_remove({ id }, name);
        ImGui::PopID();
        card_end();
    }

    /* the foot of a panel: the Add buttons and a line of text */
    void panel_foot(ImVec2 body, ImVec2 size, const char* note, Panel p)
    {
        const float y = body.y + size.y - px(44);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddLine(ImVec2(body.x, y - px(16)), ImVec2(body.x + size.x, y - px(16)), kLine);
        ImGui::SetCursorScreenPos(ImVec2(body.x, y));
        take_focus();
        add_buttons(p);
        foot_note(ImGui::GetItemRectMax().x + px(18), y, body.x + size.x, note);
    }

    /* the line of text beside a panel's buttons (their top at y): centred on
     * them once it is longer than the two lines that fit below their top */
    void foot_note(float x, float y, float right, const char* note)
    {
        const float h = text_size(F.regular, 13, note, right - x).y;
        const float ty = std::min(y + px(4), y + (px(40) - h) / 2);
        ImGui::GetWindowDrawList()->AddText(F.regular, px(13), ImVec2(x, ty), kDim, note, nullptr, right - x);
    }

    /* Add Files / Add Folder on the Mods panel; Add DLC Packages on the DLC one */
    void add_buttons(Panel p)
    {
        const bool mods = p == Panel::Mods;
        if (button(mods ? tr("Add Files...") : tr("Add DLC Packages..."), 0, ButtonKind::Main))
            add(ui_pick_files(mods ? tr("Add mods") : tr("Add DLC packages"), mod_filter()));
        if (mods) {
            ImGui::SameLine(0, px(10));
            if (button(tr("Add Folder..."), 0)) {
                const fs::path f = ui_pick_folder(tr("A mod's folder (the DLC Undub's holds GAME and ISO)"));
                if (!f.empty()) add({ f });
            }
        }
    }

    void mods_panel(ImVec2 body, ImVec2 size)
    {
        panel_foot(body, size,
                   tr("Any mod package for the game (.pkg), a movie archive (.zip) or a mod's folder, as "
                      "downloaded. Your own game files are never changed."),
                   Panel::Mods);
        ImGui::SetCursorScreenPos(body);
        ImGui::BeginChild("##mods", ImVec2(size.x, size.y - px(64)), ImGuiChildFlags_NavFlattened,
                          ImGuiWindowFlags_NoBackground);
        drag_scroll();
        mod_card(kSpanish);
        mod_card(kRussian);
        mod_card(kTurkish);
        mod_card(kUndub);
        for (const auto& m : have.mods)
            if (!known_mod(m.first)) other_mod_card(m.first, m.second);
        ImGui::EndChild();
    }

    void dlc_panel(ImVec2 body, ImVec2 size)
    {
        panel_foot(body, size, tr("The PSN packages you own (UP0082-NPUB31251_00-...). No licence files are needed."),
                   Panel::Dlc);
        ImGui::SetCursorScreenPos(body);
        ImGui::BeginChild("##dlc", ImVec2(size.x, size.y - px(64)), ImGuiChildFlags_NavFlattened,
                          ImGuiWindowFlags_NoBackground);
        drag_scroll();
        struct Group {
            const char* title;
            const char* prefix;
        };
        const Group groups[] = { { TR_NOOP("Story"), "ADDSCENARIO" },
                                 { TR_NOOP("Voices"), "ADDJAPANESEVOICE" },
                                 { TR_NOOP("Music"), "ADDSONG" },
                                 { TR_NOOP("Outfits and Weapons"), "ADDWEAPONCLOTHE" } };
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float cw = (ImGui::GetContentRegionAvail().x - px(12)) / 2;
        for (const Group& g : groups) {
            label(F.semibold, 13, kDim, tr(g.title));
            ImGui::Dummy(ImVec2(0, px(2)));
            int col = 0;
            for (const DlcInfo& d : known_dlc()) {
                if (strncmp(d.id, g.prefix, strlen(g.prefix))) continue;
                const bool in = have.dlc.count(d.id) != 0;
                if (col) ImGui::SameLine(0, px(12));
                const ImVec2 p = ImGui::GetCursorScreenPos(), sz(cw, px(44));
                ImGui::Dummy(sz);
                dl->AddRectFilled(p, p + sz, in ? IM_COL32(255, 255, 255, 12) : IM_COL32(255, 255, 255, 5), px(10));
                if (in)
                    tick(dl, ImVec2(p.x + px(18), p.y + sz.y / 2), kOk);
                else
                    ring(dl, ImVec2(p.x + px(18), p.y + sz.y / 2), kFaint);
                const std::string name = fit_line(F.medium, px(14), tr(d.name), sz.x - px(36) - px(14));
                const ImVec2 ts = text_size(F.medium, 14, name.c_str());
                dl->AddText(F.medium, px(14), ImVec2(p.x + px(36), p.y + (sz.y - ts.y) / 2), in ? kText : kDim,
                            name.c_str());
                col ^= 1;
            }
            ImGui::Dummy(ImVec2(0, px(10)));
        }
        para(F.regular, 13, kFaint,
             tr("The Japanese Voice Pack brings Japanese voices to the main story (Change Outfits/Music > Voice), and "
                "with the DLC Undub to the DLC chapters too."));
        ImGui::EndChild();
    }

    /* ---- adding or removing, in place of the panel's own page ---- */

    void review_page()
    {
        label(F.semibold, 19, kText, !removing.empty() ? trc("heading", "Remove") : tr("Ready to Install"));
        ImGui::Dummy(ImVec2(0, px(6)));
        auto row = [&](const std::string& name, uint64_t bytes, ImU32 col) {
            list_row(kDotMark, col, name.c_str(), kText, bytes ? size_text(bytes).c_str() : nullptr, kFaint, F.medium, 15);
            ImGui::Dummy(ImVec2(0, px(2)));
        };
        for (const std::string& r : removing) row(tr(r.c_str()), 0, kErr);
        if (plan.update.set()) row(tr("Update 1.01"), plan.update.bytes, kOk);
        for (const Source& d : plan.dlc) row(d.name, d.bytes, kOk);
        for (const Source& m : plan.mods) {
            row(tr(m.name.c_str()), m.bytes, kOk);
            if (known_mod(m.id)) continue;
            for (const std::string& n : mod_notes(m.about)) para(F.regular, 13, kWarn, n.c_str());
        }
        checking(checks.pending());
        ImGui::Dummy(ImVec2(0, px(6)));
        for (const std::string& n : notes) para(F.regular, 14, kErr, n.c_str());
        if (needs_voice_pack(plan, have))
            para(F.medium, 14, kWarn,
                 tr("The DLC Undub needs the Japanese Voice Pack: add its package too (or install it first)."));
        if (remove_blocked())
            para(F.medium, 14, kWarn,
                 tr("An older version of the setup installed this mod, without a list of its files. Add the 1.01 "
                    "update package (Add Files) to remove it: the update puts back the files the mod replaced, "
                    "and all the mods are removed."));
        if (remove_legacy && plan.update.set())
            para(F.regular, 14, kDim, tr("All the installed mods are removed, and the update installed again."));
        const uint64_t need = plan.bytes(), space = free_bytes(base);
        if (need)   /* (free_bytes: 0 when the free space is not known) */
            para(F.regular, 13, kFaint,
                 (space ? trf("Needs {1}; {2} free.", size_text(need), size_text(space)) : trf("Needs {1}.", size_text(need)))
                     .c_str());
        const bool full = space && need > space;
        if (full) para(F.medium, 14, kErr, tr("Not enough space on the drive."));
        ImGui::Dummy(ImVec2(0, px(14)));
        const bool can = !checks.pending() && !plan_empty() && !needs_voice_pack(plan, have) && !remove_blocked() && !full;
        take_focus();
        const char* go = !removing.empty() ? tr("Remove") : tr("Install");
        if (button(go, std::max(140.0f, button_width(go) / s),
                   !removing.empty() ? ButtonKind::Danger : ButtonKind::Main, can) ||
            (tests.install && can && frames > 60))
            start_install();
        ImGui::SameLine(0, px(10));
        if (button(tr("Add Files..."), 0, ButtonKind::Quiet, !checks.pending()))
            add(ui_pick_files(tr("Add files"), mod_filter()));
        ImGui::SameLine(0, px(10));
        if (button(tr("Cancel"), 0, ButtonKind::Quiet, !checks.pending())) end_flow();
    }

    void working_page()
    {
        install_progress(job.what(), job.done, job.total);
        ImGui::Dummy(ImVec2(0, px(14)));
        if (button(job.cancel ? tr("Cancelling...") : tr("Cancel"), 0, ButtonKind::Quiet, !job.cancel))
            job.cancel = true;
    }

    void result_page()
    {
        const bool good = flow == Flow::Done;
        label(F.semibold, 19, kText,
              good         ? (!removing.empty() ? tr("Removed") : tr("Installed"))
              : job.cancel ? tr("Cancelled")
                           : tr("Failed"));
        ImGui::Dummy(ImVec2(0, px(6)));
        if (!good && !job.cancel) para(F.regular, 14, kErr, job.error.c_str());
        if (!good)
            para(F.regular, 14, kDim,
                 tr("The part that was being installed has been taken out again; the parts before it "
                    "stay."));
        ImGui::Dummy(ImVec2(0, px(14)));
        const char* done = tr("Done");
        if (button(done, std::max(120.0f, button_width(done) / s), ButtonKind::Main)) end_flow();
    }

    void flow_page(ImVec2 body, ImVec2 size)
    {
        ImGui::SetCursorScreenPos(body);
        ImGui::BeginChild("##flow", size, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);
        drag_scroll();
        if (flow == Flow::Review)
            review_page();
        else if (flow == Flow::Working)
            working_page();
        else
            result_page();
        ImGui::EndChild();
    }

#ifdef DOD3_SELF_UPDATE
    /* ---- the Update panel ---- */

    void start_update()
    {
        ujob = std::make_unique<UpdateJob>();
        ujob->start(prog, upd.release);
    }

    /* the check's answer, and the install's end: a finished install starts
     * the new dod3.exe and closes this one (*result) */
    void poll_update(int* result)
    {
        if (upd.collect() && upd.found) {
            upd_found = true;
            upd_notes = note_lines(upd.release.notes);
            say(trf("{1} is out: Update, at the bottom", upd.release.label));
            if (tests.update) {
                open_panel(Panel::Update);
                start_update();
            }
        }
        if (ujob && ujob->collect()) {
            if (ujob->ok && tests.update) {   /* the new one closes by itself, without a check, its window grabbed apart */
                dod3_setenv("DOD3_LAUNCHER_AUTO", "quit", 1);
                dod3_setenv("DOD3_UPDATE_CHECK", "0", 1);
                if (!tests.grab.empty()) dod3_setenv("DOD3_SETUP_GRAB", (tests.grab + "_after").c_str(), 1);
            }
            if (ujob->ok && update_restart(prog))
                *result = kQuit;
            else if (tests.update) {
                fprintf(stderr, "[launcher] update %s\n", ujob->ok ? "installed, not restarted" : ujob->error.c_str());
                *result = kQuit;
            }
        }
    }

    void update_panel(ImVec2 body, ImVec2 size)
    {
        const Release& r = upd.release;
        if (ujob && (ujob->running() || ujob->ok)) {
            ImGui::SetCursorScreenPos(body);
            ImGui::BeginChild("##updating", size, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);
            drag_scroll();
            if (ujob->ok) {   /* installed, but the new one could not be started */
                label(F.semibold, 19, kText, tr("Installed"));
                ImGui::Dummy(ImVec2(0, px(6)));
#ifdef __APPLE__
                para(F.regular, 14, kDim,
                     trf("Close the launcher and open Drakengard 3 Recompiled again to play {1}.", r.label).c_str());
#elif defined(DOD3_UPDATE_LINUX)
                para(F.regular, 14, kDim, trf("Close the launcher and start dod3 again to play {1}.", r.label).c_str());
#elif !defined(DOD3_UPDATE_ANDROID)
                para(F.regular, 14, kDim,
                     trf("Close the launcher and start dod3.exe again to play {1}.", r.label).c_str());
#endif
            } else {
                const int step = ujob->step;
                const uint64_t done = ujob->done, total = ujob->total;
                label(F.semibold, 19, kText, (ujob->what() + "...").c_str());
                ImGui::Dummy(ImVec2(0, px(14)));
                progress(total ? (float)((double)done / (double)total) : 0.0f);
                ImGui::Dummy(ImVec2(0, px(8)));
                para(F.regular, 13, kDim,
                     step == UpdateJob::kInstalling ? trf("{1} of {2} files", done, total).c_str()
                     : step == UpdateJob::kChecking ? tr("Its SHA-256 against the one GitHub lists")
                                                     : trf("{1} of {2}", size_text(done), size_text(total)).c_str());
                ImGui::Dummy(ImVec2(0, px(14)));
                if (step < UpdateJob::kInstalling) {
                    take_focus();
                    if (button(ujob->cancel ? tr("Cancelling...") : tr("Cancel"), 0, ButtonKind::Quiet, !ujob->cancel))
                        ujob->cancel = true;
                }
#ifndef DOD3_UPDATE_ANDROID
                else {
                    para(F.regular, 13, kFaint, tr("The launcher starts again when it is done."));
                }
#endif
            }
            ImGui::EndChild();
            return;
        }
        /* the offer, with a failed try's reason */
        const float y = body.y + size.y - px(44);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddLine(ImVec2(body.x, y - px(16)), ImVec2(body.x + size.x, y - px(16)), kLine);
        ImGui::SetCursorScreenPos(ImVec2(body.x, y));
        take_focus();
#ifdef DOD3_UPDATE_ANDROID
        if (button(ujob ? tr("Retry") : tr("Install Update"), 0, ButtonKind::Main)) start_update();
#else
        if (button(tr("Install Update"), 0, ButtonKind::Main)) start_update();
#endif
        ImGui::SameLine(0, px(10));
        if (button(tr("Release Page"), 0)) open_in_browser(r.page);
#ifdef DOD3_UPDATE_ANDROID
        if (ujob && ujob->step == UpdateJob::kAwaitingInstaller)
            foot_note(ImGui::GetItemRectMax().x + px(18), y, body.x + size.x,
                      dod3::tr("The Android installer has been opened. Confirm the update to finish installing."));
#else
        foot_note(ImGui::GetItemRectMax().x + px(18), y, body.x + size.x,
                  tr("Your game, saves and settings stay as they are. The launcher starts again when it is done."));
#endif
        ImGui::SetCursorScreenPos(body);
        ImGui::BeginChild("##update", ImVec2(size.x, size.y - px(64)), ImGuiChildFlags_NavFlattened,
                          ImGuiWindowFlags_NoBackground);
        drag_scroll();
        label(F.semibold, 19, kText, ("Drakengard 3 Recompiled " + r.label).c_str());
        std::vector<std::string> about;
        if (!r.date.empty()) about.push_back(trf("Released {1}", r.date));
        if (r.size) about.push_back(trf("{1} download", size_text(r.size)));
        about.push_back(trf("you have {1}", DOD3_VERSION_SHOWN));
        para(F.regular, 13, kDim, join(about).c_str());
        if (ujob && !ujob->error.empty()) {
            ImGui::Dummy(ImVec2(0, px(6)));
            para(F.medium, 14, ujob->cancel ? kDim : kErr, ujob->error.c_str());
#ifdef DOD3_UPDATE_ANDROID
            if (!ujob->cancel)
                para(F.regular, 13, kDim, dod3::tr("Open the Release Page to download and install the APK."));
#else
            if (ujob->changed)
#ifdef __APPLE__
                para(F.regular, 13, kWarn,
                     tr("Download the release from its page and put its app where this one was to finish."));
#elif defined(DOD3_UPDATE_LINUX)
                para(F.regular, 13, kWarn, tr("Unpack the release from its page into this folder to finish."));
#else
                para(F.regular, 13, kWarn, tr("Unzip the release from its page into this folder to finish."));
#endif
#endif
        }
        ImGui::Dummy(ImVec2(0, px(10)));
        for (const NoteLine& n : upd_notes) {
            if (n.heading) {
                ImGui::Dummy(ImVec2(0, px(6)));
                label(F.semibold, 15, kText, n.text.c_str());
            } else {
                para(F.regular, 13, n.item ? alpha(kText, 0.82f) : kDim, (n.item ? "\xE2\x80\xA2  " + n.text : n.text).c_str());
            }
            ImGui::Dummy(ImVec2(0, px(3)));
        }
        ImGui::EndChild();
    }
#endif

    /* ---- the Settings panel ---- */

    const Dod3RowSpec* row_named(const char* key) const
    {
        for (const Dod3RowSpec& r : rows)
            if (!strcmp(r.key, key)) return &r;
        return nullptr;
    }

    /* The Quality Preset row (src/patches/sysset.h): the preset the detail
     * rows match, or -1 (Custom). It is never in the file. */
    int preset_now() const
    {
        for (int p = 0; p < DOD3_PRESETS; p++) {
            bool all = true;
            for (const Dod3PresetRow& m : dod3_presets())
                if (const Dod3RowSpec* r = row_named(m.key))
                    if (current(*r) != choice_of(*r, m.values[p])) all = false;
            if (all) return p;
        }
        return -1;
    }

    int current(const Dod3RowSpec& r, std::string* other = nullptr) const
    {
        if (!strcmp(r.key, DOD3_QUALITY_KEY)) return preset_now();
        const auto it = kv.find(r.key);
        return choice_of(r, it == kv.end() ? nullptr : it->second.c_str(), other);
    }
    /* the choice that is value `v` (NULL: the key unset); -1 for one not among them (`other`) */
    int choice_of(const Dod3RowSpec& r, const char* v, std::string* other = nullptr) const
    {
        for (size_t i = 0; i < r.choices.size(); i++) {
            const char* c = r.choices[i].first;
            if (!v || !*v) {
                if (!c) return (int)i;
                continue;
            }
            if (c && !strcmp(c, v)) return (int)i;
            if (c && !strcmp(r.key, "RSX_SCALE") && atof(c) == atof(v)) return (int)i;
        }
        if (!v || !*v) return r.def;
        if (other) *other = v;
        return -1;
    }
    std::string value_text(const Dod3RowSpec& r) const
    {
        std::string other;
        const int i = current(r, &other);
        return i >= 0 ? tr(r.choices[i].second) : other.empty() ? dod3_custom_text(r.key, other, false) : other;
    }

    void set_value(const Dod3RowSpec& r, int i)
    {
        if (!strcmp(r.key, DOD3_QUALITY_KEY)) {   /* the preset's values into the detail rows */
            std::vector<std::pair<std::string, const char*>> keys;
            for (const Dod3PresetRow& m : dod3_presets())
                if (row_named(m.key)) {
                    put(m.key, m.values[i]);
                    keys.push_back({ m.key, m.values[i] });
                }
            save(keys);
            return;
        }
        put(r.key, r.choices[i].first);
        save({ { r.key, r.choices[i].first } });
    }

    /* Left or Right for the focused row `id`: -1, 1, or 0 for neither. The row
     * owns the keys meanwhile, so ImGui's navigation (which reads only keys
     * nobody owns) does not move the focus away. `held`: how long that key
     * has been down, in seconds. */
    int step_dir(ImGuiID id, float* held = nullptr)
    {
        static const ImGuiKey less[] = { ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft };
        static const ImGuiKey more[] = { ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight };
        for (ImGuiKey k : less) ImGui::SetKeyOwner(k, id);
        for (ImGuiKey k : more) ImGui::SetKeyOwner(k, id);
        for (int d : { -1, 1 })
            for (size_t i = 0; i < std::size(less); i++) {
                const ImGuiKey k = d < 0 ? less[i] : more[i];
                if (ImGui::IsKeyPressed(k, ImGuiInputFlags_Repeat, id)) {
                    if (held) *held = ImGui::GetKeyData(k)->DownDuration;
                    return d;
                }
            }
        return 0;
    }

    void setting_row(const Dod3RowSpec& r)
    {
        ImGui::PushID(r.key);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float w = ImGui::GetContentRegionAvail().x;
        const float sw = px(250);   /* the value's box, at the right */
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float sx = p.x + w - sw - px(10), dw = sx - p.x - px(34);
        const char* desc = tr(r.desc);
        const ImVec2 ds = text_size(F.regular, 13, desc, dw);
        const float h = std::max(px(62), px(33) + ds.y + px(13));
        /* pressed as the pointer is let go on the row: hit() leaves out a
         * finger that was dragging the list, which went down on this row */
        const bool pressed = hit("##row", ImVec2(w, h));
        const bool hot = hot_item();
        float& a = anim_of(ImGui::GetItemID());
        approach(a, hot ? 1.0f : 0.0f);
        int dir = 0;
        float held = 0;
        if (pressed && ImGui::IsMouseReleased(0) && cooldown == 0) {   /* the left arrow steps back, anywhere else on */
            const float mx = ImGui::GetIO().MousePos.x;
            dir = mx >= sx && mx < sx + px(40) ? -1 : 1;
        }
        if (!dir && ImGui::IsItemFocused() && cooldown == 0) {
            dir = step_dir(ImGui::GetItemID(), &held);
            if (!dir && ImGui::IsItemActivated() && !ImGui::IsMouseClicked(0)) dir = 1;   /* Enter, Space, a pad's confirm */
        }
        dl->AddRectFilled(p, p + ImVec2(w, h), IM_COL32(255, 255, 255, (int)(10 * a)), px(10));
        dl->AddText(F.semibold, px(15), ImVec2(p.x + px(14), p.y + px(11)), kText, tr(r.label));
        dl->AddText(F.regular, px(13), ImVec2(p.x + px(14), p.y + px(33)), kDim, desc, nullptr, dw);
        const float cy = p.y + h / 2;
        const ImVec2 b0(sx, cy - px(17)), b1(sx + sw, cy + px(17));
        /* A range row's slider, under the value: pressed between the arrows
         * (or on it) and dragged, the value follows the pointer, and is
         * saved when it is let go. */
        const float tx0 = sx + px(16), tx1 = sx + sw - px(16), ty = b1.y + px(7);
        const int n = (int)r.choices.size();
        if (r.range && n > 1) {
            const ImGuiIO& io = ImGui::GetIO();
            const ImVec2 m = io.MousePos;
            if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(0) && cooldown == 0 && m.x >= sx + px(40) &&
                m.x < sx + sw - px(40) && m.y >= b0.y && m.y <= ty + px(8))
                sliding = r.key;
            if (sliding == r.key) {
                if (ImGui::IsItemActive() && io.MouseDown[0]) {
                    const float t = std::clamp((m.x - tx0) / (tx1 - tx0), 0.0f, 1.0f);
                    put(r.key, r.choices[(size_t)std::lround(t * (float)(n - 1))].first);
                } else {   /* let go */
                    sliding = nullptr;
                    const auto it = kv.find(r.key);
                    save({ { r.key, it == kv.end() ? nullptr : it->second.c_str() } });
                }
                dir = 0;
            }
        }
        /* the value between two arrows */
        std::string other;
        const int cur = current(r, &other);
        const std::string vt = fit_line(F.medium, px(15),
                                        cur >= 0 ? tr(r.choices[cur].second) : dod3_custom_text(r.key, other, false),
                                        sw - px(64));
        dl->AddRectFilled(b0, b1, IM_COL32(255, 255, 255, (int)(12 + 10 * a)), px(9));
        const ImVec2 vs = text_size(F.medium, 15, vt.c_str());
        dl->AddText(F.medium, px(15), ImVec2(sx + (sw - vs.x) / 2, cy - vs.y / 2), kText, vt.c_str());
        auto chevron = [&](float x, int d) {   /* pointing the way d steps */
            const float r2 = px(4.5f);
            const ImVec2 pts[3] = { ImVec2(x - r2 * 0.5f * d, cy - r2), ImVec2(x + r2 * 0.5f * d, cy),
                                    ImVec2(x - r2 * 0.5f * d, cy + r2) };
            dl->AddPolyline(pts, 3, alpha(kText, 0.45f + 0.5f * a), 0, px(1.8f));
        };
        chevron(sx + px(20), -1);
        chevron(sx + sw - px(20), 1);
        if (r.range && n > 1) {   /* the slider: a track, lit up to the value's knob */
            dl->AddRectFilled(ImVec2(tx0, ty - px(1)), ImVec2(tx1, ty + px(1)), IM_COL32(255, 255, 255, 40), px(1));
            if (cur >= 0) {
                const float kx = tx0 + (tx1 - tx0) * (float)cur / (float)(n - 1);
                dl->AddRectFilled(ImVec2(tx0, ty - px(1)), ImVec2(kx, ty + px(1)), kAccentHi, px(1));
                dl->AddCircleFilled(ImVec2(kx, ty), px(sliding == r.key ? 5.0f : 3.5f + 1.0f * a), kAccentHi);
            }
        } else if (n > 1 && n <= 10) {   /* the dots: where the value is among the choices */
            const float gap = px(7);
            const float x0 = sx + sw / 2 - (float)(n - 1) * gap / 2;
            for (int i = 0; i < n; i++)
                dl->AddCircleFilled(ImVec2(x0 + gap * (float)i, b1.y + px(6)), px(1.6f),
                                    i == cur ? kAccentHi : IM_COL32(255, 255, 255, 40));
        }
        if (dir && n > 1) {
            if (r.range) {   /* no going round; steps of 5, then 10, the longer the key is held */
                std::vector<int> num;
                for (const auto& c : r.choices) num.push_back(dod3_choice_number(c.second));
                const int i = dod3_range_step(num, cur, dir, held > 2.0f ? 10 : held > 0.8f ? 5 : 1, atoi(other.c_str()));
                if (i != cur) set_value(r, i);
            } else {
                /* (the Quality Preset from Custom: from Original) */
                const int from = cur >= 0 ? cur : !strcmp(r.key, DOD3_QUALITY_KEY) ? DOD3_PRESET_ORIGINAL : -1;
                set_value(r, from < 0 ? (dir > 0 ? 0 : n - 1) : (from + dir + n) % n);
            }
        }
        ImGui::PopID();
    }

    std::string bind_value(const Bind& b) const
    {
        const auto it = kv.find(b.key);
        return it == kv.end() ? b.defaults : it->second;
    }

    void bind_row(int i)
    {
        const float kResetW = 84, kGap = 12;   /* the Reset button at the row's end, and the gap before it */
        const Bind& b = kBinds[i];
        ImGui::PushID(b.key);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float w = ImGui::GetContentRegionAvail().x - px(kResetW + kGap), h = px(44);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool pressed = hit("##bind", ImVec2(w, h));
        const bool hot = hot_item();
        float& a = anim_of(ImGui::GetItemID());
        approach(a, hot || capture == i ? 1.0f : 0.0f);
        if (pressed && cooldown == 0 && capture < 0) {   /* the next key pressed is the binding (poll_capture) */
            capture = i;
            capture_frames = 0;
            ImGui::GetIO().ConfigFlags &= ~(ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad);
        }
        dl->AddRectFilled(p, p + ImVec2(w, h), IM_COL32(255, 255, 255, (int)(9 * a)), px(9));
        if (capture == i) dl->AddRect(p, p + ImVec2(w, h), alpha(kAccentHi, 0.9f), px(9), 0, px(1.5f));
        const ImVec2 ls = text_size(F.medium, 14, tr(b.label));
        dl->AddText(F.medium, px(14), ImVec2(p.x + px(14), p.y + (h - ls.y) / 2), kText, tr(b.label));
        /* the keys, as caps, clear of the longest label */
        float x = p.x + std::max(px(190), px(14) + bind_labels_w + px(24));
        if (capture == i) {
            const char* t = tr("Press a key or a mouse button  \xC2\xB7  Esc cancels");
            const ImVec2 ts = text_size(F.medium, 13, t);
            dl->AddText(F.medium, px(13), ImVec2(x, p.y + (h - ts.y) / 2), kAccentHi, t);
        } else {
            const std::string v = bind_value(b);
            bool any = false;
            for (size_t at = 0; at < v.size();) {
                size_t e = v.find(' ', at);
                if (e == std::string::npos) e = v.size();
                const std::string k = v.substr(at, e - at);
                at = e + 1;
                if (k.empty() || k == "none") continue;
                any = true;
                const ImVec2 ts = text_size(F.semibold, 13, k.c_str());
                const ImVec2 c0(x, p.y + h / 2 - px(13)), c1(x + ts.x + px(20), p.y + h / 2 + px(13));
                dl->AddRectFilled(c0, c1, IM_COL32(255, 255, 255, 22), px(6));
                dl->AddRect(c0, c1, IM_COL32(255, 255, 255, 30), px(6));
                dl->AddText(F.semibold, px(13), ImVec2(x + px(10), p.y + (h - ts.y) / 2), kText, k.c_str());
                x = c1.x + px(8);
            }
            if (!any) dl->AddText(F.regular, px(13), ImVec2(x, p.y + (h - ls.y) / 2), kFaint, tr("Not set"));
        }
        /* Reset, when it is not the default */
        ImGui::SameLine(0, px(kGap));
        const bool custom = kv.count(b.key) != 0;
        const ImVec2 rp = ImGui::GetCursorScreenPos();
        ImGui::BeginDisabled(!custom);
        const bool reset = hit("##reset", ImVec2(px(kResetW), h));
        const bool rh = hot_item();
        ImGui::EndDisabled();
        if (custom) {
            const char* t = tr("Reset");
            const ImVec2 ts = text_size(F.semibold, 13, t);
            dl->AddText(F.semibold, px(13), ImVec2(rp.x + (px(kResetW) - ts.x) / 2, rp.y + (h - ts.y) / 2),
                        rh ? kText : kDim, t);
        }
        if (reset && custom && cooldown == 0) {
            put(b.key, nullptr);
            save({ { b.key, nullptr } });
        }
        ImGui::PopID();
    }

    /* the key binding being set: the first key or button pressed */
    static constexpr int padBase = (int)std::size(kBinds);
    int family = 1;
    bool padReady = false;
    double padDeadline = 0;

    dod3pad::Map pad_bindings() const
    {
        const auto it = kv.find(dod3pad::keys[family]);
        return it == kv.end() ? dod3pad::Map{} : dod3pad::Map::parse(it->second.c_str());
    }

    void save_pad(const dod3pad::Map& map)
    {
        const char* key = dod3pad::keys[family];
        const std::string pairs = map.save();
        const char* value = pairs.empty() ? nullptr : pairs.c_str();
        put(key, value);
        save({ { key, value } });
    }

    void pad_panel()
    {
        ImGui::Dummy(ImVec2(0, px(14)));
        label(F.semibold, 13, kDim, tr("CONTROLLER"));
        para(F.regular, 13, kFaint, capture >= padBase
            ? tr("Press a controller button. Esc or right-click cancels.")
            : tr("Select a game button, then press its replacement. The two bindings swap."));
        const float w = ImGui::GetContentRegionAvail().x;
        for (int i = 1; i <= 5; ++i) {
            if (i > 1) ImGui::SameLine(0, px(4));
            if (button(dod3pad::names[i], (w / px(1) - 18) / 5, family == i ? ButtonKind::Main : ButtonKind::Quiet,
                       capture < 0 && !cooldown)) family = i;
        }

        const auto map = pad_bindings();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const float scale = std::min(px(1), w / 520.f);
        const ImVec2 o = origin + ImVec2((w - 520 * scale) / 2, 0);
        auto point = [&](float x, float y) { return o + ImVec2(x * scale, y * scale); };
        auto* dl = ImGui::GetWindowDrawList();
        const bool offset = family == 1 || family == 5;
        const float radius = family == 5 ? 30.f : family == 4 ? 82.f : 64.f;
        const ImU32 shell = IM_COL32(56, 60, 68, 255);
        dl->AddRectFilled(point(14, 62), point(506, 236), shell, radius * scale);
        for (float side : { -1.f, 1.f }) {
            dl->AddLine(point(260 + side * 168, 168), point(260 + side * 188, 232), shell, 112 * scale);
            dl->AddCircleFilled(point(260 + side * 188, 232), 56 * scale, shell);
        }
        if (family == 3 || family == 4)
            dl->AddRect(point(211, 130), point(309, 181), kFaint, 10 * scale);
        const float dx = offset ? 156.f : 108.f, dy = offset ? 202.f : 150.f;
        const ImVec2 centers[] = {
            point(222,101), point(offset ? 93 : 203, offset ? 110 : 230), point(318,230), point(298,101),
            point(dx,dy-43), point(dx+63,dy), point(dx,dy+43), point(dx-63,dy),
            point(102,25), point(418,25), point(102,68), point(418,68),
            point(412,107), point(475,150), point(412,193), point(349,150)
        };
        for (int i = 0; i < 16; ++i) {
            ImGui::PushID(500 + i);
            const ImVec2 c = centers[i], size(60 * scale, 39 * scale);
            const ImVec2 p = c - size * .5f;
            ImGui::SetCursorScreenPos(p);
            if (hit("##pad", size) && !cooldown && capture < 0) {
                capture = padBase + i;
                padReady = false;
                padDeadline = ImGui::GetTime() + 15;
                ImGui::GetIO().ConfigFlags &= ~(ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad);
            }
            const bool active = capture == padBase + i;
            const bool changed = map.physical[i] != i;
            const float round = (i >= 12 || i == 1 || i == 2 ? 19 : 7) * scale;
            dl->AddRectFilled(p, p + size, IM_COL32(19, 22, 28, 255), round);
            dl->AddRect(p, p + size, hot_item() || active ? kAccentHi : changed ? kText : kFaint,
                        round, 0, scale * (hot_item() || active ? 2.f : 1.f));
            auto centered = [&](const char* t, float y, float fs, ImU32 color) {
                const float font = fs * scale;
                const ImVec2 extent = F.semibold->CalcTextSizeA(font, 1000, 0, t);
                dl->AddText(F.semibold, font, c + ImVec2(0, y * scale) - extent * .5f, color, t);
            };
            centered(dod3pad::label(family, i), changed || active ? -8 : 0, 12, changed ? kDim : kText);
            if (changed || active) centered(active ? "..." : dod3pad::label(family, map.physical[i]), 8, 12, kAccentHi);
            ImGui::PopID();
        }
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(w, 295 * scale));
        if (button(tr("Reset Controller"), 0, ButtonKind::Quiet, capture < 0 && !cooldown)) save_pad({});
    }

    void poll_capture()
    {
        if (capture < 0) return;
        if (capture >= padBase) {
            int source = -1;
            for (int i = 0; i < 16; ++i)
                if (ImGui::IsKeyDown(dod3pad::padKeys[i])) source = i;
            if (ImGui::GetTime() < padDeadline && !ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::IsMouseClicked(1)) {
                if (source < 0) padReady = true;
                if (!padReady || source < 0) return;
                auto map = pad_bindings();
                map.bind(capture - padBase, source);
                save_pad(map);
            }
            capture = -1;
            cooldown = 6;
            ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
            return;
        }
        if (++capture_frames < 3) return;   /* not the click or key that started it */
        ImGuiIO& io = ImGui::GetIO();
        const char* name = nullptr;
        const bool stop = back_pressed();
        for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END && !name && !stop; k++)
            if (ImGui::IsKeyPressed((ImGuiKey)k, false)) name = key_name((ImGuiKey)k);
        static const char* const mouse[] = { "Mouse1", "Mouse2", "Mouse3", "Mouse4", "Mouse5" };
        for (int m = 0; m < 5 && !name && !stop; m++)
            if (ImGui::IsMouseClicked(m)) name = mouse[m];
        if (!name && !stop && io.MouseWheel > 0) name = "WheelUp";
        if (!name && !stop && io.MouseWheel < 0) name = "WheelDown";
        if (name) {
            const Bind& b = kBinds[capture];
            put(b.key, name);
            save({ { b.key, name } }, std::string(tr(b.label)) + ": " + name);
        }
        if (name || stop) {
            capture = -1;
            cooldown = 6;   /* the key that ended it does not also press what is under it */
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        }
    }

#ifdef __ANDROID__
    void driver_detail(const dod3drivers::Driver& d)
    {
        std::vector<std::string> bits;
        if (!d.version.empty()) bits.push_back(d.version);
        if (!d.author.empty()) bits.push_back(d.author);
        if (d.min_api) bits.push_back("API " + std::to_string(d.min_api) + "+");
        if (d.bytes) bits.push_back(size_text(d.bytes));
        if (!bits.empty()) para(F.medium, 13, kDim, join(bits).c_str());
        if (!d.description.empty()) para(F.regular, 13, alpha(kText, 0.82f), d.description.c_str());
        if (!d.valid) {
            ImGui::Dummy(ImVec2(0, px(2)));
            para(F.medium, 13, kErr, d.error.c_str());
        }
    }

    void system_driver_card()
    {
        const bool cur = driver_selected().empty();
        card_begin();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        label(F.semibold, 18, kText, tr("System driver"));
        if (cur) pill(dl, ImVec2(card_x1 - px(18), ImGui::GetItemRectMin().y), tr("In use"), kOk);
        para(F.regular, 13, kDim, tr("Android's own Vulkan driver. Every phone has one."));
        if (!cur) {
            ImGui::Dummy(ImVec2(0, px(6)));
            if (button(tr("Use"), px(120), ButtonKind::Main)) driver_select({});
        }
        card_end();
    }

    void driver_card(const dod3drivers::Driver& d)
    {
        const bool cur = d.id == driver_selected();
        card_begin();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        label(F.semibold, 18, kText, d.name.c_str());
        if (cur)
            pill(dl, ImVec2(card_x1 - px(18), ImGui::GetItemRectMin().y), tr("In use"), kOk);
        else if (!d.valid)
            pill(dl, ImVec2(card_x1 - px(18), ImGui::GetItemRectMin().y), tr("Unusable"), kErr);
        driver_detail(d);
        ImGui::Dummy(ImVec2(0, px(6)));
        ImGui::PushID(d.id.c_str());
        if (!cur) {
            if (d.valid && button(tr("Use"), px(120), ButtonKind::Main)) driver_select(d.id);
            if (d.valid) ImGui::SameLine(0, px(10));
            if (drv_remove_ask == d.id) {
                if (button(tr("Remove?"), px(140), ButtonKind::Danger)) {
                    const std::string name = d.name;   /* drivers_refresh frees d */
                    std::string err;
                    if (dod3drivers::remove_driver(d, &err)) {
                        drv_remove_ask.clear();
                        drivers_refresh();
                        say(trf("{1} removed", name));
                    } else {
                        say(err);
                    }
                }
                ImGui::SameLine(0, px(10));
                if (button(tr("Keep"), px(100), ButtonKind::Quiet)) drv_remove_ask.clear();
            } else if (button(tr("Remove"), px(120), ButtonKind::Quiet)) {
                drv_remove_ask = d.id;
            }
        }
        ImGui::PopID();
        card_end();
    }

    void drivers_panel(ImVec2 body, ImVec2 size)
    {
        const bool running = drv_job.busy();
        if (!running) {
            const auto st = drv_job.state();
            if (st == dod3drivers::Job::State::Done) {
                const auto kind = drv_job.kind();
                if (kind == dod3drivers::Job::Kind::Releases) {
                    drv_assets = drv_job.assets();
                    drv_job.clear();
                    drv_page = 2;
                } else {
                    const dod3drivers::Driver d = drv_job.driver();
                    drv_job.clear();
                    drivers_refresh();
                    if (d.valid) {
                        driver_select(d.id);
                        drv_page = 0;
                    }
                }
            }
        }

        ImGui::SetCursorScreenPos(body);
        ImGui::BeginChild("##drivers", size, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);
        drag_scroll();
        take_focus();

        if (running) {
            const std::string status = drv_job.status();
            label(F.semibold, 15, kText, status.empty() ? tr("Working...") : status.c_str());
            const float p = drv_job.progress();
            if (p >= 0.0f) {
                ImGui::Dummy(ImVec2(0, px(8)));
                progress(p);
            }
            ImGui::Dummy(ImVec2(0, px(8)));
            /* an import has no point to stop at: it is a few files' copy */
            if (drv_job.kind() != dod3drivers::Job::Kind::Import &&
                button(tr("Cancel"), px(120), ButtonKind::Quiet))
                drv_job.cancel();
            ImGui::Dummy(ImVec2(0, px(12)));
        } else if (drv_job.state() == dod3drivers::Job::State::Failed) {
            para(F.medium, 14, kErr, drv_job.error().c_str());
            ImGui::Dummy(ImVec2(0, px(6)));
            if (drv_job.kind() == dod3drivers::Job::Kind::Releases && !drv_repo.empty()) {
                if (button(tr("Retry"), px(120), ButtonKind::Main)) drv_job.start_releases(drv_repo);
                ImGui::SameLine(0, px(10));
            }
            if (button(tr("Dismiss"), px(120), ButtonKind::Quiet)) drv_job.clear();
            ImGui::Dummy(ImVec2(0, px(12)));
        }

        if (drv_page == 0) {
            if (!running && drv_job.state() != dod3drivers::Job::State::Failed) {
                if (button(tr("Install from File..."), px(240), ButtonKind::Main)) {
                    const auto files = ui_pick_files(
                        tr("A GPU driver's .zip package"),
                        { { tr("Driver packages (.zip)"), "*.zip" }, { tr("All files"), "*.*" } });
                    if (!files.empty()) drv_job.start_import(files.front());
                }
                ImGui::SameLine(0, px(10));
                if (button(tr("Browse Drivers..."), px(210), ButtonKind::Quiet)) drv_page = 1;
                ImGui::Dummy(ImVec2(0, px(12)));
            }
            para(F.regular, 13, kFaint,
                 tr("A package is used at the next start. Keep the system driver if the custom one does not run."));
            ImGui::Dummy(ImVec2(0, px(10)));
            if (dod3drivers::adreno_turbo_supported()) {
                card_begin();
                label(F.semibold, 18, kText, tr("Adreno Turbo Mode"));
                para(F.regular, 13, kDim,
                     tr("Holds the GPU at its highest clocks while the game runs. Used at the next start."));
                ImGui::Dummy(ImVec2(0, px(6)));
                ImGui::PushID("adreno_turbo");
                const auto it = kv.find("DOD3_ADRENO_TURBO");
                const bool on = it != kv.end() && !it->second.empty() && it->second != "0";
                if (toggle("##turbo", on)) {
                    const bool next = !on;
                    put("DOD3_ADRENO_TURBO", next ? "1" : nullptr);
                    save({ { "DOD3_ADRENO_TURBO", next ? "1" : nullptr } },
                         next ? tr("Adreno Turbo Mode on at the next start") : tr("Adreno Turbo Mode off"));
                }
                ImGui::PopID();
                card_end();
                ImGui::Dummy(ImVec2(0, px(10)));
            }
            system_driver_card();
            for (const dod3drivers::Driver& d : drivers) driver_card(d);
            if (drivers.empty()) {
                ImGui::Dummy(ImVec2(0, px(6)));
                para(F.regular, 14, kDim, tr("No custom drivers yet."));
            }
        } else if (drv_page == 1) {
            if (button(tr("Back"), px(110), ButtonKind::Quiet)) drv_page = 0;
            ImGui::SameLine(0, px(12));
            label(F.semibold, 15, kDim, tr("Repositories"));
            ImGui::Dummy(ImVec2(0, px(10)));
            for (const dod3drivers::Repo& r : dod3drivers::repositories()) {
                card_begin();
                label(F.semibold, 18, kText, r.name);
                para(F.regular, 13, kDim, r.about);
                ImGui::Dummy(ImVec2(0, px(4)));
                ImGui::PushID(r.slug);
                if (button(tr("Show Packages"), px(190), ButtonKind::Quiet, !running)) {
                    drv_repo = r.slug;
                    drv_assets.clear();
                    drv_page = 2;
                    drv_job.start_releases(drv_repo);
                }
                ImGui::PopID();
                card_end();
            }
        } else {
            if (button(tr("Back"), px(110), ButtonKind::Quiet)) {
                drv_page = 1;
                drv_assets.clear();
            }
            ImGui::SameLine(0, px(12));
            label(F.semibold, 15, kDim, drv_repo.c_str());
            ImGui::Dummy(ImVec2(0, px(10)));
            if (!running && drv_assets.empty() && drv_job.state() != dod3drivers::Job::State::Failed) {
                para(F.regular, 14, kDim, tr("No .zip packages in the latest releases."));
            }
            if (!running) {
                for (const dod3drivers::Asset& a : drv_assets) {
                    card_begin();
                    label(F.semibold, 17, kText, a.name.c_str());
                    std::vector<std::string> bits;
                    if (!a.tag.empty()) bits.push_back(a.tag);
                    if (a.size) bits.push_back(size_text(a.size));
                    if (!bits.empty()) para(F.medium, 13, kDim, join(bits).c_str());
                    ImGui::Dummy(ImVec2(0, px(4)));
                    ImGui::PushID(a.url.c_str());
                    if (button(tr("Install"), px(140), ButtonKind::Main, drv_job.state() != dod3drivers::Job::State::Failed))
                        drv_job.start_download(a);
                    ImGui::PopID();
                    card_end();
                }
            }
        }
        ImGui::EndChild();
    }
#endif

    void settings_panel(ImVec2 body, ImVec2 size)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        /* the tabs: L1 / R1 move between them too */
        if (capture < 0 && cooldown == 0) {
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1)) tab = (tab + kTabs - 1) % kTabs;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1)) tab = (tab + 1) % kTabs;
        }
        float x = body.x;
        for (int t = 0; t < kTabs; t++) {
            const char* name = tr(kTabNames[t]);
            const ImVec2 ts = text_size(F.semibold, 14, name);
            const ImVec2 p(x, body.y), sz(ts.x + px(20), px(36));
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(t);
            if (hit("##tab", sz) && cooldown == 0 && capture < 0) tab = t;
            const bool hot = hot_item();
            ImGui::PopID();
            if (t == tab)
                dl->AddRectFilled(p, p + sz, IM_COL32(255, 255, 255, 30), px(18));
            else if (hot)
                dl->AddRectFilled(p, p + sz, IM_COL32(255, 255, 255, 12), px(18));
            dl->AddText(F.semibold, px(14), ImVec2(p.x + px(10), p.y + (sz.y - ts.y) / 2), t == tab ? kText : kDim,
                        name);
            x += sz.x + px(6);
        }
        const float top = px(52);
        ImGui::SetCursorScreenPos(ImVec2(body.x, body.y + top));
        ImGui::BeginChild("##settings", ImVec2(size.x, size.y - top), ImGuiChildFlags_NavFlattened,
                          ImGuiWindowFlags_NoBackground);
        drag_scroll();
        std::vector<const Dod3RowSpec*> list;
        for (const Dod3RowSpec& r : rows)
            if (tab_of(r.key) == tab && r.choices.size() > 1) list.push_back(&r);
        std::stable_sort(list.begin(), list.end(),
                         [](const Dod3RowSpec* a, const Dod3RowSpec* b) { return place_of(a->key) < place_of(b->key); });
        take_focus();
        /* DOD3_LAUNCHER_SCROLL=<pixels>: the list scrolled that far, for a test's grab of its lower rows */
        if (const char* sc = getenv("DOD3_LAUNCHER_SCROLL")) ImGui::SetScrollY(px((float)atof(sc)));
        for (const Dod3RowSpec* r : list) setting_row(*r);
#ifdef __ANDROID__
        if (tab == kControls) tp_draw_launcher_controls(static_cast<dod3setup::look::Kit*>(this));
#else
#ifdef PS3RECOMP_HOST_CONSOLE
        if (false) {   /* a console has no keyboard */
#else
        if (tab == kControls) {
            pad_panel();
#endif
            ImGui::Dummy(ImVec2(0, px(14)));
            label(F.semibold, 13, kDim, tr("KEYBOARD"));
            para(F.regular, 13, kFaint,
                 tr("Click a row, then press the key or mouse button for it. The game's Controller Settings page says "
                    "what each button does."));
            ImGui::Dummy(ImVec2(0, px(6)));
            bind_labels_w = 0;
            for (const Bind& b : kBinds)
                bind_labels_w = std::max(bind_labels_w, text_size(F.medium, 14, tr(b.label)).x);
            for (int i = 0; i < (int)std::size(kBinds); i++) bind_row(i);
        }
#endif
        ImGui::Dummy(ImVec2(0, px(14)));
        if (button(tr("Restore Defaults"), 0, ButtonKind::Quiet, capture < 0)) {
            std::vector<std::pair<std::string, const char*>> reset;
            for (const Dod3RowSpec* r : list) {
                if (!strcmp(r->key, DOD3_QUALITY_KEY)) continue;   /* (never in the file: its rows are reset) */
                put(r->key, r->choices[r->def].first);
                reset.push_back({ r->key, r->choices[r->def].first });
            }
            if (tab == kControls)
                for (const Bind& b : kBinds) {
                    put(b.key, nullptr);
                    reset.push_back({ b.key, nullptr });
                }
            if (tab == kControls)
                for (int i = 1; i <= 5; ++i) {
                    put(dod3pad::keys[i], nullptr);
                    reset.push_back({ dod3pad::keys[i], nullptr });
                }
            save(reset, tr("Defaults restored"));
        }
        ImGui::Dummy(ImVec2(0, px(8)));
        ImGui::EndChild();
    }

    /* ---- the frame ---- */

    int frame()
    {
        begin_frame();
        test_keys();
        poll_checks();
        poll_capture();
        if (job.collect()) {
            refresh();
            flow = job.ok ? Flow::Done : Flow::Failed;
            if (job.ok) say(!removing.empty() ? tr("Removed") : tr("Installed"));
        }

        int restart = kGoOn;
#ifdef DOD3_SELF_UPDATE
        poll_update(&restart);
#endif

        if (ask.open) {   /* the first start: the language, before anything else */
            backdrop(art, 1.0f, 1.0f);
            begin_window("##launcher");
            title();
            if (ask.draw(*this)) kv = dod3::ini_read(ini);   /* the Settings page shows the choice */
            ImGui::End();
            toast_draw();
            return test_step(restart);
        }

        backdrop(art, 1.0f, panel_in());
        begin_window("##launcher");
        title();
        int result = menu();
        if (const int f = footer(); f != kGoOn) result = f;
        if (restart != kGoOn) result = restart;

        if (panel != Panel::None) {
            ImVec2 body, size;
            const char* heading = panel == Panel::Mods       ? tr("Mods")
                                  : panel == Panel::Dlc      ? tr("DLC")
                                  : panel == Panel::Trophies ? tr("Trophies")
                                  : panel == Panel::Update   ? trc("heading", "Update")
                                  : panel == Panel::Drivers  ? tr("GPU Drivers")
                                  : panel == Panel::Credits  ? tr("Credits")
                                                             : tr("Settings");
            const char* sub =
                panel == Panel::Mods       ? tr("Fan-made additions, installed beside your own game files.")
                : panel == Panel::Dlc      ? tr("The downloadable content you own.")
                : panel == Panel::Trophies ? tr("Earned as you play; kept with your saves.")
                : panel == Panel::Update   ? tr("A newer release of the port, from its GitHub page.")
                : panel == Panel::Drivers  ? tr("The Vulkan driver the game starts with. A custom package is used at the next start.")
                : panel == Panel::Credits  ? tr("The work this port is built on.")
                                           : tr("Saved to dod3.ini as you change them; used at the next start.");
            const bool close = panel_frame(heading, sub, panel_in(), true, &body, &size);
            if (panel == Panel::Settings)
                settings_panel(body, size);
#ifdef __ANDROID__
            else if (panel == Panel::Drivers)
                drivers_panel(body, size);
#endif
            else if (panel == Panel::Trophies) {
                trophies.draw(*this, body, size, focus_panel);
                focus_panel = false;
            }
            else if (panel == Panel::Credits) {
                credits_panel(body, size);
                focus_panel = false;
            }
#ifdef DOD3_SELF_UPDATE
            else if (panel == Panel::Update)
                update_panel(body, size);
#endif
            else if (flow != Flow::Idle)
                flow_page(body, size);
            else if (panel == Panel::Mods)
                mods_panel(body, size);
            else
                dlc_panel(body, size);
            const bool back = capture < 0 && back_pressed() && cooldown == 0 && !trophies.typing();
            if (close && capture >= padBase) {
                capture = -1;
                ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
            }
            if ((close || back) && capture < 0 && !working()) {
                if (ImGui::GetIO().NavVisible) refocus = panel;
                panel = Panel::None;
                focus_panel = false;
            }
        }
        ImGui::End();
        toast_draw();
#ifdef __ANDROID__
        tp_layout_editor_draw(static_cast<dod3setup::look::Kit*>(this));
#endif
        return test_step(result);
    }

    /* ---- tests (the header) ---- */

    void read_test_env()
    {
        if (const char* g = getenv("DOD3_SETUP_GRAB")) tests.grab = g;
        if (const char* a = getenv("DOD3_LAUNCHER_AUTO")) {
            tests.quit = !strcmp(a, "quit");
            tests.install = !strcmp(a, "install");
            tests.update = !strcmp(a, "update");
        }
        if (const char* o = getenv("DOD3_LAUNCHER_OPEN")) {
            panel = !strncmp(o, "mods", 4)       ? Panel::Mods
                    : !strncmp(o, "dlc", 3)      ? Panel::Dlc
                    : !strncmp(o, "settings", 8) ? Panel::Settings
                    : !strncmp(o, "drivers", 7)  ? Panel::Drivers
                    : !strncmp(o, "trophies", 8) ? Panel::Trophies
                    : !strncmp(o, "update", 6)   ? Panel::Update
                    : !strncmp(o, "credits", 7)  ? Panel::Credits
                                                 : Panel::None;
            if (const char* c = strchr(o, ':')) tab = std::clamp(atoi(c + 1), 0, kTabs - 1);
        }
        /* DOD3_LAYOUT_EDIT=1: the Controls page's layout editor, at start (a test's) */
        if (getenv("DOD3_LAYOUT_EDIT")) {
            panel = Panel::Settings;
            tab = kControls;
#ifdef __ANDROID__
            tp_layout_editor_open();
#endif
        }
        std::vector<fs::path> paths;
        for (const std::string& f : env_list("DOD3_LAUNCHER_ADD", '|')) paths.push_back(fs::u8path(f));
        add(paths);
        static const struct {
            const char* name;
            ImGuiKey key;
        } names[] = { { "Up", ImGuiKey_UpArrow },       { "Down", ImGuiKey_DownArrow }, { "Left", ImGuiKey_LeftArrow },
                      { "Right", ImGuiKey_RightArrow }, { "Space", ImGuiKey_Space },    { "Enter", ImGuiKey_Enter },
                      { "Esc", ImGuiKey_Escape },       { "Tab", ImGuiKey_Tab },        { "Q", ImGuiKey_Q },
                      { "L1", ImGuiKey_GamepadL1 },     { "R1", ImGuiKey_GamepadR1 } };
        for (const std::string& k : env_list("DOD3_LAUNCHER_KEYS", ','))
            for (const auto& n : names)
                if (k == n.name) tests.keys.push_back(n.key);
        /* a mod's name by its id as installed.txt has it ("PKG-...", "ZIP-..."); "" if it is not installed */
        auto name_of = [&](const std::string& id) {
            for (const auto& m : have.mods)
                if (m.first == id) return m.second;
            return std::string();
        };
        if (const char* sw = getenv("DOD3_LAUNCHER_SWITCH")) {   /* spanish:on | russian:on | turkish:on | <id>:on | ... */
            const std::string s = sw;
            const size_t colon = s.rfind(':');
            const std::string what = s.substr(0, colon), name = name_of(what);
            const bool on = colon != std::string::npos && s.substr(colon + 1) == "on";
            if (what == "spanish")
                switch_mod(installed_parts(kSpanish, have), kSpanish.title, on);
            else if (what == "russian")
                switch_mod(installed_parts(kRussian, have), kRussian.title, on);
            else if (what == "turkish")
                switch_mod(installed_parts(kTurkish, have), kTurkish.title, on);
            else if (!name.empty())
                switch_mod({ what }, name, on);
            fprintf(stderr, "[launcher] %s\n", toast.c_str());
            for (const auto& n : card_notes) fprintf(stderr, "[launcher] %s: %s\n", n.first.c_str(), n.second.c_str());
        }
        if (const char* r = getenv("DOD3_LAUNCHER_REMOVE")) {   /* spanish | russian | turkish | undub | <id> */
            panel = Panel::Mods;
            const std::string name = name_of(r);
            if (!strcmp(r, "undub") || !strcmp(r, "spanish") || !strcmp(r, "russian") || !strcmp(r, "turkish")) {
                const ModGroup& g = !strcmp(r, "undub") ? kUndub : !strcmp(r, "russian") ? kRussian
                                    : !strcmp(r, "turkish") ? kTurkish : kSpanish;
                start_remove(installed_parts(g, have), g.title);
            } else if (!name.empty()) {
                start_remove({ r }, name);
            }
        }
    }

    /* the keys to press: each down at a frame that is a multiple of 12, up the frame after */
    void test_keys()
    {
        if (tests.next_key >= tests.keys.size() || frames <= 40) return;
        if (frames % 12 == 0)
            ImGui::GetIO().AddKeyEvent(tests.keys[tests.next_key], true);
        else if (frames % 12 == 1)
            ImGui::GetIO().AddKeyEvent(tests.keys[tests.next_key++], false);
    }

    /* the grab once the window has settled; a test's end */
    int test_step(int result)
    {
        grab_step(tests.grab, frames, 50, 80, 0);
        if (tests.quit && frames >= 90 && !working() && !checks.pending()) result = kQuit;
        if (tests.install && (flow == Flow::Done || flow == Flow::Failed)) {
            if (flow == Flow::Done)
                fprintf(stderr, "[launcher] done\n");
            else
                fprintf(stderr, "[launcher] failed: %s\n", job.error.c_str());
            result = kQuit;
        }
        return result;
    }
};

}  // namespace

bool launcher_wanted(bool key_held)
{
    if (key_held) return true;
    if (const char* e = getenv("DOD3_LAUNCHER")) return strcmp(e, "0") != 0;
    const auto kv = dod3::ini_read(fs::u8path(dod3_settings_path_now()));
    const auto it = kv.find("DOD3_LAUNCHER");
#if defined(__SWITCH__)
    /* Off unless dod3.ini asks for it: on the Switch, the launcher's Vulkan
     * device and then the game's on the same window froze the console. */
    return it != kv.end() && it->second != "0";
#else
    return it == kv.end() || it->second != "0";
#endif
}

int run_launcher(const fs::path& base)
{
    if (!ui_init("Drakengard 3 Recompiled", 1280, 720, "", 17.0f)) return -1;
    look::style();
    Launcher L;
    look::load_fonts(L.F);
    L.base = base;
    L.ini = fs::u8path(dod3_settings_path_now());
    L.art = look::load_art(base);
    L.refresh();
    L.trophies.start(base);
    L.kv = dod3::ini_read(L.ini);
    L.ask.start(L.ini);
    dod3_setting_rows(L.rows);
    extra_rows(L.rows);
    /* main.cpp's load_settings_file leaves a key the environment already has:
     * show that value here too (dod3.env's, or one a test set), so the page
     * and the game it starts agree */
    for (const Dod3RowSpec& r : L.rows)
        if (const char* e = getenv(r.key)) L.kv[r.key] = e;
#ifdef __ANDROID__
    L.drivers_refresh();
    /* A test's package and choice, without the picker: DOD3_DRIVER_IMPORT is
     * a .zip the app can read, DOD3_DRIVER_SELECT a folder under files/drivers. */
    if (const char* imp = getenv("DOD3_DRIVER_IMPORT")) {
        dod3drivers::Driver d;
        std::string err;
        if (dod3drivers::import_zip(fs::u8path(imp), &d, &err)) {
            L.drivers_refresh();
            L.driver_select(d.id);
            fprintf(stderr, "[launcher] driver imported: %s\n", d.id.c_str());
        } else {
            fprintf(stderr, "[launcher] driver import failed: %s\n", err.c_str());
        }
    }
    if (const char* sel = getenv("DOD3_DRIVER_SELECT")) L.driver_select(sel);
    /* DOD3_DRIVER_FETCH=owner/repo[:name]: the panel's download, at start */
    if (const char* fetch = getenv("DOD3_DRIVER_FETCH")) {
        dod3drivers::Driver d;
        std::string err;
        if (dod3drivers::download_from(fetch, &d, &err)) {
            L.drivers_refresh();
            L.driver_select(d.id);
            fprintf(stderr, "[launcher] driver downloaded: %s\n", d.id.c_str());
        } else {
            fprintf(stderr, "[launcher] driver download failed: %s\n", err.c_str());
        }
    }
#endif
    L.read_test_env();
#ifdef DOD3_SELF_UPDATE
    {
        L.prog = update_program_dir();
        std::string from;
        if (update_cleanup(L.prog, &from)) L.say(trf("Updated from {1} to {2}", from, DOD3_VERSION_SHOWN));
        const char* e = getenv("DOD3_UPDATE_CHECK");
        const auto it = L.kv.find("DOD3_UPDATE_CHECK");
        if (updates_by_other_launcher())
            fprintf(stderr, "[update] RECOMPLAUNCHER is set: that launcher updates the game, no check here\n");
        else if (L.prog.empty())   /* the Mac's dod3 outside an app; Linux's in a build folder or one it cannot write */
            fprintf(stderr, "[update] not run from a release's own app or folder: no check\n");
        else if (e ? strcmp(e, "0") != 0 : it == L.kv.end() || it->second != "0")
            L.upd.start();
    }
#endif
    int result = kQuit;
    while (ui_frame_begin()) {
        const int r = L.frame();
        ui_frame_end();
        if (r != kGoOn) {
            result = r;
            break;
        }
    }
    L.job.stop();   /* the window was closed mid-install: the install stops first */
    L.checks.wait();
    ui_shutdown();  /* the backend lets go of the picture's texture */
    delete L.art;
    delete L.icon_github;
    delete L.icon_kofi;
    return result;
}

int run_launcher_loop(const fs::path& base)
{
    for (;;) {
        const int r = run_launcher(base);
#ifdef PS3RECOMP_HOST_CONSOLE
        /* without a picture the game starts as before, if it is there */
        if (r < 0) return installed(base).ready() ? kPlay : kQuit;
#endif
        if (r != kGameFiles) return r < 0 ? kPlay : r;   /* no window: the game starts as before */
        /* Game Files: the installer -- its Play starts the game; closing it comes back here
         * (on a console and in device mode it is the device setup, src/ui/device_setup.cpp) */
        const int i = run_installer(base);
        if (i == kPlay) return kPlay;
        if (!installed(base).ready()) return kQuit;
    }
}

}  // namespace dod3setup
