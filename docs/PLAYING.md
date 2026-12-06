# Drakengard 3 Recompiled -- playing it

A native PC port of Drakengard 3 (PlayStation 3), made by recompiling the
game's own code. It does not include the game: you need your own copy, and
the setup takes the game's files from it.

This project is not affiliated with or endorsed by Square Enix, Access Games
or Sony. Drakengard 3 and its assets belong to their owners.


## What you need

1. A computer:

   - Windows 10 or 11, 64-bit, and a GPU with Direct3D 12.
   - Or a Mac with Apple silicon (M1 or newer) on macOS 13 Ventura or newer.
   - Or, experimentally, Linux on x86-64 with a Vulkan 1.3 driver (Mesa's
     RADV or ANV, or NVIDIA's) and glibc 2.38 or newer -- SteamOS on a
     Steam Deck has both.

   On Windows and Linux, the download depends on the CPU:

   - CPUs with AVX2 take the normal download (`...-win64.zip`,
     `...-linux-x86_64.tar.gz`). That is Intel Core 4th generation (Haswell,
     2013) or newer, AMD Ryzen and every Zen CPU, AMD Excavator APUs, and
     the Steam Deck.
   - Older CPUs take the NoAVX2 download (`...-win64-NoAVX2.zip`,
     `...-linux-x86_64-NoAVX2.tar.gz`). That is Intel Core 1st to 3rd
     generation (Nehalem, Sandy Bridge, Ivy Bridge), Intel Pentium and
     Celeron models without AVX, and AMD FX and other Bulldozer-family CPUs.
     The NoAVX2 version is slower: it does the same work with older
     instructions. The game still needs SSE4.2, so Intel Core 2 and AMD
     Phenom cannot run it.
   - To tell which one you have: start the normal download. On a CPU
     without AVX2 it does not crash. It says that this PC needs the NoAVX2
     download and offers to open the releases page. You can also look up
     your CPU (Windows: Settings > System > About) and check whether its
     specifications list AVX2.
   - The launcher's version line says "(NoAVX2)" when you run that version.
     Its updates fetch the NoAVX2 download again.

   About 16 GB of free disk space for the game, plus 10 GB more if you
   install the Japanese voice pack and about 3 GB for the Spanish
   translation. The install folder should be on a
   drive that takes links between folders (NTFS or APFS, not exFAT).

2. Your copy of Drakengard 3, US release, as one of:

   - the disc (BLUS31197) dumped to a folder (the one that contains
     PS3_GAME),
   - a DECRYPTED disc image (.iso), or
   - the PSN release's game package (NPUB31251): the .pkg file a
     PlayStation 3 downloads for it, UP0082-NPUB31251_00-DOD3MAINGAME0000
     (15.6 GB). No licence files are needed.

   The easiest way is PS3 Disc Dumper (https://github.com/13xforever/ps3-disc-dumper,
   free, for Windows, macOS and Linux) with a compatible Blu-ray drive: it
   reads your disc and writes a decrypted folder, which the setup takes as
   it is. A modded PS3 (multiMAN, webMAN MOD) can also copy the disc to a
   decrypted folder or image. An image ripped with an ordinary disc tool is
   still encrypted and will be refused, and so are other regions (EU, JP),
   the European PSN release among them.

3. The game's 1.01 update, as the package file a PlayStation 3 downloads:
   UP0082-BLUS31197_00-DOD3PATCH0000000-A0101-V0101-PE.pkg (172 MB). The
   port runs the updated game, so the update is required. The setup checks
   it is the genuine 1.01 package. This is the disc release's update, and
   the PSN release takes it too; the PSN release's own update is not
   needed.

4. Optionally, the DLC packages you own (the .pkg files your PlayStation 3
   downloads for them, UP0082-NPUB31251_00-...): the Japanese Voice Pack,
   the six prologue chapters, the garbs and weapons, the music packs. No
   licence files are needed.

You do not need a PlayStation 3 emulator, firmware, or any other tool: the
setup unpacks the packages and prepares the game's executable itself.


## Installing

Windows:

1. Unzip the release anywhere you like (not inside Program Files).
2. Run dod3.exe. Windows may show a SmartScreen warning the first time,
   because the program is not signed: choose "More info", then "Run anyway".
3. The setup opens. Add your files -- the disc image or folder (or the PSN
   game package), the update package, and any DLC packages -- with Add
   Files / Add Folder; each one is
   recognised by itself, in any order. Then Install. The game's files are
   copied next to dod3.exe into the "game" folder (a few minutes).
4. Play. The graphics shaders come compiled, in the "cache" folder, and
   the game prepares them for your graphics card in the background at
   start-up; a scene they miss may stutter the first time only. From then
   on dod3.exe opens the launcher (below).

macOS:

1. Unzip the release and move "Drakengard 3 Recompiled.app" to
   Applications (or anywhere you like).
2. The first time, macOS refuses to open it, because the app is not
   notarised by Apple. On macOS 15 and later: try to open it once, then go
   to System Settings > Privacy & Security and choose "Open Anyway". On
   macOS 13 and 14: Control-click the app, choose Open, then Open again.
   After that it opens normally.
3. The setup opens, as on Windows. The game's files go into
   ~/Library/Application Support/Drakengard 3 Recompiled.

Linux (experimental):

1. Unpack the release anywhere you can write to (not under /usr or /opt).
2. Run dod3 in that folder. The setup opens, as on Windows, and the game's
   files go into the game folder beside dod3. Add Files and Add Folder use
   the desktop's own picker (kdialog or zenity); with neither,
   `./dod3 --install <disc or game .pkg> <update .pkg> [DLC .pkg ...]` in
   a terminal installs the same way. If the folder cannot be written to,
   everything goes into ~/.local/share/dod3-recomp instead.
3. Steam Deck: do the setup in Desktop Mode, then in Steam, Add a Game >
   Add a Non-Steam Game, and pick dod3, to play it in Game Mode with the
   Deck's own controls. Started outside Steam on a Deck (Desktop Mode, from
   the file manager or a terminal), the game reads the Deck's controls as
   the pad only and leaves the keyboard and mouse alone: Steam's desktop
   layout turns the Deck's buttons into keys there, and every press would
   arrive twice (one of them as Esc, which opens the pause menu). With a
   keyboard of your own plugged in, start it with DOD3_KEYBOARD=1.

Without adding the files one by one (any of the three): the setup's first
page has Find My Files Automatically. It shows a folder named "install"
beside the game, with its whole path; copy your files into it (the game,
the update, any DLC packages), press Rescan, and it lists what it found and
what is still missing, then installs it. It looks in that folder and
nowhere else by itself; Look in Another Folder points it at a folder of
your choice. These pages work with a controller or a touch screen alone,
where a file picker does not. Once the game is installed, they offer to
delete the copies in the install folder.

## The launcher

Once the game is installed, it opens on a launcher, over the game's own key
art (from your copy of the game):

- Play (Enter, or the pad's confirm button, starts it straight away)
- Mods: the Spanish translation, the DLC Undub and any other mod package
  you add, what of them is installed, a switch to turn one off and on
  again, Remove, and Add Files / Add Folder for more (see Mods below)
- DLC: which of the 20 packs are installed, and Add DLC Packages
- Settings: the display, graphics, controls (the keyboard's keys too),
  system settings and cheats, saved to dod3.ini as you change them
- Trophies: the game's trophies, what you have earned and when (see
  Trophies below)
- Game Files, at the bottom: the setup, to install the disc or the update
  again
- Credits, at the bottom: the projects the port is built on
- Update to ..., at the bottom (Windows), once a newer release is out: its
  notes, and Install Update (see Your saves, and updating)

It works with the mouse, the keyboard and a controller (Esc or the pad's
back button closes a page). To start the game without it, set Settings >
System > Launcher at Start to Off; holding Shift (Option on a Mac) while
starting the game opens it anyway (on Linux, start it with DOD3_LAUNCHER=1
in the environment; in Steam, as the launch options
`DOD3_LAUNCHER=1 %command%`).

To run the setup again -- to replace a file -- use Game Files in the
launcher, or run dod3.exe --setup from a command prompt on Windows
(./dod3 --setup on Linux).
Everything already installed stays.

### RecompLauncher and Quiver Launcher

RecompLauncher (recomplauncher.com) and Quiver Launcher (quiverlauncher.com)
can install, set up, update and start the game for you. Both read
recomplauncher.json, which comes with each release (RecompLauncher's Mac
version takes the Mac download too):

- Their setup asks for the same files as ours: the game (the disc image, the
  disc's folder or the PSN package), the 1.01 update package and any DLC
  packages (Quiver Launcher asks for the first two only). Each DLC has a
  row of its own, by name; a package put in another DLC's row is installed
  all the same. It runs
  `dod3.exe --prepare` (`dod3 --prepare` on Linux, the app's program on a
  Mac), which installs them with no window, and on later runs leaves what is
  installed already alone.
- Their Settings tab changes the main settings in dod3.ini: resolution,
  display mode, frame rate, v-sync, aspect ratio, upscaling and frame
  generation, HDR, anti-aliasing, texture filtering, field of view,
  renderer, language and Skip Intro.
- Play starts the game straight away. Our launcher, with its Mods, DLC and
  Trophies pages, opens first when "Game's Own Launcher" is On in their
  Settings tab, or when you hold Shift (Option on a Mac) as the game starts.
- They bring each new release themselves, so our launcher does not check for
  updates while one of them started it (they set RECOMPLAUNCHER=1). Your
  game, saves and dod3.ini stay as they are.
- Their Saves page backs up gamedata/dev_hdd0/home/00000001/savedata (the
  saves) and gamedata/trophies.
- RecompLauncher also counts your trophies as its achievements: see Recomp
  Achievements under Trophies.
- RecompLauncher's Shaders tab (its looks, on ReShade) works with Direct3D
  12, the default renderer. With Vulkan it loads ReShade as a Vulkan layer,
  which has not been tried with the game yet. See ReShade below.
- On a Mac, a game RecompLauncher installed keeps its files, settings and
  saves in RecompLauncher's folder for it, beside the app, not in
  ~/Library/Application Support. A copy you installed yourself and one
  RecompLauncher installed are separate games, each with its own saves.

If the setup cannot open its window, it can run from a command prompt:

    dod3.exe --install <disc .iso or folder> <update .pkg> [DLC .pkg ...]

and `dod3.exe --check <file>...` says what the setup makes of each file
without installing anything. `dod3.exe --prepare --game=<file>
--update=<file> [--dlc1=<file> ...]` is the same install for other
launchers: it prints its progress as `progress <0 to 1> <step>` lines.


## Settings

In the launcher: Settings, in five tabs (Display, Graphics, Controls,
System, Cheats), sets the settings below and saves them to dod3.ini as you change
them; the game uses them from its next start.

In the game: Settings > Graphics Settings (on the title menu, next to
Audio Settings) sets the resolution, display mode, frame rate, v-sync,
anti-aliasing (FXAA, or MSAA 2x/4x/8x), texture filtering and field of
view. Settings > System Settings sets whether the logos and opening movie
are skipped, what the game does while its window is in the background
(keep running, mute, or pause), which controller's buttons the game shows,
the mouse's sensitivity, the renderer and the blood on the screen.
Settings > Advanced Graphics sets the aspect ratio and the engine's own
shadow quality, motion blur, post-processing, depth of field, draw distance
and tree detail. Settings > Picture Settings sets the post-processing
quality and HDR (Windows and macOS). The title menu's last entry, Quit
Game, closes the game, and in play the Select menu's last entry, Quit to
Desktop, does: each asks first, with No under the cursor (what you did
since the last save is lost, as when the window is closed). Settings > Quit
Game is the same from any Settings menu: set Exit to Desktop to Yes and
confirm.
Confirm with X to save them; everything but the renderer, Skip
Intro, Shadow Quality and Post-Processing Quality changes at once (a second
of black while the resolution or display mode switches; Tree Detail in the
next area the game loads), those four the next time the game starts.

The first start adds the pages to the game's menu, which takes a second or
two. The game's own files are not changed.

Or edit dod3.ini (next to dod3.exe; on a Mac, in the Application Support
folder above). It explains each setting:

| Setting | What it does |
|---|---|
| RSX_SCALE | Internal resolution as a multiple of 1280x720: 1.5 = 1080p, 2 = 1440p, 3 = 4K. Above the window's size it is averaged down: supersampling |
| RSX_DISPLAY | windowed, borderless (recommended for full screen) or fullscreen. With several displays (Windows): the game opens on the one the launcher is on; borderless and fullscreen cover the display the window is on, at that display's size, and a borderless window moved to another display (Win+Shift+arrow) is laid out again for it |
| RSX_WINDOW | Window size in windowed mode, e.g. 1920x1080 |
| RSX_VSYNC | 1 to sync to the display; 0 lets the frame rate exceed its refresh |
| DOD3_FPS | Frame-rate cap: 60 is tested and recommended, 120 works; adaptive holds the highest rate from 120 down to 30 that the scene keeps up with; uncapped removes the cap; unset keeps the original 30 |
| DOD3_FOV | Field of view: 5 to 30 degrees added to the gameplay camera's 65; cutscenes keep their framing. Unset is the original |
| DOD3_ASPECT | Aspect ratio, your screen's shape: 16:10, 21:9, 32:9, a ratio such as 2.39, or auto (the window's). Wider shows more at the sides in play and cutscenes, 16:10 more above and below; the HUD keeps its 16:9 layout in the middle, and the title, menus and movies are 16:9 in the middle of the screen. A screen of another shape shows it with bars (a 16:9 screen set to 21:9 shows what a 21:9 one would). A wider view is 1280 game pixels wide, so raise RSX_SCALE to keep it sharp. Unset is 16:9 |
| RSX_ANISO | Texture filtering: 1 (original) to 16 (16x anisotropic, the default) |
| RSX_AA | fxaa, or msaa2 / msaa4 / msaa8 (MSAA costs a lot at 4K); unset is off |
| DOD3_SHADOWS | high or ultra: sharper, more defined shadows (ultra costs a few percent); unset is the original. From the next start |
| DOD3_MOTION_BLUR | 0 turns motion blur off |
| DOD3_POSTFX | 0 turns off depth of field, bloom and the colour grading |
| DOD3_DOF | 0 turns off only the depth of field, the blur of what is near and far; the bloom and the colour grading stay |
| RSX_HDR | Windows (Direct3D 12 or Vulkan): 1 shows the game in HDR on a display that has HDR on in Windows (Settings > Display > Use HDR): the picture at the brightness below, with its shadows as an SDR display shows them (Windows' own conversion of an SDR game washes them out), and the light the game clips at white -- the sky, fire, glints on blades -- brighter than white, up to the display's peak. The HUD and menus stay at the brightness below. The bright parts come from the next start when HDR is switched on in the game. macOS (Metal): 1 shows it in HDR on a display with EDR headroom (a MacBook Pro's XDR display; an external HDR display with HDR on), white at the system's SDR white; the extra brightness follows the brightness setting, and macOS takes it back while the window is covered. Unset is SDR |
| RSX_HDR_HIGHLIGHTS | 0 keeps HDR's picture within white: no brighter highlights |
| RSX_HDR_HUE | Windows: how much of its own colour the brightest light (fire, lamps, the sun) keeps in HDR, 0 to 1. 1 keeps all of it; 0 whitens it as the SDR picture does. Unset is 0.5 |
| RSX_HDR_PEAK | Windows: the brightest the display shows, in nits, which the highlights roll off toward. Unset is what the display reports |
| RSX_HDR_WHITE | The brightness of white in HDR, in nits (100 to 400). Windows: unset is 203 nits, where HDR games put it; `windows` follows Windows' SDR content brightness slider. On a Mac, unset is the system's SDR white, which a setting counts as 100 nits |
| DOD3_POSTFX_QUALITY | high: above 1280x720, the depth of field and bloom are drawn smoothly, and what is out of focus stays soft instead of showing sharp detail through the blur (the port's own version of the game's post-processing shader). The same picture as Original at 1280x720. Unset is the original. From the next start |
| DOD3_SCREEN_BLOOD | Blood over the screen in combat: border leaves out the splashes and keeps the blood around the edges at low health, a warning; 0 leaves out both. Unset is the original |
| DOD3_DRAW_DISTANCE | 2, 3, 5 or 10: props, bushes and small trees are drawn from that many times as far away; unset is the original |
| DOD3_TREE_LOD | 2, 3, 5 or 10: the large trees are drawn, and stay their full models, that many times as far away; unset is the original. From the next area loaded |
| DOD3_LANGUAGE | fr: the game in French, the disc's other language -- its text and subtitles, the 1.01 update's and the DLC's too, and the port's Settings pages; the voices stay as they are. In the launcher: Settings > System > Language. Unset is English |
| DOD3_SKIP_INTRO | 1 (default) skips the logos and the opening movie at start-up; 0 keeps them |
| DOD3_LAUNCHER | 0 starts the game straight away, without the launcher; holding Shift (Option on a Mac) while it starts opens the launcher anyway. Unset opens it at every start |
| DOD3_UI_LANGUAGE | The launcher's and the setup's own language (not the game's text): en, ru, es or fr, or the code of a translation in a `lang` folder beside the executable ([TRANSLATING.md](TRANSLATING.md)). The first start asks, with the system's language chosen for you if there is a translation for it, and writes the answer here; Settings > System > Launcher Language changes it. Unset follows the system's language |
| DOD3_UPDATE_CHECK | Windows: 0 stops the launcher asking GitHub for a newer release when it opens. In the launcher: Settings > System > Check for Updates. Unset asks |
| DOD3_UNFOCUSED | While the window is in the background: unset keeps running, mute silences the audio, pause stops the game until you come back |
| DOD3_SONG_AUTOPLAY | 1 plays the song of branch D's final mission for you: every note is pressed on its time (the RPCS3 patch "Auto Play Song of The D Branch Final Mission", by bucanero). In the launcher: Settings > Cheats > Final Song Auto-Play. Unset is off |
| RSX_UPSCALE | Upscaling: the scene is drawn smaller than the Resolution and rebuilt at it from several frames, while the game's interface is drawn at the Resolution itself; at Native quality it is anti-aliasing only. dlss: NVIDIA DLSS (RTX cards); fsr3: AMD FSR (any card; a newer FSR where the driver offers one); xess: Intel XeSS (any recent card); taa: the renderer's own, softer; fsr: FSR 1.0, which works on a single frame. The first three need their library beside dod3.exe (a release has them), and the launcher offers only those it finds, DLSS only on a system with an NVIDIA card. A character or effect that moves fast can leave a faint trail. Windows, Direct3D 12; with HDR on all of them work but FSR 1.0; MSAA and FXAA are left out while one is on. In the launcher: Settings > Display > Upscaling. From the next start; unset is off |
| RSX_UPSCALE_QUALITY | How much smaller the scene is drawn: native (the same size), quality (1.5 times smaller each way), balanced (1.7), performance (2), ultra (3), or a fraction from 0.25 to 1. Unset: quality; for FSR 1.0 native, where it enlarges a Resolution smaller than the window. Settings > Display > Upscaling Quality |
| RSX_FRAMEGEN | fsr: frame generation by AMD FSR (any card): a generated frame is shown between each two the game draws, so the frame rate shown is twice the game's. The game's own rate is held to half the display's. It works best from 60 frames a second up; fast effects can smear in the generated frames. It runs FSR upscaling at Native quality when no upscaler is chosen. A window or borderless, not exclusive full screen; with HDR on as well. Settings > Display > Frame Generation. From the next start; unset is off |
| RSX_RESHADE | ReShade (Windows, Direct3D 12): unset or auto suits the game to ReShade when ReShade is loaded with it: each frame presented before the next starts, frame generation off, and the scene's depth given to ReShade's depth effects. 1 does it without ReShade, 0 never. See ReShade below |
| DOD3_PERF_OVERLAY | fps: the frame rate at the top left of the game (Windows, Direct3D 12 for now); full: with the frame time, the longest of the last 180 frames and their graph, whose line is 16.7 ms. In the launcher: Settings > Display > Performance Overlay. From the next start; unset is off |
| DOD3_TROPHY_POPUPS | 0 leaves out the pop-up at the top right of the game as you earn a trophy (Windows, Direct3D 12 for now). The trophies are kept either way, in gamedata/trophies, and listed on the launcher's Trophies page. In the launcher: Settings > System > Trophy Pop-ups. Unset shows them |
| DOD3_CHEAT_HEALTH | 1 keeps your health full: Zero's, or the dragon's in the sky. Enemies are hurt as usual. In the launcher: Settings > Cheats > Infinite Health. From the next start; unset is off |
| DOD3_CHEAT_INTONER | 1 fills the Intoner gauge at the first blood and keeps it full, in Intoner mode too. Settings > Cheats > Full Intoner Gauge |
| DOD3_CHEAT_ITEMS | 1: items are not used up, and upgrading a weapon at the shop keeps its materials (the gold is still paid). Settings > Cheats > Infinite Items |
| DOD3_CHEAT_TIME | 1: a mission's time limit does not count down. Settings > Cheats > Frozen Time Limits |
| DOD3_PROMPTS | The buttons the game shows: unset follows the controller you hold; or ps3, ps4, ps5, xbox, switch, keyboard |
| DOD3_MOUSE_SENS | How far the mouse turns the camera; 1 is the default. DOD3_MOUSE = 0 turns the mouse off |
| DOD3_KEYBOARD | 0 turns the keys of the table below and the mouse camera off; 1 turns them on where they are off by themselves: a Steam Deck started outside Steam (see Installing) |
| DOD3_FREECAM, DOD3_PHOTOMODE | 0 leaves out the free camera (F5) or the photo mode (F6); their keys and other settings are listed in the file (see Free camera) |
| KEY_CROSS, KEY_MOVE_UP, ... | Windows: the keys for each pad button and stick direction (the file lists them all) |
| DOD3_CAMERA_SPEED | original gives the camera stick the game's own speed, which falls as the frame rate rises; unset keeps it at the console's |
| PAD_DEADZONE | A controller stick's dead zone, in percent of its travel: unset is 8; 0 reads the stick as it is |
| RSX_BACKEND | Windows: vulkan for the Vulkan renderer (experimental); unset is Direct3D 12 |


## HDR

On a display that can show HDR, the game can use it: Settings > Picture
Settings > HDR in the game, or `RSX_HDR = 1` in dod3.ini.

- Windows: turn HDR on for the display in Windows first (Settings > Display
  > Use HDR). Direct3D 12 and Vulkan both do it.
- macOS: a display with EDR headroom, such as a MacBook Pro's XDR display,
  a Pro Display XDR, or an external HDR display with HDR on.
- Linux: not yet.

The game draws its scene with more light than an SDR screen shows and cuts
it off at white. In HDR that light is kept: fire, lamps, embers and glints
on blades go on above white, up to your display's peak, rolled off smoothly
instead of cut, with the game's own colour grading. Everything up to about
three quarters of white is the SDR picture itself -- the same colours and
the same dark shadows -- at the brightness HDR Brightness sets for white.
The HUD, menus, movies and pop-ups stay at that white.

- HDR Brightness: on Windows the default is 203 nits, where HDR games put
  white; As Windows takes Windows' SDR content brightness instead (on a Mac,
  Auto is the system's normal white). A lower white leaves the highlights
  more room above it. On a Mac a value counts the system's white as 100
  nits: Auto or 100 matches the rest of the screen, 200 is twice as bright.
- HDR Peak Brightness (Windows): Auto is what the display reports; set it
  lower if the brightest parts lose detail, as on a display that reports
  more than it shows.
- HDR Highlight Colour (Windows): how much of its own colour the brightest
  light keeps. Balanced is the default; Full keeps all of it (deep orange
  fire), As SDR whitens it as the SDR picture does.
- Switching HDR on in the game changes the picture at once; the brighter
  highlights need HDR on when the game starts, so they come at the next
  start. `RSX_HDR_HIGHLIGHTS = 0` keeps the picture within white.
- On a Mac the room above white follows the brightness setting, and macOS
  takes it back while the game's window is covered.


## ReShade

ReShade (reshade.me) lays effects of its own over the game's picture:
sharpening, colour, ambient occlusion, depth of field. On Windows it works
with the game's default renderer, Direct3D 12:

1. Run ReShade's setup, choose `dod3.exe`, then "Microsoft DirectX
   10/11/12". It puts its `dxgi.dll` and `ReShade.ini` beside `dod3.exe`.
   Pick the effects you want (or later, from its menu).
2. Start the game. ReShade's banner shows at the top; Home opens its menu.
   `dod3.log` has the line `ReShade mode on (RSX_RESHADE=auto, ReShade
   loaded as dxgi.dll)`.
3. To take ReShade out again, delete `dxgi.dll` and `ReShade.ini` (and the
   `reshade-shaders` folder) from beside `dod3.exe`.

Keep the renderer on Direct3D 12 (Renderer in the launcher's Settings, or
`RSX_BACKEND` unset): everything below is for Direct3D 12.

With Vulkan, install ReShade with its Vulkan option instead, and make sure
there is no `dxgi.dll` beside `dod3.exe`. `dod3.exe` also loads Direct3D,
so ReShade's setup suggests its DirectX option; with that `dxgi.dll` beside
the game, a Vulkan run crashed at start on an AMD card (issue #44). The
game's ReShade mode below is for Direct3D 12 only. ReShade's Vulkan layer
itself works with the game (tried on an NVIDIA card), and its depth effects
need two settings there that ReShade does not make by itself: in Add-ons >
Generic Depth, tick "Copy depth buffer before clear operations"; and in
"Edit global preprocessor definitions", set
`RESHADE_DEPTH_INPUT_IS_REVERSED` to 0 (on Vulkan the game's depth runs from
0 near to 1 far).

While ReShade is loaded the game suits itself to it (`RSX_RESHADE`, unset or
`auto`; `0` turns this off, `1` turns it on without ReShade):

- Each frame is presented before the next one starts, so ReShade's effects
  see one whole frame. With a frame-rate cap the frames still come at even
  intervals; the game may lose a few frames a second where it has little to
  spare.
- Frame generation is off: ReShade cannot see into its swap chain.
  `dod3.log` says so when `RSX_FRAMEGEN` asks for it. The upscalers work.
- The scene's depth goes to ReShade's depth effects (ambient occlusion such
  as MXAO, depth of field, DisplayDepth): the game clears its own depth
  buffer partway through a frame, and its size is the internal resolution's,
  not the window's, so ReShade found nothing usable in it. The game now draws
  the scene's depth, just before each present, into a depth buffer of the
  window's size, placed where the picture is (the bars around a picture of
  another shape are far away), and ReShade's Generic Depth add-on picks that
  one by itself. Movies and loading screens have no depth: everything is
  far. (The title screen draws a scene behind its menu, and that scene's
  depth is what effects see there.)

ReShade's settings for the depth:

- Add-ons > Generic Depth: the defaults work. Its list shows the game's own
  depth buffers (D32S8, at the internal resolution) and this one (D32, the
  window's size), which is ticked. If another is ticked (settings carried
  over from another game), set "Filter by depth buffer format" to D32: only
  this one is D32. Leave "Copy depth buffer before clear operations" off.
- Depth input (Edit global preprocessor definitions, or DisplayDepth's
  options): the defaults are right. `RESHADE_DEPTH_INPUT_IS_REVERSED` 1 (the
  depth is reversed: near is 1, far 0), `RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN`
  0, `RESHADE_DEPTH_INPUT_IS_LOGARITHMIC` 0, no offset, scale 1.
  `RESHADE_DEPTH_LINEARIZATION_FAR_PLANE` (1000) only sets how fast the
  depth effects fade with distance. ReShade's setup chooses the direction
  for a game by the year in the program's copyright, which `dod3.exe` has
  from 0.7.3 on: a ReShade set up for an earlier version wrote
  `RESHADE_DEPTH_INPUT_IS_REVERSED=0` into ReShade.ini; set it to 1 (with
  0, DisplayDepth shows near things white and the sky black).

Effects are laid over the whole picture: the HUD, menus, subtitles and the
trophy pop-ups too, as in any game, and under the HUD the depth is the
scene's.

HDR: with HDR on, ReShade gets the HDR picture (scRGB, 16 bits a channel,
highlights above 1.0), which most effects are not made for: they darken,
clip or tint it. Turn HDR off while you use ReShade, or use effects made for
HDR.

RecompLauncher's Shaders tab (its "looks") uses ReShade the same way, put
beside the game for one start: with Direct3D 12 the game finds it and suits
itself as above.


## Trophies

The game's 72 trophies are earned as on the console, read from your copy's
own trophy list, and kept in gamedata/trophies (NPWR04682.json) with your
saves: back that folder up with them. Trophies earned with earlier versions
of the port carry over. Nothing goes to PSN. Only when RecompLauncher
starts the game are they passed on, to RecompLauncher (see below).

- In the game: a pop-up at the top right as you earn one, with its icon,
  name and grade (a platinum follows the trophy that completes it). Windows
  with Direct3D 12 for now; Settings > System > Trophy Pop-ups in the
  launcher turns them off.
- In the launcher: Trophies lists them all with the date you earned each, by
  grade, filtered by earned or not; hidden trophies keep their secret until
  earned (Show Hidden reveals them).

### Recomp Achievements (RecompLauncher)

When RecompLauncher starts the game, your trophies also count as Recomp
Achievements, RecompLauncher's own achievements: its pop-up, its
Achievements tab, Beaten and Mastered, and its leaderboards. Started any
other way, the game does none of this.

- Each trophy counts as you earn it. The platinum is not in the list:
  earning all the other trophies of the main game is "Mastered". The DLC
  chapters' trophies are extras, as on the console: they give points but
  are not needed for Mastered.
- RecompLauncher then shows its own pop-up, so the game's pop-up is left
  out (except for the platinum's).
- Trophies you earned before (in gamedata/trophies) are sent too, marked as
  earned earlier. RecompLauncher counts those, and the ones earned with a
  cheat on (the launcher's Cheats tab, Final Song Auto-Play included) or
  right after a save is loaded, as "Casual" rather than "Ranked".
- The game only talks to RecompLauncher on your own computer, over a local
  pipe. It never goes online itself.


## Controls

Xbox, PlayStation (DualShock 4, DualSense) and Switch Pro controllers,
wired or over Bluetooth, plugged in before or during the game. With
several connected at the start, player 1 is the first the system lists;
after that, the first plugged in. The buttons follow their positions, so
the bottom face button is Cross whatever the pad prints on it.

Other pads work when they are known as controllers: most third-party
ones are in their Xbox (XInput) mode, and in their DirectInput mode
through the community's list of mappings, gamecontrollerdb.txt beside
the game (replace it with a newer one from
github.com/mdqinc/SDL_GameControllerDB if your pad is too new for it).
dod3.log names every pad it opens, as `[cellPad] port 0: ...`, and every
device it leaves out for want of a mapping. The launcher itself is driven
by Xbox-type (XInput) pads, the keyboard and the mouse only.

A stick's first 8% from its centre reads as the centre, so a worn stick
does not scroll menus or drift the camera by itself; PAD_DEADZONE in
dod3.ini sets another percentage (0 for none). Keys and mouse buttons
that are already down when the game's window comes to the front are not
read until you let go of them.

The game shows the buttons of the controller you hold: A and B on an Xbox
pad, B and A on a Switch one, the DualShock 4's or the DualSense's own, the
keys when you play on the keyboard. It changes when you plug another pad in
or pick up the other of pad and keyboard;
Settings > System Settings > Button Prompts fixes it to one (PlayStation 3
is the game's original art). The prompts that are words follow it too:
the title screen's "Press the START Button" and the cutscenes' "Press
START to Skip" name OPTIONS, MENU or + instead, or on the keyboard show
Enter (the first key you bound to Start, if Enter is not one of them); the
dragon's call bar and the pad pictured on the controller settings page
wear your buttons; and the tips and tutorials that name a control in words
show its button or keys.

The camera stick turns the camera at the speed it has on the console
whatever the frame rate. The game itself slows it as the frame rate rises
(a quarter of the speed at 120 frames a second); DOD3_CAMERA_SPEED =
original in dod3.ini gives that back. The game's own Controller Settings
(camera sensitivity, inverted axes, the chase camera) work as before.

### Keyboard and mouse

The mouse turns the camera and the keys are the pad's buttons, with or
without a controller plugged in: use either at any moment, and the prompts
on screen follow the one you touched last.

| Key | Button | In play |
|---|---|---|
| W A S D | Left stick | Move |
| Mouse | Right stick | Camera |
| Left mouse button | Square | Attack |
| Right mouse button | Triangle | Strong attack |
| Space | Cross | Jump; confirm in menus |
| E, Backspace | Circle | Guard; back in menus |
| Shift | R1 | Evade |
| Q, middle mouse button | L1 | Lock on |
| Mouse wheel | Right stick left and right | Switch target |
| R, F | L2, R2 | Weapon menus |
| V | L3 and R3 together | Intoner Mode (C and X press one each) |
| Arrow keys, 1 2 3 4 | D-pad | Menus; items |
| Esc, Enter | Start | Pause |
| Tab | Select | The select menu |

Every key can be changed in dod3.ini, which lists them, and the prompts
show the keys you chose. Settings > System Settings > Mouse Sensitivity
sets how far the mouse turns the camera; the game's own camera settings
apply to the mouse as they do to the stick. Escape pauses, so it no longer
closes the game: Quit Game on the title menu does, Quit to Desktop on the
Select menu, or Alt+F4 (Cmd+Q on a Mac).

On the dragon in the sky, the mouse moves the aiming cursor (the red ring
of the lock-on) and the cursor stays where you leave it; moving the mouse
past the edge of the screen turns the view. Hold the left mouse button and
sweep the cursor over enemies to lock on to them, then let go to fire at
all of them. W A S D move the cursor too, as the stick does on a pad.

While the game is in front the cursor is hidden and the mouse is the
game's; switch to another application (Alt+Tab, Cmd+Tab on a Mac) and it
is yours again. On a Mac the keys are places on the keyboard, the same on
every layout; Alt is the Option key, and CapsLock cannot be used. On Linux
too the keys are places on the keyboard, whatever the layout.

### Free camera

Press F5 in play or in a cutscene to fly the camera anywhere, for a
picture or a look around; F5 again gives the view back to the game. While
it flies, W A S D move it, E and Q take it up and down, the mouse turns it
and the wheel sets its speed; F8 holds the world still. Nothing you press
reaches the game meanwhile. The pad flies it too (sticks, R2 and L2 for up
and down). To switch it on and off from the pad, set DOD3_FREECAM_PAD = 1
in dod3.ini, then hold Select and press Start. All its keys and settings
are in dod3.ini and in docs/FREECAM.md (in the project's repository).

F6 is the photo mode: the same camera with a panel for the look of the
picture (depth of field, bloom, colour, presets), Zero's pose and face,
framing guides and a logo of your own. Tab shows and hides the panel; F6
again puts everything back. It needs Direct3D 12 (the default on Windows).
More in docs/PHOTOMODE.md (in the project's repository).


## Japanese voices

With the Japanese Voice Pack installed: on the title menu, Change
Outfits/Music > Voice > Language: Japanese, then start or continue a game.
Voices, lip-sync and the cutscene movies switch to Japanese.

The official pack has no Japanese for the six DLC chapters (the prologues),
and the 1.01 update switches the voices to English while one is played.
With the DLC Undub installed (see Mods below), the DLC chapters follow the
Language setting too: Japanese voices, lip-sync and movies there as well,
and English when English is chosen.


## Mods

The launcher installs mods on its Mods page: two fan-made ones it knows by
name, and any other that comes as a PS3 package (.pkg) for this game.
Unzip or unpack what you downloaded first, then add the files with Add
Files or Add Folder. Your own game files stay as they are: a mod's files
go to the game/mods folder (and the voice pack's folder, for the DLC
Undub).

- The Spanish translation by Traducciones Vacuno (TraduSquare, v1.1, for
  the US release BLUS31197): from its downloads, the
  Drakengard_ES_BLUS31197_V2.pkg and Drakengard_ES_BLUS31197DATA_V3.pkg
  packages and MOVIES.zip (the US game's download), and if you have the
  DLC, Drakengard_DLC_ES_BLUS31197_NPUB31251_V2.pkg and, with the Japanese
  Voice Pack, Drakengard_ES_DLC_Voices_BLUS31197_NPUB31251_V2.pkg. Add
  them as they are, the movies' .zip too; do not copy anything into the
  game's folders by hand. The port's own Settings pages are there with it,
  in Spanish too (Ajustes gráficos, Ajustes del sistema, Gráficos
  avanzados); switched off, the game and the pages are in English again.

- The DLC Undub by Canzah and Slow (Japanese voices for the DLC chapters):
  unpack its .7z and add the folder that holds GAME and ISO with Add
  Folder. It needs the Japanese Voice Pack. It follows Change Outfits/Music
  > Voice > Language, as the pack does; the 1.01 update's executable needs
  no swapping here.

With both, the DLC chapters' text is the translation's in Japanese too,
where the translation has its own (the undub's is English text timed for
the Japanese voices).

French needs no mod: the disc, the 1.01 update and the DLC carry the
official French text, and Language (the launcher's Settings > System)
switches the game to it. A translation mod replaces the English text, so
it is not shown while the game is in French; and the DLC Undub's retimed
subtitles are English, so in French the DLC chapters keep the official
French timing under the Japanese voices.

Any other mod: add its .pkg as it is. A package made for the US release
(BLUS31197 on disc, NPUB31251 from PSN and for the DLC) that is not the
update, a DLC pack or the PSN game is taken as a mod, whichever kind of
package it is (the ones homebrew tools make, or laid out like Sony's own).
It is listed by the title it gives itself, or else by its file name, with
the file and its content ID under it. Its files go where the game reads
them: the update's folder, the game data, the DLC's folders, and for a
mod made for the PSN release, the game's own. What the port has no use
for is left out, and the card says so:

- an EBOOT.BIN. The port is its own executable, built from the US 1.01
  one, so a mod's executable is never run. A mod that only changes files
  works without it; one that needs its changed executable (a release for
  another region, a patched one) does not work as its author meant.
- system files (modules, trophies, licences) and files in a folder the
  game does not read.

A package with nothing else in it is refused, as is one for another game
or another region's release.

Two mods that replace the same file cannot be on together: the second is
refused, with the name of the mod to switch off first. Switch that one
off on its card and add the other again; either can be on, not both. The
file list a mod may bring along (PS3TOC.TXT, as the Spanish translation
does) is the exception: the launcher puts one together from those of
every mod that is on.

A mod may bring a script package of its own (SQEX03GAME.XXX), as some
translations do; the card says when one does. The port's additions are made
to that package, so the port puts them into the mod's: the Graphics
Settings, System Settings, Advanced Graphics and Picture Settings pages,
Quit Game and Quit to Desktop, and what works through them (the wider field
of view, the free camera and the photo mode, the Aspect Ratio setting's
wider view, the mouse on the camera, skipping the intro). The
mod's own changes stay. Where the mod has changed one of the parts an
addition needs, that addition is left out, and dod3.log says which (the
lines that start with "[menu]"). A package that is too different is played
as it is. If the Settings pages of this version cannot go in but the mod's
package has those of an earlier one, System Settings there has a row Exit
to Desktop.

To play without a mod for a while -- the game in English again, say --
turn the switch on its card in the launcher's Mods page to Off: its files
are set aside and the update's own put back, at once, and the game starts
without it. On puts it back, again at once. The DLC Undub has no switch:
Change Outfits/Music > Voice turns it on and off inside the game.

To take a mod out: Remove on its card in the launcher's Mods page. The
update's own files that a mod replaced are kept aside while it is
installed and put back. (A mod installed by an older version of the setup
has no such list: removing it asks for the update package, which puts the
update's files back, and takes out all the mods; it has no switch either.)

A mod copied into the update's folder by hand
(game/disc/game/BLES00000/USRDIR/PATCH next to dod3.exe) is played too, a
script package of its own in the same way. Without the port's Settings
pages, dod3.ini still sets the resolution, the display mode, the frame rate
and the anti-aliasing. Running the setup again with the update package puts
the update's own files back.


## Your saves, and updating

Saves, trophies and the game's own data are in the "gamedata" folder next
to dod3.exe (on a Mac, in the Application Support folder; on Linux, next to
dod3). Back that folder up to keep your progress.

On Windows the launcher looks for a newer release on GitHub each time it
opens (Settings > System > Check for Updates turns that off). When there is
one, "Update to ..." shows at the bottom: it opens the release's notes, and
Install Update downloads it, checks it against the SHA-256 GitHub lists for
it, puts its files in place of the old ones and starts the new version. Your
game, gamedata and dod3.ini are left as they are; if a file cannot be
replaced (another program has it open), every file is put back as it was.

To update by hand, unzip the new release into a new folder and move these
into it from the old one: game (the installed game), gamedata (saves) and
dod3.ini (your settings). Leave cache behind: a Windows release brings its
own compiled shaders, newer than the old folder's. Unzipping it over the
old folder works too. From 0.7.1, a Windows or Linux release has its default
settings as dod3.default.ini, which the game copies to dod3.ini only when
there is none, so yours stays (a release up to 0.7.0 brings a dod3.ini that
replaces yours: keep a copy and put it back). To uninstall, delete the
folder.


## If something goes wrong

- Each run writes dod3.log next to dod3.exe (the run before is kept as
  dod3.prev.log; on a Mac both are in the Application Support folder; on
  Linux next to dod3, or printed to the terminal when started from one).
  Please include it when you report a problem, with your GPU and CPU.
- The setup refuses a file it cannot use and says why: an encrypted disc
  image, another region or version, a package for another game, a damaged
  package (its checksum fails). `dod3.exe --check <file>` shows the same.
- "The game's executable could not be loaded": run dod3.exe --setup and add
  the update package again.


## Known issues

- Tested on few machines so far (Windows: i9-13900K with an RTX 4090;
  macOS: M1 Pro; Linux: a Steam Deck, in Desktop Mode). Reports from other
  hardware are welcome.
- Trophy pop-ups show on Windows with Direct3D 12 only so far; on Vulkan,
  macOS and Linux the trophies are earned and listed in the launcher without
  the pop-up. The upscalers, frame generation, the performance overlay and
  the photo mode are Direct3D 12's too.
- In HDR the brighter highlights come from the next start after HDR is
  switched on in the game.
- ReShade installed with its DirectX option (`dxgi.dll` beside the game)
  crashed a Vulkan run at start on an AMD card (issue #44). Use Direct3D 12
  with ReShade, or ReShade's Vulkan option for Vulkan (see ReShade).
- At an aspect ratio other than 16:9 (21:9, 32:9, 16:10) the HUD keeps its
  16:9 layout in the middle of the screen, and some of it can still be out
  of place: the pause screen's frosted background stays 16:9, and not every
  menu and effect has been checked at those shapes.
