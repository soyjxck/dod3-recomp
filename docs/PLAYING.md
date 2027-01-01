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
   - Or, experimentally, an Android device: see [Android](#android-experimental)
     below.
   - Or, experimentally, a PlayStation 5 that runs homebrew: see
     [PlayStation 5](#playstation-5-homebrew) below.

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

   The copy has to be whole. The setup checks the disc's folder, the disc
   image or the PSN package against the game's own list of its files
   (PS3TOC.TXT) and refuses one with files missing or of the wrong size, or
   an image that is cut short, and says how many and which one first: copy
   the whole disc again, or make the image again.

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
delete the copies in the install folder. On Android and the PlayStation 5
these pages are the setup (below).

## Android (experimental)

The Android version has run in the Android Emulator and on a phone
(Snapdragon 8 Elite, Adreno 830: [ANDROID.md](ANDROID.md#performance)), its
on-screen controls and a controller alike. Reports are welcome (with
dod3.log, below).

What you need:

- Android 12 or newer on a 64-bit Arm (arm64) device with Vulkan 1.3. On a
  device whose Vulkan the game cannot use, it says so in a message and
  closes.
- A controller, or none: the game draws on-screen controls of its own, with
  a drawer for pausing and a Controls page in the launcher
  ([ANDROID.md](ANDROID.md#on-screen-controls)). The setup and the launcher
  work by touch too.
- Your files, as for a computer (What you need, above).
- Room for both your copy of the files and the installed game at once: the
  game is installed into the app's own storage, about 16 GB besides the
  copy (more with the DLC). Once it is installed, the setup offers to
  delete the copy.

Installing:

1. Download dod3-recomp-<version>-android-arm64.apk on the device and open
   it. The first time, Android asks to let your browser or Files app
   install apps; allow it, then Install.
2. Copy your files (the disc's folder or a decrypted .iso, or the PSN game
   package; the 1.01 update package; any DLC packages) into a folder of
   their own on the device, such as Download/Drakengard 3. Android does not
   let an app look through the whole storage, the Download folder itself or
   Android/data, so they need a folder of their own. A file on a cloud drive
   has to be copied onto the device first.
3. Open Drakengard 3 Recompiled. With no game installed it opens the setup.
   Choose Look in Another Folder and pick that folder (the app keeps access
   to it, and looks in it again at the next start), or Pick Files for single
   files. The list says what was found and what is still missing.
4. Install. Keep the app on the screen until it is done: Android may stop
   an app that is not. The last page offers to delete the files you
   installed from; then Play.

The launcher (below) opens at every start on Android; it has no Launcher at
Start setting there. Its Game Files entry opens the setup again, to add DLC
or a mod. Its Settings leave out what a phone has no use for: the window's
mode and size, V-Sync, the mouse and the keyboard. A controller or a finger
works it, and Back goes back.

To update, tap the update offer at the bottom of the launcher. Tap
**Install Update** and confirm in Android. If Android opens Settings,
allow installs from this app, go back and tap **Retry**. You can also
install the newer APK over the app, including when upgrading from 0.8.6
or earlier. Both ways keep your game, saves and settings. Uninstalling
the app deletes them unless you choose to keep the data when Android asks.

Saves and settings are in the app's own storage, which a file manager or a
computer cannot reach. The log is dod3.log (the run before: dod3.prev.log)
in Android/data/io.github.soyjxck.dod3recomp/files. Files apps cannot open
Android/data from Android 13 on; from a computer with Android's adb tool:
`adb pull /sdcard/Android/data/io.github.soyjxck.dod3recomp/files/dod3.log`.


## PlayStation 5 (homebrew)

The port also runs on a PlayStation 5 as a homebrew title, PPSA93100. It is
experimental. It needs a console that runs homebrew titles from
/data/homebrew (it has been run on firmware 13.60); setting a console up for
that is not covered here.

Everything goes into one folder on the console, /data/homebrew/PPSA93100:
the port, your installed game, and what the game writes (your settings, your
saves, the log). The download, dod3-recomp-<version>-ps5.zip, holds that
folder with the port alone, none of the game.

What you need:

- A way to copy files to the console: an FTP server running on it and an
  FTP program on your computer, or a USB drive and a file manager on the
  console.
- Your files, as for a computer (What you need, above): the game, the 1.01
  update, any DLC.
- About 31 GB free on the console for the game with all its DLC, about 15
  GB without it. Installing on the console itself needs room for your
  copies as well.

There are two ways to install. The first is much faster.

### On a computer (the faster way)

1. Install the game on a Windows, macOS or Linux computer with that
   system's download of the same version (Installing, above).
2. Unzip the PS5 download. If you unzip it into the folder the game is
   installed in (beside dod3.exe; on a Mac, ~/Library/Application
   Support/Drakengard 3 Recompiled), so that the PPSA93100 folder is there,
   the next step finds it by itself.
3. Open the setup (Game Files in the launcher, or dod3.exe --setup) and on
   its first page press Prepare for PS5.
4. Choose Port: the PPSA93100 folder from the PS5 download. Choose Folder:
   where the new PPSA93100 folder is written, by default a folder named ps5
   in the folder the game is installed in. On the drive the game is
   installed on, the game's files are hard links: they take no extra space,
   and deleting the folder later does not touch your install. On another
   drive (a USB drive, say) they are copies. Include the DLC, off, leaves the
   DLC out.
5. Prepare. It writes the folder (about 31 GB with the DLC) and reads every
   file back. Stopped halfway, Prepare carries on where it left off.
6. Copy that PPSA93100 folder to /data/homebrew/ on the console: with an
   FTP program, or to a USB drive first and then with a file manager on the
   console.
7. Start Drakengard 3 Recompiled from the console's home screen.

### On the console

1. Copy the PPSA93100 folder from the download to /data/homebrew/ on the
   console.
2. Copy your files into /data/homebrew/PPSA93100/install: the game (a
   decrypted disc image, the disc's folder that holds PS3_GAME, or the US
   PSN package), the 1.01 update package and any DLC packages. Make the
   install folder, or start the title once: it makes it.
3. Start Drakengard 3 Recompiled. With no game installed it opens its setup:
   a page for the language the first time, then a list of what it found in
   the install folder and what is still missing. The D-pad or the left stick
   moves, Cross presses, Circle goes back; Rescan looks again after you have
   copied more.
4. Install. A console lets a title write quickly for about the first
   gigabyte and slowly after that (about 2 MB a second), so the whole game
   can take hours to install this way. Keep the console on until it is done.
   The setup cannot see the console's free space and shows only what the
   install needs: make sure there is room for your copies and the installed
   game at once.
5. When it is done it offers to delete the files in the install folder; then
   Play.

DLC and mods can be added the same way later: copy the packages into the
install folder and open Game Files in the launcher.

### Playing on the PS5

Once the game is installed, the title opens its launcher at every start:
Play, Game Files (the setup above), Settings and Trophies. With Launcher at
Start off (Settings > System, or DOD3_LAUNCHER = 0 in dod3.ini) the game
starts at once; holding R1 while the title starts opens the launcher all the
same. The game's own Settings menu has the port's pages too (Settings,
below). The launcher does not look for updates on the console; the
trophies show their pop-up in the game, as on a computer, and are listed in
the launcher.

### Updating on the PS5

Copy the new version's PPSA93100 folder over the one on the console,
letting it replace the files it brings. Do not delete the old folder first:
your game, settings and saves are in it, and the new version brings none of
them. It has no dod3.ini, only dod3.default.ini (the starting settings), so
your dod3.ini stays as it is.

### Where things are on the PS5

All in /data/homebrew/PPSA93100, which an FTP program reaches:

- dod3.ini: the settings (a text file: fetch it, change it, send it back).
  With no dod3.ini the title makes one from dod3.default.ini at its next
  start.
- gamedata: the saves (gamedata/dev_hdd0/home/00000001/savedata) and the
  trophies (gamedata/trophies). Copy it to your computer to back them up.
- dod3.log: the log of the last run; dod3.before.log is the run before.
  Please include it when you report a problem.

To see how fast the console writes, put an empty file named writetest.txt
into the folder and start the title: before anything else it writes test
files of 2 GB into the folder and times them, puts the times into dod3.log
(the lines that begin with [writetest]), deletes the test files and
writetest.txt, then starts as usual. Removing writetest.txt while it runs
stops it.

### The PS5 download's licence

The PS5 download links code of the PS5 homebrew toolchain that is under the
GNU General Public License, version 3 or later, so the download as a whole
is under the GPL (LICENSE-GPL-3.0.txt in the folder). Its source is the
project's repository (github.com/soyjxck/dod3-recomp) at the release's tag,
the ps3recomp fork (github.com/soyjxck/ps3recomp) and the native bodies
(github.com/soyjxck/dod3-decomp) at the commits that tag names, and the
upstream projects that THIRD_PARTY_NOTICES.md in the folder lists. The
project's own code stays under the MIT licence.


## The launcher

Once the game is installed, it opens on a launcher, over the game's own key
art (from your copy of the game):

- Play (Enter, or the pad's confirm button, starts it straight away)
- Mods: the Spanish, Russian, Turkish, Brazilian Portuguese and Ukrainian
  translations, the DLC Undub and other mod packages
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
- Update to ..., at the bottom (Windows, macOS and Linux), once a newer release is
  out: its notes, and Install Update (see Your saves, and updating)

It works with the mouse, the keyboard and a controller (Esc or the pad's
back button closes a page). On Windows the controller works it only while
its window is in front, so a press meant for another window does not move
through its menus. To start the game without it, set Settings >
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
  12, the default renderer: the game finds ReShade and suits itself to it
  (see ReShade below). With Vulkan (`RSX_BACKEND = vulkan`) RecompLauncher
  loads ReShade as a Vulkan layer. ReShade's Vulkan layer works with the
  game, with the two depth settings ReShade below gives, but RecompLauncher's
  looks have not been tried with Vulkan yet.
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

The launcher saves changes to dod3.ini as you make them. The game reads
them at startup. Look under Display for upscaling, frame generation and the
performance overlay, and under Controls for the camera options. Available
choices depend on your platform, graphics card and installed libraries.

In the game: Settings > Graphics (on the title menu, below Audio
Settings) sets, in this order, the resolution, display mode, aspect ratio,
frame rate, v-sync, field of view, anti-aliasing (FXAA, or MSAA 2x/4x/8x),
texture filtering, the performance overlay, upscaling and its quality,
then the quality preset, the engine's own texture, shadow,
draw distance, tree, character and effects detail and decals, the
post-processing quality, motion blur, depth of field, post-processing and
the renderer. Windows also offers sharpening and, when supported, the
DLSS model, frame generation, its multiplier and NVIDIA Reflex alongside
upscaling. The list shows ten rows at a time and scrolls as the cursor moves
past them. The frame rate goes from 30 to 360 a step at a time, faster
while the button is held, with Adaptive below 30 and Unlimited past 360
(the launcher has a slider for it). The quality preset (Very Low, Low,
Medium, Original, High, Very High, Max) sets the detail rows below it at
once; it says Custom once one of them is changed on its own. It leaves the
resolution, anti-aliasing, texture filtering and the effects that are a
matter of taste (motion blur, depth of field, blood) as they are.
Settings > Visual Settings, the game's own
brightness, gamma and blood splatter page, has the blood on the screen
and HDR (Windows and macOS) after them. Settings > System Settings sets
whether the logos and opening movie are skipped, what the game does while
its window is in the background (keep running, mute, or pause), which
controller's buttons the game shows, camera speed and, on desktop, mouse
camera and sensitivity. The title
menu's last entry, Quit Game, closes the game, and in play so does
the Select menu's last entry, Quit Game: each asks first, with No
under the cursor (what you did since the last save is lost, as when the
window is closed). The Select menu also has Photo Mode, above Quit to
Desktop: it closes the menu and starts the photo mode.
Confirm with X to save your changes. Camera Speed and Performance Overlay
take effect immediately. Mouse Camera, desktop upscaling, the DLSS model,
frame generation, its multiplier, NVIDIA Reflex, the renderer, Skip Intro
and Post-Processing Quality take effect on restart. Look for “next start”
beside a pending change. Changing resolution or display mode may briefly
blank the screen. Texture Quality, Tree Detail, Effects Detail and Decals
take effect in the next area the game loads.

The first start adds the pages to the game's menu, which takes a second or
two. The game's own files are not changed.

Or edit dod3.ini (next to dod3.exe; on a Mac, in the Application Support
folder above). It explains each setting:

| Setting | What it does |
|---|---|
| RSX_SCALE | Internal resolution as a multiple of 1280x720: 1.5 = 1080p, 2 = 1440p, 3 = 4K. Above the window's size it is averaged down: supersampling. Below 1 (0.5 = 640x360, 0.625 = 800x450, 0.75 = 960x540) it is drawn smaller than the original, for a weak GPU such as the Switch's |
| RSX_DISPLAY | windowed, borderless (recommended for full screen) or fullscreen. With several displays (Windows): the game opens on the one the launcher is on; borderless and fullscreen cover the display the window is on, at that display's size, and a borderless window moved to another display (Win+Shift+arrow) is laid out again for it |
| RSX_WINDOW | Window size in windowed mode, e.g. 1920x1080 |
| RSX_VSYNC | 1 to sync to the display; 0 lets the frame rate exceed its refresh |
| DOD3_FPS | Frame-rate cap: 60 is tested and recommended, 120 works; any number from 10 up holds that rate (the Settings offer every rate from 30 to 360: 40 or 45 suits a handheld such as the Switch, and above 120 the game's timing is untested); adaptive holds the highest rate from 120 down to 30 that the scene keeps up with; uncapped removes the cap; unset keeps the original 30 |
| DOD3_FOV | Field of view: 5 to 30 degrees added to the gameplay camera's 65; cutscenes keep their framing. Unset is the original |
| DOD3_ASPECT | Aspect ratio, your screen's shape: 16:10, 21:9, 32:9, a ratio such as 2.39, or auto (the window's). Wider shows more at the sides in play and cutscenes, 16:10 more above and below. The HUD stays centered while full-width overlays reach the sides. On ultrawide screens, letterboxed movies fill the height where possible, keeping room for subtitles. A screen of another shape shows it with bars (a 16:9 screen set to 21:9 shows what a 21:9 one would). A wider view is 1280 game pixels wide, so raise RSX_SCALE to keep it sharp. Unset is 16:9 |
| RSX_ANISO | Texture filtering: 1 (original) to 16 (16x anisotropic, the default; on the Switch 2x is) |
| RSX_AA | fxaa, or msaa2 / msaa4 / msaa8 (MSAA costs a lot at 4K); unset is off |
| DOD3_SHADOWS | high or ultra (Very High): sharper, more defined shadows (ultra costs a few percent); low or verylow: blurrier, and small or far objects lose their shadows sooner, for a weak GPU; off: no shadows but the baked ones. Unset is the original. At once |
| DOD3_MOTION_BLUR | 0 turns motion blur off |
| DOD3_POSTFX | 0 turns off depth of field, bloom and the colour grading |
| DOD3_DOF | 0 turns off only the depth of field, the blur of what is near and far; the bloom and the colour grading stay |
| RSX_HDR | Windows (Direct3D 12 or Vulkan): 1 shows the game in HDR on a display that has HDR on in Windows (Settings > Display > Use HDR): the picture at the brightness below, with its shadows as an SDR display shows them (Windows' own conversion of an SDR game washes them out), and the light the game clips at white -- the sky, fire, glints on blades -- brighter than white, up to the display's peak. The HUD and menus stay at the brightness below. The bright parts come from the next start when HDR is switched on in the game. macOS (Metal): 1 shows it in HDR on a display with EDR headroom (a MacBook Pro's XDR display; an external HDR display with HDR on), white at the system's SDR white; the extra brightness follows the brightness setting, and macOS takes it back while the window is covered. Unset is SDR |
| RSX_HDR_HIGHLIGHTS | 0 keeps HDR's picture within white: no brighter highlights |
| RSX_HDR_HUE | Windows and macOS: how much of its own colour the brightest light (fire, lamps, the sun) keeps in HDR, 0 to 1. 1 keeps all of it; 0 whitens it as the SDR picture does. Unset is 0.5 |
| RSX_HDR_PEAK | Windows and macOS: the brightest the display shows, in nits, which the highlights roll off toward. Unset is what the display reports (on a Mac, its headroom at the brightness it is set to, which also caps a value set) |
| RSX_HDR_WHITE | The brightness of white in HDR, in nits (100 to 400). Windows: unset is 203 nits, where HDR games put it; `windows` follows Windows' SDR content brightness slider. On a Mac, unset is the system's SDR white, which a setting counts as 100 nits |
| DOD3_POSTFX_QUALITY | high: above 1280x720, the depth of field and bloom are drawn smoothly, and what is out of focus stays soft instead of showing sharp detail through the blur (the port's own version of the game's post-processing shader). The same picture as Original at 1280x720. Unset is the original. From the next start |
| DOD3_SCREEN_BLOOD | Blood over the screen in combat: border leaves out the splashes and keeps the blood around the edges at low health, a warning; 0 leaves out both. Unset is the original |
| DOD3_COMBO_COUNTER | 0 hides the combo counter, the number of hits shown while you attack. Unset shows it |
| DOD3_DRAW_DISTANCE | 0.5, 0.75, 2, 3 or 10 (Very Low, Low, High, Very High, Max; any value from 0.25 to 100 works): props, bushes and small trees are drawn from that many times as far away; unset is the original |
| DOD3_TREE_LOD | 0.5, 0.75, 2, 3 or 10 (any value from 0.1 to 20 works): the large trees are drawn, and stay their full models, that many times as far away; unset is the original. From the next area loaded |
| DOD3_TEXTURES | low or verylow: the world's, characters', effects' and the sky's textures one or two steps softer, lighter on memory and the GPU; the interface keeps its own. For the textures loaded from then on. Unset is the original |
| DOD3_CHARACTER_LOD | low or verylow: characters switch to their simpler models sooner, where the game has them. At once. Unset is the original |
| DOD3_EFFECTS | low or verylow: fewer particles and small details, for the effects and areas started from then on. Unset is the original |
| DOD3_DECALS | 0: no new marks such as blood on the ground and walls. Unset is the original |
| DOD3_LANGUAGE | fr: the game in French, the disc's other language -- its text and subtitles, the 1.01 update's and the DLC's too, and the port's Settings pages; the voices stay as they are. In the launcher: Settings > System > Language. Unset is English |
| DOD3_SKIP_INTRO | 1 (default) skips the logos and the opening movie at start-up; 0 keeps them |
| DOD3_LAUNCHER | 0 starts the game straight away, without the launcher; holding Shift (Option on a Mac, R1 on a PlayStation 5) while it starts opens the launcher anyway. Unset opens it at every start. Android does not read it: the launcher opens there at every start |
| DOD3_UI_LANGUAGE | The language of the launcher and setup. Use `en`, `ru`, `es`, `fr`, `tr`, `pt-BR`, `uk` or the code of a [custom translation](TRANSLATING.md) in the `lang` folder beside the executable. The first launch suggests the system language if available and saves your choice here. Change it under Settings > System > Launcher Language. This setting leaves the game's text unchanged. |
| DOD3_UPDATE_CHECK | Windows, macOS, Linux and Android: 0 stops the launcher asking GitHub for a newer release when it opens. In the launcher: Settings > System > Check for Updates. Unset asks |
| DOD3_UNFOCUSED | While the window is in the background: unset keeps running, mute silences the audio, pause stops the game until you come back |
| DOD3_SONG_PROMPTS | Branch D's final song draws each note down a lane to a line, on the note's own time, so the press is where the note meets the line. Any of the song's buttons still counts. DOD3_SONG_PROMPTS_LEAD is how many seconds of notes the lane holds (0.75 to 6; unset is 2.4). In the launcher: Settings > Cheats > Final Song Prompts. Set to 1 to enable the lane. Off by default. From the next start |
| DOD3_SONG_AUTOPLAY | 1 plays the song of branch D's final mission for you: every note is pressed on its time (the RPCS3 patch "Auto Play Song of The D Branch Final Mission", by bucanero). In the launcher: Settings > Cheats > Final Song Auto-Play. Unset is off |
| RSX_VULKAN_DRIVER | Android (Vulkan): the custom GPU driver package to use, by the folder name under the app's `files/drivers` (the launcher's GPU Drivers page makes it). Unset: the system's Vulkan driver. From the next start |
| RSX_UPSCALE | Upscaling: the scene is drawn smaller than the Resolution and rebuilt at it from several frames, while the game's interface is drawn at the Resolution itself; at Native quality it is anti-aliasing only. dlss: NVIDIA DLSS (RTX cards); fsr3: AMD FSR (any card; a newer FSR where the driver offers one); xess: Intel XeSS (any recent card); taa: the renderer's own, softer; fsr: FSR 1.0, which works on a single frame. The first three need their library beside dod3.exe (a release has them), and the launcher offers only those it finds, DLSS only on a system with an NVIDIA card. A character or effect that moves fast can leave a faint trail. Windows, Direct3D 12; with HDR on all of them work but FSR 1.0; MSAA and FXAA are left out while one is on. On macOS the one choice is metalfx, Apple's MetalFX, which works the same way: the scene drawn smaller and rebuilt at the Resolution from several frames, with the interface at the Resolution itself (Apple silicon; not together with HDR: started with HDR on it stays off, and HDR cannot be turned on while it is on; MSAA is left out). On Windows with RSX_BACKEND=vulkan, choose DLSS (with nvngx_dlss.dll on RTX), built-in FSR 3.1 or TAA. DLSS falls back to FSR 3.1 if unavailable. With HDR, DLSS runs at Native (DLAA). On Linux, the Steam Deck and the PlayStation 5 (the Vulkan renderer) the choices are fsr3, AMD FSR 3.1 built into the game (any card; no library needed), and taa, the renderer's own; dlss and xess mean fsr3 there; fsr means off; not together with HDR, and MSAA is left out. On Android (Vulkan): fsr -- FSR 1.0, one frame, the picture smoothed -- or sgsr2 -- Snapdragon Game Super Resolution 2, which rebuilds the frame from several of them and so needs the game's own depth; it enlarges the whole frame, interface included, and a fast character can leave a faint trail. taa is the renderer's own, and fsr3 is AMD FSR 3.1, built into the port; dlss and xess mean fsr3. Neither FSR 1.0 nor SGSR2 runs together with RSX_DYNRES -- with dynamic resolution on, the upscaler is left off -- and HDR leaves upscaling off too. In the launcher: Settings > Display > Upscaling. From the next start; unset is off |
| RSX_UPSCALE_QUALITY | How much smaller the scene is drawn: native (the same size), quality (1.5 times smaller each way), balanced (1.7), performance (2), ultra (3), or a fraction from 0.25 to 1. Unset: quality; for FSR 1.0 native, where it enlarges a Resolution smaller than the window. Settings > Display > Upscaling Quality |
| RSX_UPSCALE_SHARPNESS | How much an upscaled picture is sharpened, 0 (none) to 1: FSR's own sharpening, the engine's for DLSS and XeSS, and the built-in upscaler's too (RSX_TAA_SHARPNESS still sets that one alone). Unset: 0.3, and 0.5 for the built-in one. On Android (Vulkan) a slider from 0% to 100%, over FSR 1.0 and SGSR2 alike: FSR 1.0's own RCAS, and for SGSR2 that pass over its result (its history stays unsharpened). The RCAS runs in the pass that writes the frame into the window (one full-screen pass fewer); `RSX_PRESENT_MERGE=0` keeps it separate, as before, if a device shows an artifact. Settings > Display > Upscaling Sharpness. From the next start; on Android at once |
| RSX_DYNRES | Android (Vulkan): on draws the scene smaller, and back up toward the Resolution, while the frame rate stays under the target below: a step at a time down five sizes (1, 0.85, 0.75, 0.625 and 0.5 of RSX_SCALE) when the frames are late, back up when they are early, and a step that bought nothing is undone. The picture is the whole frame at the size it was drawn; with no upscaler it is enlarged by the present's own filter, and an upscaler is not used alongside it. Unset is off |
| RSX_DYNRES_FPS | The frame rate dynamic resolution keeps to. Unset: DOD3_FPS when that is a rate (adaptive and uncapped are not one), else 60 |
| RSX_DYNRES_MIN | How far down the scene is drawn, as a fraction of RSX_SCALE (0.1 to 8; the ladder stops at the lowest of its sizes that stays above it). Unset is 0.5 |
| RSX_DLSS_PRESET | The DLSS upscaler's model: k (Transformer), m or l (Transformer 2: NVIDIA's own picks for Performance and Ultra Performance), j, or e (the older CNN, lighter on an RTX 20 or 30). Unset is NVIDIA's choice for each quality, which a driver update may change. Settings > Display > DLSS Model. From the next start |
| RSX_FRAMEGEN | fsr: frame generation by AMD FSR (any card): a generated frame is shown between each two the game draws, so the frame rate shown is twice the game's. The game's own rate is held to half the display's. It works best from 60 frames a second up; fast effects can smear in the generated frames. It runs FSR upscaling at Native quality when no upscaler is chosen. A window or borderless, not exclusive full screen; with HDR on as well. On Windows Vulkan, FSR frame generation is built in and supports Off, DLSS or FSR 3.1 upscaling. HDR forces Native quality. Disable dynamic resolution to use it. Settings > Display > Frame Generation. dlss (Direct3D 12 only): NVIDIA DLSS Frame Generation, through NVIDIA's Streamline (its files beside the game: sl.interposer.dll, sl.common.dll, sl.dlss_g.dll, sl.reflex.dll, sl.pcl.dll, nvngx_dlssg.dll): a GeForce RTX 40 or 50, Windows 10 2004 or later with hardware-accelerated GPU scheduling on (Settings > System > Display > Graphics); more than one frame between two on an RTX 50 (RSX_FRAMEGEN_MULT). Any display mode; not with HDR on (it does not take the HDR picture), and where it cannot run FSR's is used if its files are there. Reflex runs with it. From the next start; unset is off |
| RSX_FRAMEGEN_MULT | With dlss: the frames shown for each the game draws, 2 (the default) to 6, as far as the card makes them (2 on an RTX 40); auto follows the display's refresh rate (NVIDIA's dynamic mode, on a driver that has it; else the most the card makes). Settings > Display > Frame Generation Multiplier |
| RSX_REFLEX | NVIDIA Reflex (Direct3D 12, any GeForce, through Streamline's files): on lowers the time from a button press to the screen; boost also keeps the card's clocks up. While DLSS generates frames it is on at least. Settings > Display > NVIDIA Reflex. From the next start; unset is off |
| RSX_RESHADE | ReShade (Windows, Direct3D 12): unset or auto suits the game to ReShade when ReShade is loaded with it: each frame presented before the next starts, frame generation off, and the scene's depth given to ReShade's depth effects. 1 does it without ReShade, 0 never. See ReShade below |
| DOD3_PERF_OVERLAY | fps: the frame rate at the top left of the game; full: with the frame time, the longest of the last 180 frames and their graph, whose line is 16.7 ms. Settings > Graphics > Performance Overlay in-game or Settings > Display in the launcher. Changes immediately. Unset is off |
| DOD3_SHADER_WAIT | Unset: at start-up the game builds every shader it ships the list of, and saves them, before it starts, with a "Preparing shaders" bar in the middle of the window; none is then built while you play. The first start after an update or a new graphics driver takes a while, the next ones a moment. 0 starts the game at once and builds them in the background meanwhile (a small bar at the bottom left; Esc skips the rest, which are then built when first needed) |
| DOD3_SHADER_BAR | 0 leaves out the "Preparing shaders" bar. With DOD3_SHADER_WAIT = 0, Esc is then Start as ever. A start that has the shaders ready within a moment shows no bar. Unset shows it |
| DOD3_TROPHY_POPUPS | 0 leaves out the pop-up at the top right of the game as you earn a trophy. The trophies are kept either way, in gamedata/trophies, and listed on the launcher's Trophies page. In the launcher: Settings > System > Trophy Pop-ups. Unset shows them |
| DOD3_CHEAT_HEALTH | 1 keeps your health full: Zero's, or the dragon's in the sky. Enemies are hurt as usual. In the launcher: Settings > Cheats > Infinite Health. From the next start; unset is off |
| DOD3_CHEAT_INTONER | 1 fills the Intoner gauge at the first blood and keeps it full, in Intoner mode too. Settings > Cheats > Full Intoner Gauge |
| DOD3_CHEAT_ITEMS | 1: items are not used up, and upgrading a weapon at the shop keeps its materials (the gold is still paid). Settings > Cheats > Infinite Items |
| DOD3_CHEAT_TIME | 1: a mission's time limit does not count down. Settings > Cheats > Frozen Time Limits |
| DOD3_PROMPTS | The buttons the game shows: unset follows the controller you hold; or ps3, ps4, ps5, xbox, switch, keyboard |
| DOD3_MOUSE_SENS | How far the mouse turns the camera; 1 is the default. DOD3_MOUSE = 0 turns the mouse off; DOD3_MENU_MOUSE = 0 keeps it on the camera but out of the menus; DOD3_MENU_CURSOR = 0 shows the system's arrow in the menus in place of the port's pointer |
| DOD3_KEYBOARD | 0 turns the keys of the table below and the mouse camera off; 1 turns them on where they are off by themselves: a Steam Deck started outside Steam (see Installing) |
| DOD3_FREECAM, DOD3_PHOTOMODE | 0 leaves out the free camera (F5) or the photo mode (F6); their keys and other settings are listed in the file (see Free camera) |
| KEY_CROSS, KEY_MOVE_UP, ... | The keys for each pad button and stick direction, KEY_INTONER (L3 and R3 at once), and KEY_MENU_CONFIRM and KEY_MENU_BACK (Cross and Circle in a menu); the file lists them all |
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
- Linux, the Steam Deck and the PlayStation 5 (the Vulkan renderer): where
  the system gives the game an HDR output (the driver offers an scRGB or
  HDR10 swap chain: a Linux desktop or gamescope with HDR on, say); not yet
  tried on a Steam Deck OLED or a PlayStation 5. Where it is not offered the
  picture stays SDR and dod3.log says what the display offers instead
  (`[rsx engine/vulkan] HDR:` lines).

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
so ReShade's setup suggests its DirectX option. A Vulkan run, including a
normal start whose `dod3.ini` says vulkan, loads Windows' own `dxgi.dll`
before the launcher opens its window and leaves the file beside the game
unloaded: the AMD driver calls whichever `dxgi.dll` the process already
has, and ReShade's DirectX proxy closed the game with an access violation
(issue #44). When that proxy is already loaded, the run uses Direct3D 12
instead. The game's ReShade mode
below is for Direct3D 12 only. ReShade's Vulkan layer itself works with the
game (tried on an NVIDIA card), and its depth effects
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
  name and grade (a platinum follows the trophy that completes it), on
  every platform; Settings > System > Trophy Pop-ups in the launcher turns
  them off.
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
whatever the frame rate. The game itself slows its left and right turn as
the frame rate rises (a quarter of the speed at 120 frames a second) and,
at high frame rates, makes slow up and down turns uneven;
DOD3_CAMERA_SPEED = original in dod3.ini gives that back. The game's own
Controller Settings (camera sensitivity, inverted axes, the chase camera)
work as before.

### Remapping a controller on desktop

Open **Settings > Controls** in the launcher. Choose the controller type
the game sees. Steam Input may present a PlayStation pad as Xbox.
Select a button on the diagram, release it, then press the physical button
you want to use. The two assignments swap. The smaller second line shows
the replacement. Press Esc or right-click to cancel. **Reset Controller**
resets just the selected type.

Each layout is saved in dod3.ini. Sticks still move normally and the
launcher and photo panel keep their usual buttons. The game's own menus
use the new bindings. Leave Button Prompts on Auto to follow your pad.

### Keyboard and mouse

In play the mouse turns the camera and the keys are the pad's buttons; in
the menus the mouse points. Both work with or without a controller plugged
in: use either at any moment, and the prompts on screen follow the one you
touched last.

| Key | Button | In play |
|---|---|---|
| W A S D | Left stick | Move |
| Mouse | Right stick | Camera |
| Left mouse button, Z | Square | Attack |
| Right mouse button, T | Triangle | Strong attack |
| Space | Cross | Jump |
| E, Backspace | Circle | Guard |
| Shift | R1 | Evade |
| Q, middle mouse button | L1 | Lock on |
| Mouse wheel | Right stick left and right | Switch target |
| R, F | L2, R2 | Weapon menus |
| V | L3 and R3 together | Intoner Mode |
| C | L3 | Zoom the mini-map |
| X | R3 | The arrow to your next goal |
| Arrow keys, 1 2 3 4 | D-pad | Menus; items |
| Esc, Enter | Start | Pause; skip a cutscene |
| Tab | Select | The select menu |

In the game's menus (the title menu, the book, the Select menu, the
preparations and shops, the Settings pages, the Library and the questions
they ask):

| Key or button | In a menu |
|---|---|
| Mouse | Point at an entry to choose it |
| Left mouse button | Take the entry you point at |
| Right mouse button | Back |
| Mouse wheel | Up and down a list |
| Enter, Space | Take the chosen entry |
| Esc, E, Backspace | Back |
| Arrow keys, W A S D | Move through the entries |
| Z, T | Square, Triangle (the book's Story Flow, for one) |

Pointing at an entry chooses it, straight away in most menus (in a few
lists, the book's among them, the cursor hides for a moment while it gets
there); a click on an entry that is not chosen yet takes it once it is,
and a click beside the entries does nothing. The Graphics and System pages
are lists as on a PC: any row on screen is chosen by pointing at it, the
wheel scrolls the page a row a notch and the row under the pointer is then
the chosen one, and a click on the arrow either side of the chosen row's
value changes it. In the pause menu (Esc in a mission) click Zero or Items
to open that page and the arrow at the top or bottom to come back; on the
Items page click the item either side to bring it to the middle and the one
in the middle to use it, or turn the wheel to go through them; on Zero's
Combo List the arrows either side of the weapon's name, or the wheel, change
the weapon. A right click closes the pause menu, as Back does. On a screen
without the game's cursor (a result screen, the title's Press Start, the
story chart) a left click is Cross, a right click Circle and the wheel up
and down. The pointer -- the port's own, an ivory blade with a crimson
stone, as big as the window is tall (32 pixels at 1080p, 64 at 4K) --
shows in a menu once the mouse moves and hides again at the first key or
pad button; in play it is hidden and the mouse is the camera's (on a Mac
the pointer is the system's). While a menu is on screen its
prompts show Enter and Esc for Cross and Circle (the controller settings
page keeps the keys of play, since it lists what the buttons do there).
DOD3_MENU_MOUSE = 0 in dod3.ini leaves the menus to the keys.

Every key can be changed in the launcher (Settings > Controls) or in
dod3.ini, which lists them, and the prompts show the keys you chose: a tip
that says "press L3 and R3" names the one key for Intoner Mode (KEY_INTONER),
and one for L3 or R3 alone the key that presses that one alone. Settings >
System Settings > Mouse Sensitivity sets how far the mouse turns the
camera; the game's own camera settings apply to the mouse as they do to
the stick. Escape pauses, so it no longer closes the game: Quit Game
on the title menu or on the Select menu does, or Alt+F4 (Cmd+Q on a Mac).

On the dragon in the sky, the mouse moves the aiming cursor (the red ring
of the lock-on) and the cursor stays where you leave it; moving the mouse
past the edge of the screen turns the view. Hold the left mouse button and
sweep the cursor over enemies to lock on to them, then let go to fire at
all of them. W A S D move the cursor too, as the stick does on a pad.

While you play the cursor is hidden and the mouse is the game's; in a menu
it is the pointer, and it can leave the window; switch to another
application (Alt+Tab, Cmd+Tab on a Mac) and it is yours again. On a Mac
the keys are places on the keyboard, the same on every layout; Alt is the
Option key, and CapsLock cannot be used. On Linux too the keys are places
on the keyboard, whatever the layout.

### Free camera

Press F5 in play or in a cutscene to fly the camera anywhere, for a
picture or a look around; F5 again gives the view back to the game. While
it flies, W A S D move it, E and Q take it up and down, the mouse turns it
and the wheel sets its speed; F8 holds the world still. Nothing you press
reaches the game meanwhile. The pad flies it too (sticks, R2 and L2 for up
and down). To switch it on and off from the pad, hold Select and press
Start; on a computer set DOD3_FREECAM_PAD = 1 in dod3.ini first (the
Switch, the PlayStation 5 and Android have it on). All its keys and
settings are in dod3.ini and in docs/FREECAM.md (in the project's
repository).

F6 is the photo mode: the same camera with a panel for the look of the
picture (depth of field, bloom, colour, presets), Zero's pose and face,
framing guides and a logo of your own. Tab shows and hides the panel; F6
again puts everything back. It can also be started from the Select menu
(Photo Mode). On a controller, hold **Select** and press **Triangle** to
exit, even with the panel hidden. With pad shortcuts enabled, you can also
enter Photo Mode. Press **Select** and keep it held while you press
**Triangle** within 200 ms.
If the Select menu opens, choose **Photo Mode** there. Triangle alone shows or
hides the panel. Use the D-pad, Cross and Circle to work the panel and
L1 and R1 to change tabs.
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

Use Add Files or Add Folder on the launcher's Mods page. You can add PS3
packages (.pkg) and .zip archives of game assets directly. Unpack archives
that contain packages first. The launcher keeps backups of update files
that a mod replaces.

**Moving a translation out of the Russian Translation card**

Older versions sometimes listed Ukrainian or Turkish packages under
**Russian Translation**. Before using **Remove**, make sure you still have
the packages you want to keep. **Remove deletes every installed part on
the card**, including genuine Russian DLC. Add the misidentified packages
again and reinstall any Russian parts you still want.

- For Marengen's Ukrainian translation, use **Add Files** to select
  `Drakengard3_UKR_*_Base.pkg` and, if you have the DLC, `Drakengard3_UKR_*_DLC.pkg`.
  The base package includes the title screen and menus. You can select
  **Українська** for the launcher independently of the game translation.
- Brazilian Portuguese translation by Arekushi and Yokoverso PT-BR: use **Add Files**
  to select the base game translation ZIP. Keep PT-BR or Yokoverso in the filename
  so the installer can identify it. The launcher includes Brazilian Portuguese
  independently of the game translation.
- Turkish translation by AshesBeneath: unpack the outer DOD3-TR.zip,
  then add DOD3-TR-BASE.zip and DOD3-TR-DLC.zip separately. For .pkg
  versions, keep a separate TR or Turkish token in each filename.
  The launcher language can be set to Türkçe without
  installing a game translation.

- Russian translation: add the main game, menu and DLC packages or asset
  ZIPs you have. The launcher groups recognized parts as RU-GAME, RU-DATA
  and RU-DLC. The in-game Settings pages use the translation's Cyrillic
  font while the mod is active.

- The Spanish translation by Traducciones Vacuno (TraduSquare, v1.1, for
  the US release BLUS31197): from its downloads, the
  Drakengard_ES_BLUS31197_V2.pkg and Drakengard_ES_BLUS31197DATA_V3.pkg
  packages and MOVIES.zip (the US game's download), and if you have the
  DLC, Drakengard_DLC_ES_BLUS31197_NPUB31251_V2.pkg and, with the Japanese
  Voice Pack, Drakengard_ES_DLC_Voices_BLUS31197_NPUB31251_V2.pkg. Add
  them as they are, the movies' .zip too; do not copy anything into the
  game's folders by hand. The port's own Settings pages are there with it,
  in Spanish too (Gráficos de PC, Ajustes del sistema, and the rows on
  Ajustes visuales); switched off, the game and the pages are in English
  again.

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
and System Settings pages and the rows on Visual Settings, Quit Game
on the title and Select menus, Photo Mode on the Select menu, Change
Outfits/Music without Purchase
Content, and what works through them (the wider field of view, the free
camera and the photo mode, the Aspect Ratio setting's wider view, the
mouse on the camera and in the menus, skipping the intro). The
mod's own changes stay. Where the mod has changed one of the parts an
addition needs, that addition is left out, and dod3.log says which (the
lines that start with "[menu]"). A package that is too different is played
as it is. If the Settings pages of this version cannot go in but the mod's
package has those of an earlier one, those show the settings as 0.7.3 did
(Graphics Settings, System Settings, Advanced Graphics and Picture
Settings), and System Settings there has a row Quit Game.

To play without a mod for a while -- the game in English again, say --
turn the switch on its card in the launcher's Mods page to Off: its files
are set aside and the update's own put back, at once, and the game starts
without it. Adding or replacing a package while a translation is off keeps
the translation off. Turning the switch on restores all its installed parts.
The DLC Undub has no switch:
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
dod3). Back that folder up to keep your progress. On Android and the
PlayStation 5, see their sections above.

On Windows the launcher looks for a newer release on GitHub each time it
opens (Settings > System > Check for Updates turns that off). When there is
one, "Update to ..." shows at the bottom: it opens the release's notes, and
Install Update downloads it, checks it against the SHA-256 GitHub lists for
it, puts its files in place of the old ones and starts the new version. Your
game, gamedata and dod3.ini are left as they are; if a file cannot be
replaced (another program has it open), every file is put back as it was.

On a Mac it works the same way from the first release after 0.8.0: Install
Update replaces the app itself (the game, your saves and settings are in
Application Support and are not touched), keeping the app's name and place,
and opens the new one. The app has to be somewhere it can be replaced: in
Applications or another folder of yours (an app opened straight from where
it was unzipped in Downloads runs from a temporary copy; the launcher then
says to move it first).

On Linux too, from the same release: Install Update downloads the new
.tar.gz, checks it, puts its files in place of the old ones in dod3's folder
(game, gamedata and dod3.ini stay as they are) and starts the new dod3. It
uses the system's libcurl, which the desktop distributions and SteamOS have
(without it the launcher says GitHub could not be reached). It is offered
only in a release's own folder that you can write to: not in a build folder,
nor in one a package manager looks after.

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
  Linux next to dod3, or printed to the terminal when started from one; on
  Android and the PlayStation 5, see their sections above). Please include
  it when you report a problem, with your GPU and CPU (or your device).
- The setup refuses a file it cannot use and says why: an encrypted disc
  image, another region or version, a package for another game, a damaged
  package (its checksum fails), a copy of the game with files missing.
  `dod3.exe --check <file>` shows the same.
- When the game itself shows a message, as the console's system would (a
  disc read error, say, which stops the game), it is drawn over the game
  with Direct3D 12 and on macOS, and shown in a message box with Vulkan
  (Windows, Linux, Android). On the PlayStation 5 it is not shown yet. Everywhere
  dod3.log has it, in a line that begins with [msgdialog]. A disc read
  error means a file of the game could not be read: run the setup again
  with a whole copy of the game.
- "The game's executable could not be loaded": run dod3.exe --setup and add
  the update package again.


## Known issues

- Tested on few machines so far (Windows: i9-13900K with an RTX 4090;
  macOS: M1 Pro; Linux: a Steam Deck, in Desktop Mode; Android: the Android
  Emulator, its on-screen controls on one phone; PlayStation 5: one console,
  firmware 13.60). Reports from other hardware are welcome.
- Windows supports DLSS upscaling and FSR frame generation with both
  Direct3D 12 and Vulkan. XeSS, DLSS frame generation and Reflex require
  Direct3D 12. macOS uses MetalFX. Vulkan includes FSR 3.1 and the
  built-in upscaler. The photo mode,
  trophy pop-ups, the performance overlay and the game's own messages (a
  disc read error, say) work on every platform.
- Android, on-screen controls only: the game's button prompts show keyboard
  keys ("Space", "E") instead of PlayStation buttons, the drawer and its
  Controls page are in English only, and in the photo mode its panel
  covers the right-hand buttons (they still work; Triangle hides the panel).
- PlayStation 5: the in-game layer (trophy pop-ups, the frame-rate
  read-out) and the photo mode have not been tried on a console yet;
  `DOD3_VULKAN_LAYER = 0` in dod3.ini leaves the layer out.
- DLSS at Native quality: shadows flickering was reported (issue #51) and
  has not been seen here yet. If you see it, say on the issue where, with
  your settings and dod3.log.
- In HDR the brighter highlights come from the next start after HDR is
  switched on in the game.
- ReShade installed for DirectX (`dxgi.dll` beside the game) stays unloaded
  on a Vulkan run. `dod3.ini`'s vulkan is applied before the launcher's
  window, so a normal start stays on Vulkan. The AMD driver calls the
  process's `dxgi.dll`, and that proxy closed the game with an access
  violation (issue #44). When the proxy is already loaded, the run uses
  Direct3D 12. Use Direct3D 12 with ReShade, or ReShade's Vulkan option for
  Vulkan (see ReShade).
- At an aspect ratio other than 16:9 (21:9, 32:9, 16:10) the HUD keeps its
  16:9 layout in the middle of the screen, and some of it can still be out
  of place: the pause screen's frosted background stays 16:9, and not every
  menu and effect has been checked at those shapes.
