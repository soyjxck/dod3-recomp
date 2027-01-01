<div align="center">

<img src=".github/project-header.svg" width="100%" alt="Drakengard 3 — Static Recompilation">

**A native port of the PlayStation 3 game Drakengard 3.**

<a href="https://recomplauncher.com/game/dod3-recomp"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></a>
<a href="https://quiverlauncher.com/apps/drakengard-3-drakengard-3-recompiled"><img alt="Get it on Quiver Launcher" src=".github/buttons/quiver-launcher.svg" height="48"></a>

[![Latest version](https://img.shields.io/github/v/release/soyjxck/dod3-recomp?include_prereleases&sort=date&label=version&color=3875bf&labelColor=282C34)](https://github.com/soyjxck/dod3-recomp/releases)
[![Total release asset downloads](https://img.shields.io/github/downloads/soyjxck/dod3-recomp/total?label=downloads&color=2278c4&labelColor=282C34)](https://github.com/soyjxck/dod3-recomp/releases)
[![GitHub stars](https://img.shields.io/github/stars/soyjxck/dod3-recomp?style=flat&label=stars&color=e7ac3b&labelColor=282C34)](https://github.com/soyjxck/dod3-recomp/stargazers)
[![Open issues](https://img.shields.io/github/issues/soyjxck/dod3-recomp?label=issues&color=8658bb&labelColor=282C34)](https://github.com/soyjxck/dod3-recomp/issues)
[![source license MIT](https://img.shields.io/badge/source%20license-MIT-298168?labelColor=282C34)](LICENSE)
[![Last commit](https://img.shields.io/github/last-commit/soyjxck/dod3-recomp?label=last%20commit&labelColor=282C34)](https://github.com/soyjxck/dod3-recomp/commits/main)

![Windows x64](https://img.shields.io/badge/Windows-x64-0078D6)
![Linux x64](https://img.shields.io/badge/Linux-x64-FCC624?logo=linux&logoColor=black)
![macOS arm64](https://img.shields.io/badge/macOS-arm64-000000?logo=apple&logoColor=white)
![Android arm64](https://img.shields.io/badge/Android-arm64%20%28experimental%29-3DDC84?logo=android&logoColor=white)
![PS5](https://img.shields.io/badge/PS5-homebrew%20%28experimental%29-00439C)

![Direct3D 12](https://img.shields.io/badge/Direct3D-12-5E5E5E)
![Vulkan](https://img.shields.io/badge/Vulkan-AC162C?logo=vulkan&logoColor=white)
![Metal](https://img.shields.io/badge/Metal-147EFB)

<!-- platform-downloads -->
<p align="center">
  <strong>Downloads</strong> &nbsp; <a href="https://github.com/soyjxck/dod3-recomp/releases/tag/v0.8.12-alpha">v0.8.12-alpha</a> &nbsp; · &nbsp; <a href="https://github.com/soyjxck/dod3-recomp/releases">All releases</a>
</p>

<p align="center">
  <a href="https://github.com/soyjxck/dod3-recomp/releases/download/v0.8.12-alpha/dod3-recomp-v0.8.12-alpha-win64.zip"><img src=".github/buttons/download.svg" height="42" alt="Download for Windows x64 (AVX2)"></a>
  &nbsp;
  <a href="https://github.com/soyjxck/dod3-recomp/releases/download/v0.8.12-alpha/dod3-recomp-v0.8.12-alpha-linux-x86_64.tar.gz"><img src=".github/buttons/download-linux.svg" height="42" alt="Download for Linux x86-64 and Steam Deck (AVX2)"></a>
  &nbsp;
  <a href="https://github.com/soyjxck/dod3-recomp/releases/download/v0.8.12-alpha/dod3-recomp-v0.8.12-alpha-macos-arm64.zip"><img src=".github/buttons/download-macos.svg" height="42" alt="Download for macOS on Apple silicon"></a>
  &nbsp;
  <a href="https://github.com/soyjxck/dod3-recomp/releases/download/v0.8.12-alpha/dod3-recomp-v0.8.12-alpha-android-arm64.apk"><img src=".github/buttons/download-android.svg" height="42" alt="Download for Android ARM64 (experimental)"></a>
  &nbsp;
  <a href="https://github.com/soyjxck/dod3-recomp/releases/download/v0.8.12-alpha/dod3-recomp-v0.8.12-alpha-ps5.zip"><img src=".github/buttons/download-ps5.svg" height="42" alt="Download for PS5 homebrew (experimental)"></a>
</p>

<p align="center">
  <a href="https://github.com/soyjxck/dod3-recomp/releases/download/v0.8.12-alpha/dod3-recomp-v0.8.12-alpha-win64-NoAVX2.zip"><img src=".github/buttons/download-windows-noavx2.svg" height="38" alt="Download for Windows x64 without AVX2"></a>
  &nbsp;
  <a href="https://github.com/soyjxck/dod3-recomp/releases/download/v0.8.12-alpha/dod3-recomp-v0.8.12-alpha-linux-x86_64-NoAVX2.tar.gz"><img src=".github/buttons/download-linux-noavx2.svg" height="38" alt="Download for Linux x86-64 without AVX2"></a>
</p>
<!-- /platform-downloads -->

<p align="center">
  <a href="https://ko-fi.com/soyjack"><img src=".github/buttons/kofi.svg" height="42" alt="Support on Ko-fi"></a>
  &nbsp;
  <a href="https://buymeacoffee.com/soyjack"><img src=".github/buttons/coffee.svg" height="42" alt="Buy Me a Coffee"></a>
</p>

[Installing](#installing) · [Playing guide](docs/PLAYING.md)

[Report an issue](https://github.com/soyjxck/dod3-recomp/issues) · [Build from source](#building) · [Technical notes](docs/TECHNICAL.md)

</div>

## Contents

- [About](#about)
- [Installing](#installing)
- [Building](#building)
- [Status](#status)
- [How it fits together](#how-it-fits-together)
- [Legal](#legal)
- [Credits](#credits)

## About

A native port of **Drakengard 3** (Drag-On Dragoon 3, PlayStation 3,
BLUS31197) for Windows, macOS and Linux, with an experimental Android version
and an experimental PlayStation 5 homebrew version, made by static
recompilation of the game's code on the
[ps3recomp](https://github.com/sp00nznet/ps3recomp) toolkit.

The game's PowerPC and SPU code is translated to C++ ahead of time and built
into a normal executable. No PS3 emulator and no firmware is needed to play,
and the game's code is not recompiled as it runs. The console around that
code is not there, though, and what stands in for it works as the high-level
side of an emulator does:

- **The system.** The PS3's libraries and kernel calls (threads, files,
  SPURS, sound, pads, trophies) are ps3recomp's own implementations and the
  port's. None of the firmware's code is in a build, or needed to make one.
  (The releases up to 0.6.0 held a few SPURS queue routines of the
  firmware's, translated like the game's code, and the Windows ones its MP3
  decoder too, for a mode that compares it with the port's own. Later
  releases hold neither.)
- **The graphics.** The game still writes command lists for the PS3's
  graphics chip, the RSX. They are read every frame and drawn with
  Direct3D 12, Metal or Vulkan, and the game's shader programs are
  translated and compiled when they are first met (the Windows release
  brings them compiled).
- **A net under the SPU code.** SPU code that has no translation goes
  through a small interpreter in the runtime. Up to 0.6.0 one function of
  the physics code did, about fifteen times a second in a battle: the
  translator had missed it. It is translated since, and no test run reaches
  the interpreter now.
- **Native bodies.** Hundreds of the game's busiest functions also have
  hand-written C++ versions that do exactly what the translated code does,
  only faster: the [dod3-decomp](https://github.com/soyjxck/dod3-decomp)
  repository (MIT), the `decomp/` submodule. Each was checked against the
  translated code call by call while the game ran. The releases are built
  with them on every platform since 0.7.3: on a Steam Deck the chapter 1
  battle runs at about 114 frames a second uncapped, against about 72
  without them.

[docs/TECHNICAL.md](docs/TECHNICAL.md) has how each part works.

![The start of the game, running natively on Windows](docs/images/opening.jpg)

**None of the game's data is in this repository or in a release:** no
textures, models, sound, text or movies. You need your own copy of
Drakengard 3: the US disc or the US PSN release, the game's 1.01 update, and
whatever DLC you own. The installer takes them from there. What a release
does carry of the game is its program code, as the translation described
above, and its shaders, translated and compiled (`shaders/dxbc`, which is in
the repository too).

## Installing

Each [release](https://github.com/soyjxck/dod3-recomp/releases) has a
download for each system:

| System | Download |
|---|---|
| Windows 10 or 11, 64-bit, with a Direct3D 12 GPU | `dod3-recomp-<version>-win64.zip` |
| macOS 13 or newer, Apple silicon | `dod3-recomp-<version>-macos-arm64.zip` |
| Linux on x86-64, the Steam Deck included (glibc 2.38 or newer, a Vulkan 1.3 driver: Mesa's RADV or ANV, or NVIDIA's) | `dod3-recomp-<version>-linux-x86_64.tar.gz` |
| Android 12 or newer, arm64, Vulkan 1.3 (experimental) | `dod3-recomp-<version>-android-arm64.apk` |
| A PlayStation 5 that runs homebrew (experimental) | `dod3-recomp-<version>-ps5.zip` |

The Windows and Linux downloads need a CPU with AVX2 (Intel Haswell from
2013, AMD Zen or Excavator, or newer). For an older CPU (Intel Core 1st to
3rd generation, Intel Pentium and Celeron without AVX, AMD FX) take
`...-win64-NoAVX2.zip` or `...-linux-x86_64-NoAVX2.tar.gz` instead. It is
slower (see [PLAYING](docs/PLAYING.md#what-you-need)). If you are not sure,
take the normal download: on a CPU without AVX2 it says so and points to the
other one.

What you need besides:

- Your copy of the game, US release, as either:
  - the disc (BLUS31197), dumped to a folder or a **decrypted** `.iso`
    ([PS3 Disc Dumper](https://github.com/13xforever/ps3-disc-dumper) writes
    one; an image from an ordinary disc tool is still encrypted and is
    refused), or
  - the PSN release (NPUB31251): the game's package as a PlayStation 3
    downloads it (`UP0082-NPUB31251_00-DOD3MAINGAME0000`, 15.6 GB). No
    licence files are needed.

  The copy has to be whole: the setup checks every file against the game's
  own file list and refuses a copy with files missing. Other regions, the
  European PSN release among them, are refused.
- The 1.01 update, as the package a PlayStation 3 downloads:
  `UP0082-BLUS31197_00-DOD3PATCH0000000-A0101-V0101-PE.pkg`. This is the
  disc release's update; the PSN release takes it too.
- Optionally, the DLC packages you own (`UP0082-NPUB31251_00-...`). No
  licence files are needed.
- Optionally, mods: the Spanish fan translation, the DLC Undub (Japanese
  voices for the DLC chapters), or any other mod that comes as a PS3
  package for the US release, which the launcher installs on its Mods page;
  see [docs/PLAYING.md](docs/PLAYING.md#mods).
- About 16 GB of free space for the game, 10 GB more for the Japanese voice
  pack and about 3 GB for the Spanish translation.

**Adding DLC later on desktop**

Open **DLC** in the launcher, choose **Add DLC Packages...**, select the
`.pkg` files you own and press **Install**. You can leave the game and
update in place. If the launcher is turned off, see
[how to open it again](docs/PLAYING.md#the-launcher).

### Windows

1. Unzip the download anywhere (not inside Program Files).
2. Run `dod3.exe`. SmartScreen may warn the first time, as the program is not
   signed: "More info", then "Run anyway".
3. In the setup that opens, add your files (the disc image or folder, or the
   PSN game package; the update package; any DLC packages) with Add Files /
   Add Folder, in any order, then Install. (Or press Find My Files
   Automatically and copy them into the `install` folder it shows beside
   `dod3.exe`.) The game's files are copied into the `game` folder next to
   `dod3.exe` (a few minutes).
4. Play. From then on `dod3.exe` opens the launcher: Play, and the game's
   mods, DLC, settings and trophies. The launcher also offers a newer
   release when there is one.

### macOS

1. Unzip the download and move "Drakengard 3 Recompiled.app" to
   Applications.
2. The app is not notarised, so macOS refuses it the first time. On macOS 15
   and later: open it once, then allow it in System Settings > Privacy &
   Security ("Open Anyway"). On macOS 13 and 14: Control-click the app,
   choose Open, then Open again.
3. The setup opens as on Windows. The game's files go into
   `~/Library/Application Support/Drakengard 3 Recompiled`. From 0.8.1 the
   launcher offers a newer release too, and replaces the app in place.

### Linux and Steam Deck (experimental)

1. Unpack the download anywhere you can write to.
2. Run `dod3` in the folder. The setup opens as on Windows, and the game's
   files are copied into the `game` folder beside it. Add Files uses the
   desktop's picker (kdialog or zenity); without either,
   `./dod3 --install <files...>` in a terminal does the same.
3. On a Steam Deck: install from Desktop Mode, then add `dod3` to Steam as a
   non-Steam game to play it in Game Mode. `dod3.log` beside it says what
   happened if it does not start. From 0.8.1 the launcher offers a newer
   release too.

### Android (experimental)

So far the Android version has been tested in the Android Emulator, and its
on-screen controls on one phone. A controller plays it, or the on-screen
controls ([docs/ANDROID.md](docs/ANDROID.md#on-screen-controls)).

1. Install the `.apk` on the device (Android asks once to allow apps from
   your browser or Files app).
2. Copy your files into a folder of their own on the device, such as
   `Download/Drakengard 3`.
3. Open the app. Its setup asks for the files: Look in Another Folder,
   choose that folder, then Install. The game is installed into the app's
   own storage, so your copy and the installed game have to fit at once.

For [updates](docs/ANDROID.md#updating-the-app), use the offer at the bottom
of the launcher or install the new APK over the existing app.

### PlayStation 5 (homebrew, experimental)

For a console that runs homebrew titles from `/data/homebrew`. The download
holds the folder `PPSA93100`, the port without the game. Everything goes
into `/data/homebrew/PPSA93100` on the console: the port, your game, your
settings and saves.

- The quick way: install the game on a computer with the Windows, macOS or
  Linux download, press **Prepare for PS5** in its setup to make a
  `PPSA93100` folder with the port and your game in it, and copy that folder
  to `/data/homebrew/` on the console (with an FTP program, or with a USB
  drive and a file manager on the console).
- On the console alone: copy the download's `PPSA93100` folder to
  `/data/homebrew/`, put your files into `/data/homebrew/PPSA93100/install`
  and start the title: its setup installs the game from there. The console
  writes slowly, so this can take hours.

[docs/PLAYING.md](docs/PLAYING.md) has each of these step by step
([Android](docs/PLAYING.md#android-experimental),
[PlayStation 5](docs/PLAYING.md#playstation-5-homebrew)), and updating, the
saves and the logs on each system.

Settings (resolution, display mode, frame-rate cap, upscaling,
anti-aliasing, field of view, draw distance, the language (English or the
game's own French text), skipping the intro, the keyboard's keys) are in the
launcher's Settings, in the game's own Settings menu (Graphics, System
Settings, and HDR and blood on Visual Settings), or in `dod3.ini`.
[docs/PLAYING.md](docs/PLAYING.md) has the controls, the saves, the Japanese
voices, and what to do if something goes wrong.

[RecompLauncher](https://recomplauncher.com) and
[Quiver Launcher](https://quiverlauncher.com) can install, update and start
the game too: a release carries `recomplauncher.json` for them
([docs/PLAYING.md](docs/PLAYING.md#recomplauncher-and-quiver-launcher)).

## Building

The port is built in three steps: the game's PPU code is lifted to C++, its
SPU programs are lifted, and the whole is compiled with CMake. Lifting needs
the game's executable, so you need your own copy of the game first.

1. **Toolchain.** Windows: Visual Studio 2022 or newer (the Build Tools are
   enough, with "Desktop development with C++" and the Windows SDK), LLVM
   with clang-cl, CMake 3.20 or later, Ninja, Python 3.11 or later, Git for
   Windows, and vcpkg (`VCPKG_ROOT`, or `C:\vcpkg`; the build takes zlib
   and SDL3 from it as `vcpkg.json` pins them). macOS: Xcode's command-line tools and,
   from Homebrew, `cmake ninja python zlib sdl3 glslang spirv-cross`.
   Linux: Clang, CMake, Ninja, Python and the SDL3, zlib, Vulkan and glslang
   development files (Ubuntu 24.04 package names, and the Steam Deck's
   distrobox, in [docs/BUILDING.md](docs/BUILDING.md#prerequisites)).

2. **The sources**, with the two submodules: the toolkit (`ps3recomp/`) and
   the native bodies (`decomp/`).

   ```sh
   git clone --recurse-submodules https://github.com/soyjxck/dod3-recomp
   cd dod3-recomp
   python3 -m venv .venv                    # py -3 -m venv .venv on Windows
   .venv/bin/pip install -r ps3recomp/tools/requirements.txt -r tools/requirements.txt
   ```

3. **The game's files.** Any built `dod3` (a release's, or one from another
   machine) installs the game into the repository root, which decrypts the
   update's executable to `elf/EBOOT_101.ELF` and lays out `game/disc`:

   ```sh
   DOD3_INSTALL_BASE=. path/to/dod3 --install <disc .iso or folder> <update .pkg> [DLC .pkg ...]
   ```

4. **Lift the PPU code** (a few minutes; about 600 MB of C++ in
   `recompiled_101/`):

   ```sh
   .venv/bin/python ps3recomp/tools/ppu_loader.py elf/EBOOT_101.ELF -o out/v101/
   .venv/bin/python ps3recomp/tools/ppu_lifter.py elf/EBOOT_101.ELF \
       --functions out/v101/EBOOT_101.functions.json \
       --hle-stubs out/v101/EBOOT_101.imports.json \
       --code-end 0x157fc00 \
       --nonvolatile-locals \
       --hook 0x000C1E50 --hook 0x00EE7728 --hook 0x00272E58 \
       -o recompiled_101/
   ```

5. **Lift the SPU programs** into `spu/`, with the native fast paths hooked
   in and the physics tasks compiled a second time by whole functions:

   ```sh
   tools/lift_spu.sh
   ```

6. **Compile.** Windows, from a plain command prompt (the script finds
   Visual Studio, LLVM, CMake and vcpkg):

   ```bat
   tools\build_win.bat
   ```

   macOS:

   ```sh
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build build
   ```

   Linux:

   ```sh
   CC=clang CXX=clang++ cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build build-linux -j4
   ```

   A clean build takes about 15 minutes, nearly all of it the lifted code.
   These builds run the lifted code everywhere. The releases are built with
   the native bodies as well: `-DDOD3_DECOMP=ON`, in a build folder of its
   own ([docs/BUILDING.md](docs/BUILDING.md#native-bodies-the-decomp)).

7. **Run** the game installed in the repository root:

   ```sh
   DOD3_INSTALL_BASE=. build/dod3
   ```

[docs/BUILDING.md](docs/BUILDING.md) has the CMake options, the native
bodies, the NoAVX2 build, the developer run form, packaging a release and
regenerating the committed tables;
[docs/ANDROID.md](docs/ANDROID.md) the Android build;
[docs/TECHNICAL.md](docs/TECHNICAL.md) how the port works;
[docs/DEBUGGING.md](docs/DEBUGGING.md) the switches, profiling and the
regression tests; [CONTRIBUTING.md](CONTRIBUTING.md) the layout of the tree
and the conventions; [docs/TRANSLATING.md](docs/TRANSLATING.md) how to
translate the launcher, the setup and the port's in-game pages into another
language;
[docs/FREECAM.md](docs/FREECAM.md) and [docs/PHOTOMODE.md](docs/PHOTOMODE.md)
the free camera and the photo mode; [docs/CONSOLES.md](docs/CONSOLES.md) the
console builds (the PlayStation 5 title), which are work in progress.

## Status

| | |
|---|---|
| Windows 10/11, Direct3D 12 | Playable. 60 fps at 4K on an RTX 4090 / i9-13900K (chapter 1 through the heavy destruction scene, open areas, the village); 120 fps holds at lower resolutions |
| Windows, Vulkan | Experimental (`RSX_BACKEND = vulkan`) |
| Linux, Vulkan | Experimental. Tested on a Steam Deck (SteamOS, Desktop Mode): the chapter 1 battle at about 114 fps uncapped (about 72 without the native bodies); Gaming Mode not yet tried |
| macOS 13+, Apple silicon, Metal | Playable. 60 fps at 1080p in battle on an M1 Pro |
| Android, arm64, Vulkan | Experimental. Run on a phone (Snapdragon 8 Elite, Adreno 830, Android 16): the prologue battle at 140 fps at 1280x720 and 26 fps at 5120x2880, Adreno Turbo on ([ANDROID.md](docs/ANDROID.md#performance)); in the Android Emulator (on an M1 Pro) about 24 fps. A controller or the on-screen controls |
| PlayStation 5 (homebrew), Vulkan | Experimental. Run on a console with firmware 13.60: about 60 fps at 1080p, fewer at 4K, where the console's graphics chip is the limit |
| Game version | The 1.01 update (required) |
| DLC | All 20 packs, including the Japanese voice pack |

What the port adds over the original: any internal resolution (supersampling
included), windowed, borderless or full-screen display, wider screens (16:10,
21:9, 32:9), a frame-rate cap anywhere from 30 to 360 (60 and 120 tested
most) or one that follows the scene, with the frames shown at even
intervals, a Quality Preset and settings below the original for weaker
machines, FXAA or MSAA, upscaling (DLSS, FSR, XeSS, the renderer's own, FSR
1.0) and frame generation by FSR, or by DLSS with NVIDIA Reflex on a GeForce
RTX 40 or 50 (Windows, Direct3D 12), ReShade with the scene's depth for its
effects (Windows; on Direct3D 12 the game gives ReShade the depth by itself),
anisotropic filtering, a wider field of view, sharper shadows, a longer draw
distance for scenery and for trees, HDR (Windows and macOS: the light the
game clips at white goes up to your display's peak), a depth of field and
bloom drawn smoothly at high resolutions, depth of field and the blood on
the screen each on or off, skipping the intro logos and movie, pausing or
muting when the window is in the background, keyboard and mouse,
third-party pads through the community's mapping list,
quitting to the desktop from the title menu and in play, trophies (their list in the
launcher and a pop-up as you earn one), cheats, the button prompts of the
pad you hold, and a frame-rate read-out --
set in the launcher, or in a Graphics
and a System Settings page added to the game's own Settings menu (HDR and
the blood on the screen join its Visual Settings). F5 is a free camera, in play and
in cutscenes, and F6 a photo mode, on every platform (on a controller, Photo
Mode on the Select menu). The launcher also installs your
DLC and mods (the Spanish translation, with the added pages in Spanish,
the DLC Undub, and any other mod package for the US release), and on
Windows, macOS and Linux updates the port from its releases. The setup checks that a copy
of the game is whole before it installs it, and it also has pages that work
with a controller or a touch screen alone, which find your files in an
`install` folder (on Android and the PlayStation 5 they are the setup). The
launcher and the setup are in English, Russian, Spanish, French, Turkish,
Brazilian Portuguese and Ukrainian. Started
by RecompLauncher, the game's trophies count as its Recomp Achievements.

Known issues: the game has been tested on few machines; the Android version
has run in the Android Emulator (and its touch controls on one phone); the
PlayStation 5's in-game layer and photo mode have not been tried on a
console yet; at 16:10, 21:9 and 32:9 some of the
HUD is still out of place; above 120 fps only the Android build has run (about 170 fps uncapped at 1280x720); the
vendors' upscalers and frame generation need Direct3D 12 (macOS has
MetalFX's). Each release's notes list the rest.

## How it fits together

```
elf/EBOOT_101.ELF  --ppu_loader/ppu_lifter-->  recompiled_101/*.cpp  (the game's PPU code as C++)
SPU programs       --tools/lift_spu.sh------>  spu/                  (SPURS tasks, jobs, the audio DSP)
src/               --------------------------->  the port: the runner, native fast paths, the settings menu, the installer
decomp/            --------------------------->  hand-written bodies for some lifted functions (-DDOD3_DECOMP=ON)
ps3recomp/         --------------------------->  runtime, HLE libraries, the RSX draw engine and its backends
```

The executable `dod3` installs the game from your files (a Dear ImGui
setup, `src/install/` and `src/ui/`), then opens a launcher for its mods,
DLC and settings, and runs it. The Android app and the PlayStation 5 title
are the same program, built for those systems.

## Legal

This project is not affiliated with or endorsed by Square Enix, Access Games
or Sony Interactive Entertainment. Drakengard 3, its code and all of its
assets belong to their owners. None of its assets are included, and the port
only runs from a copy of the game you own; a release's executable is a
translation of the game's own program code.

The code in this repository is under the [MIT License](LICENSE). It builds on
ps3recomp (MIT) and the native bodies of
[dod3-decomp](https://github.com/soyjxck/dod3-decomp) (MIT), and includes
Dear ImGui (MIT), the Inter typeface (SIL Open Font License 1.1) and
SDL_GameControllerDB's controller mappings (zlib licence);
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) lists these and the rest.

The PlayStation 5 download links code of the PS5 homebrew toolchain that is
under the GNU General Public License, version 3 or later, so that download
as a whole is under the GPL. Its source is this repository, the
[soyjxck/ps3recomp](https://github.com/soyjxck/ps3recomp) fork and
[soyjxck/dod3-decomp](https://github.com/soyjxck/dod3-decomp) at the commits
the release's submodules name, and the upstream projects
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md#the-playstation-5-title)
lists. The repository's own code stays under the MIT License.

## Credits

- [ps3recomp](https://github.com/sp00nznet/ps3recomp) by sp00nznet: the
  recompiler, the runtime and the PS3 library implementations. This port's
  changes to it are in the [soyjxck/ps3recomp](https://github.com/soyjxck/ps3recomp)
  fork, the `ps3recomp/` submodule.
- [RPCS3](https://rpcs3.net): the reference for much of the PS3's behaviour
  (the trophy library's among it), the source of two techniques used here
  (write-watched texture memory, a guest clock that stops while the game is
  paused), and the home of the game patches this port's fixes above 60 fps
  and its Final Song Auto-Play follow (the latter by bucanero).
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) and
  [Unleashed Recompiled](https://github.com/hedge-dev/UnleashedRecomp): the
  model for a recompiled port, and for its installer.
- King Kong Recompiled: the approach of the launcher's updater.
- Mihawk-99's [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan),
  [PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa) (Mesa's RADV driver
  with a PlayStation 5 window system) and
  [PS5_PayloadSDK](https://github.com/mihawk-99/PS5_PayloadSDK) (a fork of
  John Törnblom's [ps5-payload-dev SDK](https://github.com/ps5-payload-dev/sdk)):
  the toolchain, the Vulkan driver and the start-up code of the PlayStation 5
  title.
- Luma's Unreal Engine 3 ports: the way the HDR picture is graded.
- The free camera and the photo mode are based on pull request
  [#46](https://github.com/soyjxck/dod3-recomp/pull/46) by dieg-go.
- The upscalers are their makers': NVIDIA DLSS, AMD FidelityFX Super
  Resolution and Intel XeSS, whose libraries a Windows release carries
  unmodified ([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).
- [RecompLauncher](https://recomplauncher.com) and its
  [Recomp Achievements](https://github.com/elripalda/RecompAchievements)
  library: the achievements the game's trophies count as there.
- [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB):
  the community's controller mappings.
- [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut: the
  setup's and the launcher's user interface.
- [Inter](https://github.com/rsms/inter) by Rasmus Andersson: their
  typeface.
- The mods the launcher installs are their authors' work: the Spanish
  translation by Traducciones Vacuno ([TraduSquare](https://tradusquare.es)),
  the DLC Undub by Canzah and Slow.
