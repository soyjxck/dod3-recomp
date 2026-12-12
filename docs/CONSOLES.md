# Games consoles

The port builds for a games console through ps3recomp's console layer
(`ps3recomp/runtime/platform/host_console.h`, `ps3recomp/docs/PS5.md`): the
same game, with what a console does not have left out and what it does
differently behind one switch. This page is what the game's side of that is,
how it is built, and what has and has not been run.

The console builds are work in progress. From 0.7.3 a release has a
PlayStation 5 download, `dod3-recomp-<version>-ps5.zip`: the title's folder,
`PPSA93100`, built with the native bodies; [PLAYING.md](PLAYING.md#playstation-5-homebrew)
is how a player installs it. The PlayStation 4 and Nintendo Switch builds
are in the same code but have no download yet: the PlayStation 4 one is
[below](#playstation-4), the Switch one is made with
`ps3recomp/cmake/toolchains/switch.cmake` (`ps3recomp/docs/SWITCH.md`). The
Switch's Vulkan driver (Mesa's NVK for the console, a static library) is built
apart from this tree and named at configure time
(`PS3RECOMP_SWITCH_VULKAN_LIB`, with `PS3RECOMP_SWITCH_VULKAN_DEPS`): the
nvk-switch build of Mesa 25.0.7 up to 0.8.4, mesa-switch 26.2 with nfsmw-nx's
and UnleashedRecomp's driver changes from 0.8.5 (ZCULL, NAK scheduling,
operand reuse and others; `ps3recomp/docs/SWITCH.md` lists them and the
driver's settings). `tools/package_switch.sh` carries the notice found beside
the driver's `libvulkan.a` as `NOTICE-vulkan-driver.md`.

| Console | `PS3RECOMP_CONSOLE` | State |
| --- | --- | --- |
| a console's rules on Linux | `hosttest` | builds and runs: see [State](#state) |
| PlayStation 5 (homebrew) | `ps5` | builds and links, as a folder or as one image file with the game in it. The game has run on a console (firmware 13.60) since 2026-12-03, at about 60 frames a second at 1080p; a title with the launcher and the device setup since 2026-12-06: see [State](#state) |
| PlayStation 4 (homebrew) | `ps4` | builds, links and packages (the port alone; the game in `/data/dod3`); runs under `hosttest` compiled without FMA, as for the console's processor; **not yet run on a console** |
| Nintendo Switch (homebrew) | `switch` | builds as an `.nsp`; has run on a console (2026-12-09) with the launcher off, its default there (the launcher's window and then the game's froze the console): the title at 27-30 frames a second, play at 10-15; no download yet |

`hosttest` is not a release: it is where the console code paths are run and
debugged on a computer (memory committed 64 KiB at a time on first touch,
thread stacks cut to a console's size, no window, no pad, no current folder).

**The Switch's clocks.** In handheld the title asks the system for its
performance configuration 0x92220008 (GPU 460.8 MHz in place of the
default 307.2, CPU 1020 MHz, memory 1331.2 MHz): a mode the console offers
titles, not an overclock; docked keeps its 768 MHz GPU. The log's
`[switch] performance:` line says which mode and configuration it got. The
game is short of both CPU and GPU there (a battle: 2.1 of the 3 cores busy,
the sound mixer's SPU task nearly one of them; up to 33 ms of GPU a frame at
640x360), so an overclock helps: with sys-clk (retronx-team), a profile
for the title the build replaces (Mario Kart 8 Deluxe's 0100152000022000
when it is put in that title's `exefs.nsp`, which then applies to that game
too) with the CPU at 1785 MHz, the clock the system itself uses while a
title loads. Mind sys-clk's own warnings (heat, and the battery's power
limit on a non-Lite console above about 12 W).

## What differs from a desktop build

Selected in `CMakeLists.txt` by the runtime's `PS3RECOMP_CONSOLE` (a console's
toolchain file sets it) and in the sources by `PS3RECOMP_HOST_CONSOLE`:

- **No SDL and no window.** The launcher and the setup are drawn on the
  console's display through Vulkan (`src/ui/ui_console.cpp`) and used with
  the pad. The setup is the [device setup](#the-device-setup), which finds
  the player's files in the title's install folder instead of asking for
  them; the desktop's own setup, with its file dialogs, is not built. The
  game can also be installed on a computer and copied over.
- **The renderer** is the runtime's draw engine over Vulkan, its console
  variant: the console's display in one of its modes instead of a window.
  Its upscaling is the launcher's Upscaling and Upscaling Quality (Settings >
  Display), as on Linux: FSR 3.1 or the built-in one, the scene drawn
  smaller than the Resolution (at 3840x2160, Quality draws it at
  2560x1440) and the interface at the Resolution itself. On a console FSR's
  pyramid passes run without subgroup operations, and a surface's own
  motion is off unless `RSX_OBJECT_MOTION=1` (flexible memory;
  `ps3recomp/docs/PS5.md`). Not run on a console yet.
- **Guest memory** is reserved as address space and committed on first touch
  by the handler the Windows build has (`vm_commit_veh` in `src/main.cpp`): on
  a console the runtime's `VirtualAlloc` and `VirtualQuery` are a real reserve
  and commit, so the code is the same. What the game has touched of its 4 GB
  is real memory there, not address space.
- **Threads.** The guest's first thread and the frame clock (the thread that
  walks the RSX command buffer and draws) each run on a thread whose stack is
  asked for; the process's first thread, whose stack is the console's small
  one, only waits. A guest thread's request for 256 MB is cut to
  `PS3_CONSOLE_STACK_MB` (32).
- **Paths.** A console gives a title no current folder, so every path is a
  whole one, under one of two folders (`src/os/console/setup_console.cpp`).
  The **content** is what the title was shipped with and the game put beside
  it; it may be a package or a mounted image, and nothing is written under
  it. The **data** is everything the title writes. Where a console lets a
  title write beside its files they are one folder, and the layout is the
  two tables laid over each other.

  | In the content folder | |
  | --- | --- |
  | `game/disc/`, `elf/EBOOT_101.ELF` | the installed game, as the setup lays it out on a computer |
  | `dod3.default.ini` | the settings the title comes with (`dod3.ini` is made from it) |
  | `shaders/override/` | the port's own post-processing shader |
  | `photomode_logo.default.png` | the photo mode's placeholder logo, used while the data folder has no `photomode_logo.png` of the player's |
  | `shaders/guest/` | a list of the game's pipelines, if there is one (below) |

  | In the data folder | |
  | --- | --- |
  | `dod3.ini` | the settings (made from `dod3.default.ini` at the first start) |
  | `dod3.log` | the log (PlayStation 5: both of the game's output streams; `dod3.before.log` is the run before) |
  | `gamedata/dev_hdd0/home/00000001/savedata/` | the saves |
  | `gamedata/trophies/` | the trophies earned |
  | `game/disc/game/BLES00000DATA/` | what the game writes in its own install of its data (below) |
  | `game/patch101/` | the game's script package with the Settings pages added, made at the first start |
  | `hdd1/` | the game's cache partition (two empty files: its disc cache finds the partition full and stays off) |
  | `cache/spirv/` | the game's shaders, translated once (below) |
  | `radv-shader-cache/` | the Vulkan driver's cache of compiled pipelines, held to 512 MB |

- **The game-data install.** On first boot the game copies two folders of
  the disc, 5 GB, to `/dev_hdd0/game/BLES00000DATA`; a computer's setup makes
  them links onto the disc instead. A console has no links, its content may
  be read-only, and a title's own writing is slow there. So on a console
  nothing is copied or linked: the port's file layer
  (`serve_install` in `src/kernel/mods.cpp`) answers every path in those two
  folders with the disc's own file, and keeps the rest of that tree, the few
  small files the game writes there, in the data folder.

- **The end.** The process ends by asking the console to close the title
  (`ps3_console_exit`), from Quit Game on the title menu or the
  Select menu as from anywhere else.

## Settings

The launcher's Settings pages write `dod3.ini` as on a desktop, without the
rows a console has no use for. Besides them:

- the title comes with `dod3.default.ini` (`src/os/console/dod3.ini`: the
  settings that mean something on a console, most of them commented out).
  When the data folder has no `dod3.ini`, the first start makes it from that
  file. The title never ships a `dod3.ini` of its own: a new version is
  copied over the old folder (below), and must not overwrite the player's
  settings;
- the game's own Settings menu writes the data folder's file (Graphics,
  System Settings, and the rows after the game's own on Visual Settings),
  and makes it when it is missing. On a console the Graphics page has the
  display's mode in place of the window's, and the rows for a window, a
  mouse and a choice of renderer are left out;
- it is a text file: fetch it, edit it, send it back (where the data folder
  can be reached: below).

`PS3_CONSOLE_MODE` (the display's mode, `1920x1080`, `2560x1440` or
`3840x2160` on a PlayStation 5) and `PS3_CONSOLE_STACK_MB` are the console
layer's own and can be set there too.

## Shaders

The game's shaders are translated on the console (RSX programs to HLSL to
SPIR-V, the last step by glslang, which is linked in) the first time each is
met, and compiled by the driver. Two caches keep that to the first time:

- `cache/spirv/<hash>.spv`: the runtime's, one file a translated program,
  keyed by the HLSL text. A file's header carries glslang's version and the
  translator's key (a hash of ps3recomp's `rsx_shader_spirv.cpp` and `.h`),
  and a build takes only files of its own glslang and translator: an update
  that leaves the translator alone keeps the cache. Beside them,
  `pipelines.list`, the pipelines met, which the title builds while it boots.
- the Vulkan driver's own cache of compiled pipelines (Mesa's; on a
  PlayStation 5, RADV's), which the title puts in `radv-shader-cache` in its
  data folder.

Both are in the data folder. The PlayStation 5 download ships the first
(`tools/package_ps5.sh`, `DOD3_SPIRV_CACHE`): the whole game's shaders
translated and its pipeline list, made by a PlayStation 5 build (glslang
15.1.0, as the Switch build has it), so a title installed as a folder
translates nothing while it is played and builds the game's pipelines at
the start. The driver's cache is the console's own.

A pipeline is built in the background (a third of the title's processors,
`RSX_ASYNC_THREADS` sets another number) and the game does not wait for it
beyond 8 ms a frame: what is drawn with it appears a few frames late, the
first time. An opaque draw is the exception and waits for its pipeline (a
skipped one showed black: [TECHNICAL.md](TECHNICAL.md), pipeline states
built ahead; `RSX_ASYNC_OPAQUE_WAIT=0` skips it too). `RSX_ASYNC_SHADERS=0`
builds every pipeline where it is met, as before.

With a list of the game's pipelines in the content, `shaders/guest/`
(`guest_pipelines.txt` and `guest_programs.bin`, [TECHNICAL.md](TECHNICAL.md)'s
guest list), they are all built in the background from the start on, a
draw's own first (`RSX_GUEST_PREWARM`). The list holds the game's own
programs, so it is in no release and not in the repository, and
`tools/package_ps5.sh` refuses a title with one in it: its owner copies it
beside the installed game.

## Building

Both builds need the lifted code (`docs/BUILDING.md`) and take `RECOMP_DIR`
and `SPU_DIR` as any other. Each lifted unit needs about 2.5 GB of memory to
compile. The SPU lift has to be this tree's (`tools/lift_spu.sh`, a minute):
an older one may still carry the firmware's MP3 decoder, which
`tools/package_ps5.sh` refuses, and lacks the direct calls the runtime now
expects.

### A console's rules on Linux

The Linux build's packages without SDL3 (`docs/BUILDING.md`).

```sh
cmake -S . -B build-hosttest -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
      -DPS3RECOMP_CONSOLE=hosttest
cmake --build build-hosttest -j2
```

It runs headless on any Vulkan 1.3 driver that has
`VK_EXT_headless_surface` (Mesa's software driver, lavapipe, does), from any
folder, with the title's folder named in the environment:

```sh
PS3_CONSOLE_DATA_DIR=/path/to/a/folder/with/the/game \
PS3_CONSOLE_MODE=1280x720 PAD_NO_HOST=1 PAD_FILE=pad.txt \
PS3RECOMP_FRAME_GRAB=grab build-hosttest/dod3
```

`PS3_CONSOLE_STACK_REPORT=<seconds>` prints, every so often, how much of its
stack each thread has used; `PAD_FILE` takes button presses
(`tools/autoplay.sh`) and `PS3RECOMP_FRAME_GRAB` gives frames
(`docs/DEBUGGING.md`).

`-DDOD3_X86_LEVEL=x86-64-v2` builds it as the NoAVX2 download is built: no
FMA and no AVX2 anywhere, every lifted `fmadd` a call of the C library's
`fma()`, the SPU regions as their stubs. That is the PlayStation 4's code
on a computer (the console's own level, `btver2`, has AMD's SSE4a, which an
Intel processor does not run). `PS3_CONSOLE_CONTENT_DIR=<folder>` gives the
title a content folder apart from its data folder, as a PlayStation 4 has.

The launcher and the device setup come first, as on a console. They read the
console's pad, not the game's: `PS3_CONSOLE_PAD_FILE=<file>` presses it (a
line with a mask of the same buttons, `echo 0x4000 > file` for Cross; the
file is emptied when the press is taken), and `DOD3_SETUP_GRAB=<prefix>`
gives their pages as pictures (`<prefix>.req` asks for `<prefix>.ppm`).
`DOD3_LAUNCHER=0` in the environment starts the game at once. This build
keeps its command line, which a console's does not have: `dod3 --selftest`
and `dod3 --scan <folder>` try the device setup's scan and the console's
side of it ([below](#the-device-setup)).

### PlayStation 5

The toolchain is the one `ps3recomp/docs/PS5.md` describes (the payload SDK
with its platform layer, the RADV driver built for the console, zlib and
glslang built by `ps3recomp/tools/ps5/build-deps.sh`), with
`PS5_PAYLOAD_SDK`, `PS5_VULKAN_DIR` and `PS5_DEPS` set as there.

```sh
cmake -S . -B build-ps5 -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=ps3recomp/cmake/toolchains/ps5.cmake \
      -DPS3RECOMP_VULKAN_INCLUDE_DIR=$PS5_VULKAN_DIR/.deps/native/radv-release/include
cmake --build build-ps5 -j2 --target dod3 ps3recomp_runtime
DOD3_PS5_FLEXIBLE_MB=1024 bash tools/package_ps5.sh build-ps5 dist/ps5   # dist/ps5/PPSA93100
```

The release's title is configured with `-DDOD3_DECOMP=ON` as well, as the
desktop releases are ([BUILDING.md](BUILDING.md#native-bodies-the-decomp)).

CMake builds objects there, not a program (`DOD3_TITLE_OBJECTS`, on for this
console; `build-ps5/dod3.objects` lists them): a title is linked by the
console's own recipe, `ps3recomp/tools/ps5/link-title.sh`, which
`tools/package_ps5.sh` runs before it puts the settings file and the port's
shader in the title's folder. The link needs about 7 GB of memory and takes
two minutes; it refuses a title that imports a function no module of the
console exports (such a call would jump to address 0 there).

`DOD3_PS5_FLEXIBLE_MB=1024` in the environment of `tools/package_ps5.sh` asks
the console for 1 GiB of flexible memory for the title, in place of its
default of 448 MiB. The title needs it: on the console the program's own
image is charged to that memory, and with the default too little was left to
open the display. `DOD3_PS5_DOWNLOAD_MB` is the room for the title's data
folder (2048).

| | |
| --- | --- |
| `PPSA93100/eboot.bin` | the title, 422 MB (the lifted code is most of it) |
| `PPSA93100/sce_sys/`, `sce_module/` | its name, icon and C library |
| `PPSA93100/dod3.default.ini`, `shaders/override/` | the starting settings and the port's shader |
| `PPSA93100/photomode_logo.default.png` | the photo mode's placeholder logo |
| `PPSA93100/README.txt` | how to put it on the console and update it |
| `PPSA93100.elf` | the linked program before conversion, for a crash's addresses |

The lifted code is compiled for the console's own processor, which the
console's compiler targets without being asked (Zen 2: AVX2, FMA, BMI2), with
the switches the Windows and Linux builds have (`-ffp-contract=off`,
`-fno-math-errno`), so it rounds as it does there.

A title links the payload SDK's platform layer and PS5_Vulkan's start-up
code, both GPL-3.0. One built for a console of your own is yours to run; one
handed to anybody else is under the GPL as a whole and comes with its source,
that of any native bodies it was built with included: with `DOD3_DECOMP=ON`
that is the `decomp/` submodule's commit of the public dod3-decomp
repository, so a title to hand out is built from that commit as it is
(`THIRD_PARTY_NOTICES.md`, "The PlayStation 5 title").

### PlayStation 4

The toolchain is the one `ps3recomp/docs/PS4.md` describes (ps4-kit on the
OpenOrbis toolchain, the kit's RADV, glslang built for the console), set up by
`ps3recomp/tools/ps4/setup.sh`. One script configures, builds two jobs at a
time, links, checks and packages:

```sh
RECOMP_DIR=<the lifted code> bash tools/package_ps4.sh build-ps4 dist/ps4
```

CMake links the program here (the kit's recipe is a CMake one:
`ps3recomp_ps4_title()` in `CMakeLists.txt`), with the native bodies when the
`decomp/` submodule is there, as on the other consoles. The script leaves:

| | |
| --- | --- |
| `dist/ps4/IV0000-DRAK30001_00-DRAKENGARD3RECOM.pkg` | the package to install: the port alone (`eboot.bin`, its icon and modules, `dod3.default.ini`, the port's shader, the notices) |
| `dist/ps4/title/` | the same as a folder: what `dod3_console_package` takes as `--title` |
| `build-ps4/dod3` | the linked program, for a crash log's addresses |

- **The processor.** The lifted code is compiled for the console's processor
  as its toolchain names it (Jaguar, `-march=btver2`: no AVX2, no FMA, no
  BMI2). A PowerPC `fmadd` is therefore a call of the C library's `fma()`,
  exact and slow (ps3recomp's `docs/PS4.md` has what it costs), the SPU code
  is built without `-mfma`, and the SPU regions are their stubs, as in the
  NoAVX2 download. After the link the script checks the program for any
  instruction the console's processor lacks
  (`ps3recomp/tools/ps4/check_isa.sh`) and stops if there is one, and
  refuses firmware code as `tools/package_ps5.sh` does.
- **Flexible memory.** The program's image is loaded into the title's
  flexible memory, as on a PlayStation 5, where a game-sized one left too
  little for the display to open. The title writes what is left at the start
  to its log (`flexible memory left at the start`).
  `DOD3_PS4_FLEXIBLE_MB=<MiB>` asks the console for a size of its own (the
  program's memory parameter, as a retail game asks); no value has been
  tried on a console.
- **Two folders.** The package is mounted read-only at `/app0` (the
  content); the title writes to `/data/dod3/` (the data), which FTP reaches
  and which a new package leaves alone: `dod3.ini` (made from the package's
  `dod3.default.ini` at the first start), the log `dod3.log`, the saves
  under `gamedata/`, the caches, and after a crash the kit's `crash.log`.
- **The game is in `/data/dod3` too.** When the package has no game in it,
  the title takes the data folder as the game's folder
  (`dod3_console_game_dir()` in `src/os/console/setup_console.cpp`): the
  launcher, the device setup and the game all read it there. So the game
  gets to the console in one of three ways:
  1. copied by FTP, once: `dod3_console_package ps4-folder --title
     dist/ps4/title --game <the folder holding game and elf> --out <folder>`
     writes `<folder>/dod3` with the game's files alone (`game/`, `elf/`;
     no `BLES00000DATA`, no cache, no mods, no saves), hard links where the
     drive allows and copies elsewhere, and reads it back; that folder goes
     to `/data/` on the console;
  2. installed on the console by the [device setup](#the-device-setup), which
     opens by itself while there is no game: its install folder is
     `/data/dod3/install`;
  3. packed into the package with the port: `dod3_console_package ps4`
     (below). That package is the game's size (32 GB with the DLC), and an
     update of the port is then that package again.

  In the first two ways a new version of the port is a new package of a few
  hundred MB, installed over the old one: it never holds a `dod3.ini` or
  saves (the script refuses to make one that does), so the game, the
  settings and the saves in `/data/dod3` stay as they are. Both kinds of
  package have the same content id, so either installs over the other.

To install a package: GoldHEN's package installer (Debug Settings, Package
Installer), from a USB drive formatted exFAT (FAT32 holds no file over
4 GiB) or, from GoldHEN 2.3 on, from `/data/pkg` on the console's own
drive. Nothing has been installed on a console yet;
`ps3recomp/docs/PS4.md` has what is known of a PlayStation 5 running such a
package (if `/data` cannot be written there, a package built with
`DOD3_PS4_DOWNLOAD_MB` gives the title a `/download0` that it then uses; the
game would then have to be in the package).

A title links start-up code and stubs from the OpenOrbis toolchain
(GPL-3.0); what was said of a PlayStation 5 title applies.

#### One package with the game in it

```sh
dod3_console_package ps4 --title dist/ps4/title --game <the folder holding game and elf> --out <folder>
```

`src/install/package_ps4.cpp` lists the title's files and the game's, writes
the package's `param.sfo` and its project (every file by its path in the
package and the file on disk it is read from), has PkgTool write
`DRAK30001.pkg`, and reads it back. PkgTool is LibOrbisPkg's, a program of
its own (LGPL-3.0) that `ps3recomp/tools/ps4/build-pkgtool.sh` builds; the
installer finds it beside itself, in `pkgtool/` there, or where
`DOD3_PKGTOOL` says. Nothing is staged: the package is the only large thing
written (31.67 GB from a game with the DLC, written in 5 min 24 s and read
back in 108 s on the computer it was tried on, 2026-12-04). PkgTool maps the
whole package into memory: on Windows the installer holds its working set
to 1 GiB and pauses it while the computer has under 2 GiB free; on a Windows
drive seen from WSL the tool fails. Past 8,190 files the package's table of
paths takes more than one block, which the tool built here writes as it
writes every other file: which form a console expects is not known, so if a
title with the game in its package starts and finds no game, that is the
first thing to look at. `tools/package_ps4_test.sh` runs all of it on
made-up data.

## The game on the console

A console title needs the installed game beside it. It can be installed on
the console itself, by the [device setup](#the-device-setup), where the
title's folder can be written to (a folder under `/data/homebrew` on a
PlayStation 5). Or it is installed on a computer by the port's setup
(Windows, macOS or Linux), and gets to the console in one of the two ways
below. On a PlayStation 5 a title's own writing is slow (the port's
self-test wrote 8 MiB in 0.75 s there), and it drops to about 2 MB a
second after the first gigabyte or so, so installing 30 GB on the console
may take hours where copying an installed folder over takes minutes (an
FTP copy ran at 65 to 90 MB a second). The device setup has run on the
console (2026-12-06), but a whole install there has not been timed. Until
the title has a faster way to write, the computer is the better place to
install, and the device setup's Installing page says so on a console.

To measure it, put a file named `writetest.txt` in the title's data folder
(on a PlayStation 5, `/data/homebrew/PPSA93100`) and start the title: before
anything else it writes 2 GiB, 8 MiB at a time as the installer does, into
`/data/homebrew/<the title's id>` when the title can reach that path and
into its data folder (`/app0`), each timed every 256 MiB and without and
with an `fsync` at the end, then deletes them, removes `writetest.txt` and
starts as usual. Its lines in `dod3.log` begin with `[writetest]`. Removing
`writetest.txt` while it runs stops it.

The free space: a PlayStation 5 title cannot ask for it. The kernel's
`statfs` is not exported to a title, and the `statvfs` that
`std::filesystem::space` asks is the payload SDK platform layer's stand-in,
which says 16 GiB free on every disk. So `free_bytes` (src/install) gives 0,
"not known", there, and the setups do not refuse an install for space:
the device setup shows what an install needs and no free space.

### One file: the image

`dod3_console_package` makes one file of a console build's title folder and
the installed game:

```sh
bash tools/fetch_package_tools.sh                       # once: fetches and builds UFS2Tool
cmake --build build --target dod3_console_package       # any desktop build folder
dod3_console_package ps5 --title dist/ps5/PPSA93100 --game <the folder with game and elf> --out dist/ps5
```

For a PlayStation 5 the file is `PPSA93100.ffpkg`: the title folder as a
UFS2 file system. The loader for homebrew titles (ShadowMountPlus) mounts
such a file from `/data/homebrew/` on the console, or from a `homebrew`
folder on a USB or extended drive, read-only, as the title's `/app0`. The
title then writes to `/download0`, the console's own place for a title's
data (2 GiB are asked for), which is kept when the image is replaced by a
newer one.

- What goes in: the title folder, `game/disc/PS3_GAME`, the update, the DLC
  (`--no-dlc` leaves it out) and `elf`: 31 GB with the DLC. What does not:
  the game-data install (above), the game's cache, mods, and the computer's
  own saves and caches. `--list` says what would go in and writes nothing.
- The game is not copied on the computer: whole folders of it are linked
  into a staging tree (junctions on Windows, symbolic links elsewhere),
  which is removed again, links first.
- The image is written by UFS2Tool (SvenGDK, BSD 2-Clause), an outside
  program: `tools/fetch_package_tools.sh` fetches one pinned revision into
  `build-tools/`, which git ignores, and builds it with the .NET SDK (8 or
  newer). It is run with the options the PS5_Vulkan project makes its own
  titles' images with (`-S 4096`, 32 KiB blocks, 4 KiB fragments), with 5%
  of free blocks instead of that project's 20% (`DOD3_PS5_IMAGE_SLACK`): an
  image of this title is never written to. `DOD3_UFS2TOOL` names the tool
  when it is somewhere else.
- The image is then read back by a UFS2 reader of this tree's own
  (`src/install/package_ps5.cpp`): every file in it is held against the file
  it was made from, byte for byte, and nothing else may be in it. `--check
  <file>` does that alone for an image made before.
- The image carries a file named `content.image`. The title knows an image
  by it and keeps what it writes out of it, also where the loader was told
  to mount the image writable.

`src/install/console_package.h` is the front end: the list of files, the
staging tree, and a table of targets with three functions each (the title's
identity, the writer, the read-back). It uses the C++ library alone, so that
a page of the setup can call it; a setup that brings no outside program
needs a UFS2 writer of its own in place of the tool, which the reader is the
start of.

A package the console installs. A jailbroken PlayStation 5 can also install
a title from a package file (a "debug fPKG"), where the kernel patches in
use support it; other projects' documents give firmware up to 11.60 since
September 2026 and 12.00 to 13.60 as a beta since the end of November 2026.
Open tools build such packages (LibProsperoPkg and programs around it,
GPL-3.0), none of which is used or was run here. A package would be another
target beside the image. Once installed it is read-only like the image, and
the title writes to `/download0` in the same way.

### A folder (the usual way)

Everything is in one folder on the console, `/data/homebrew/PPSA93100`: the
port, the game, and what the title writes (settings, saves, log, caches).
This is how the GTA IV PS5 port does it too.

1. On the computer, open the setup (Game Files in the launcher, or
   `dod3.exe --setup`), press **Prepare for PS5**, and choose the port's PS5
   folder (the `PPSA93100` folder of the PS5 download, or of a PS5 build; a
   `PPSA93100` beside the installed game is taken by itself). The setup writes a new
   `PPSA93100` folder with the port and the installed game in it:
   `game/disc/PS3_GAME` (15 GB), `game/disc/PS3_DISC.SFB`,
   `game/disc/game/BLES00000` (the 1.01 update, 155 MB), the DLC
   `game/disc/game/NPUB31251` (14 GB; a switch leaves it out) and `elf`.
2. Copy that folder to `/data/homebrew/` on the console: with an FTP
   program, or to a USB drive first and then with a file manager on the
   console.
3. Start the title from the home screen.

The folder the setup writes:

- **On the install's drive** (NTFS; by default the install's `ps5`
  folder), the game's files are hard links to the installed ones. They take
  no extra space, and deleting the folder does not touch the install.
- **On another drive** (an exFAT USB drive, for example), they are copies.
  Each is written under a temporary name and renamed when complete, and a
  run that was stopped carries on where it left off.
- It leaves out `game/disc/game/BLES00000DATA` (on a computer it is links
  onto the disc that an FTP program would send as 5 GB of copies; a console
  does not need it: above), the game's cache, mods, and the computer's
  saves and settings.
- It is read back: every file must be there with its size; a link must be
  its source file itself, and a copy must have the same bytes.

The same from the command line:

```sh
dod3_console_package ps5-folder --title dist/ps5/PPSA93100 --game <the folder with game and elf> --out <folder>
dod3_console_package ps5-folder --title dist/ps5/PPSA93100 --game <the folder with game and elf> --check <folder>/PPSA93100
```

**Updating.** A new version of the port is copied **over** the old folder on
the console, replacing the files it brings. The port's own folder holds
nothing the player keeps: no `dod3.ini` (only `dod3.default.ini`), no saves,
no game files (`tools/package_ps5.sh` refuses a title folder with them). So
the settings, the saves and the game stay. The folder is not deleted first.

The loader mounts such a folder writable, so the title's data is the same
folder: the log is `/data/homebrew/PPSA93100/dod3.log`, the saves are under
`gamedata/` there, and nothing is written outside it.

### Where the data is

| The title runs from | Its data folder | Reached over FTP |
| --- | --- | --- |
| a folder under `/data/homebrew` | that folder | at any time |
| an image, or an installed package | `/download0` | while the title runs, at `/mnt/sandbox/PPSA93100_000/download0/` (the number may differ); otherwise it is inside a file of the console's, `/user/download/PPSA93100/download0.dat` |

Where `/download0` lives is as other projects' documents say and has not
been seen here. Because a log in it can only be fetched while the title
runs, the title keeps the log of the run before as `dod3.before.log`.

## The device setup

`src/ui/device_setup.cpp` is the setup of anything that has a pad or a touch
screen and no file dialog worth the name: a games console, a handheld in its
game mode, a phone. It is one set of pages for all of them, in the
launcher's look, and it asks for no file:

1. The player copies their own files into one folder, the **install
   folder**: `install` in the folder the game is installed to (on a
   PlayStation 5, `/data/homebrew/PPSA93100/install`). The pages show its
   whole path wherever they ask for a file.
2. The setup looks through that folder (`src/install/scan.h`), two folders
   deep, and tells every file by what it is, never by its name: the game (a
   decrypted disc image, a folder holding `PS3_GAME`, the US PSN package),
   the 1.01 update, DLC packs, mods. Only headers are read, so a scan of 30
   GB of packages takes a tenth of a second. **It looks nowhere else by
   itself, on any platform**: not in a downloads folder, not on a USB drive
   or an SD card. The player always knows where to put the files, and
   nothing is found by surprise.
3. **Game Files** is a checklist: the game and the update (needed), each DLC
   pack and mod found (a switch each). A row says what was found, or what to
   copy and where to, or what is wrong with the file that was meant, in the
   installer's own words (the European release, a licence package, a disc
   image still encrypted). **Rescan** looks again. **Install** is there once
   what is needed is found and fits.
4. **Look in Another Folder** is the player's own way to files that are
   somewhere else: a list of folders drawn by the pages themselves (it
   starts from removable storage, the downloads folder, the desktop and the
   drives), or the platform's own picker where it has one. The folder
   chosen is looked through like the install folder, two folders deep and
   for fifteen seconds at most; a Steam library (`steamapps`), a drive's
   trash and `lost+found` in it are passed over. Where a platform can pick
   single files, **Pick Files** is there too.
5. **Installing** shows the installer's progress; Cancel takes out the part
   being installed and keeps the parts before it, as on a desktop.
6. **Done** offers to delete the files the game was installed from: those in
   the install folder are switched on, anything in a folder the player
   pointed at is never offered. Then Play.

With a pad alone, the D-pad or the left stick moves through every row and
button, Cross presses, Circle goes back, and Right on a row jumps to the
buttons under the list. With a finger alone, a tap presses and a drag
scrolls; nothing needs hovering, a second button or a keyboard, and nothing
is smaller than 48 of the pages' units, a unit being 1/720 of the screen's
height and never less than the screen's density. The pages keep clear of a
phone's camera cutout (the window's safe area: `ui_set_safe_insets` in
`src/ui/ui.h`, which the window layer calls), and a phone's Back is their
Back.

A screen under 560 units high is a compact one: a phone held sideways is
about 914 x 411 units. There the head is one line shorter, the rows are
lower (never under 52 units), the install folder's path is in the head only,
and the foot is one line of buttons with its sentence beside them: Rescan,
Look in Another Folder and Pick Files are a line of the list itself, under
the rows that ask for a file while one is missing and at the list's end
otherwise.

The touch rules are the launcher's too, wherever a press comes from a touch
screen. In Steam's game mode the touch screen can arrive as a plain mouse,
so there (`GAMESCOPE_WAYLAND_DISPLAY` set, `XDG_CURRENT_DESKTOP=gamescope` or
`SteamDeck=1`) the pointer is taken for a finger from the start;
`DOD3_TOUCH=1` and `DOD3_TOUCH=0` say so, or not, by hand.

The same pages are in every desktop build: the setup's first page has **Find
My Files Automatically**, which opens them in the setup's window, and
`DOD3_DEVICE_UI=1` in the environment makes them the whole setup, with a
mouse standing in for a finger. The rule is the same there: the install
folder beside the game, and nowhere else by itself. That is also how they are tried without a
device: [DEBUGGING.md](DEBUGGING.md#the-installer-and-the-menu-patch) lists
the switches. On a Steam Deck in its game mode, where the system's file
dialog does not read the pad, either way gives a setup that does.

### What a platform implements

`src/install/device.h` is the platform's side, a dozen small functions, one
implementation a build: `src/os/device_desktop.cpp` (Windows, Linux, macOS),
`src/os/android/device_android.cpp` (Android: the system's document picker
through the app's activity) and, for a console, the end of
`src/os/console/setup_console.cpp`.
`dod3 --scan --selftest` runs the scan's and the platform's checks of
themselves on a made-up tree.

| | |
| --- | --- |
| `device_mode` | are the device pages this build's setup (a console, a phone: always) |
| `device_roots` | what is looked in by itself: the install folder, and nothing found by guessing |
| `device_install_folder` | the install folder, and how the player finds it from outside the port; with no way to show (nothing else can write there), the pages lead with the pickers and name no path |
| `device_free_bytes` | free space where the game is installed to |
| `device_can_pick`, `device_pick_start`, `device_pick_poll` | the platform's own pickers, a folder's and a files' apart, either or neither; a pick is started and then asked after every frame, so it may be another window, another activity or a callback on another thread |
| `device_pick_hint` | a sentence about a picker, where the player needs one |
| `device_places` | where the pages' own folder list starts (removable storage, the downloads folder, drives, mount points) |
| `device_may_delete` | may a source be deleted once installed: asked for each source |
| `device_note` | one more line for the Installing or the Done page |
| `device_keep_awake` | the screen kept on while an install runs |
| `device_density` | the screen's density, for the least size of a row |
| `device_selftest` | its own checks of itself, if it has any |

Where a picker hands out something that is not a path (Android: a
`content://` address and a display name; Android's is `SafProvider`), the
platform also registers a
`SourceProvider` (`src/install/source.h`): the scan, the installer's
recognition and its readers of packages, disc images, archives and folders
all read through that one interface, which wants a name, a size, a reader
that reads at any offset, and a folder's children. A source that can only be
read from start to end is refused there with a sentence for the player.

## State

**`hosttest`** (Debian 13, clang 19, Mesa's software driver at 1280x720, the
frame rate uncapped, an empty save folder, started from an empty folder):

- The game starts, shows its title screen and attract movie, makes its save
  data, starts a new game and plays the first chapter's battle (pad presses
  from `tools/autoplay.sh`; runs of 5 to 10 minutes, 3 to 4 frames a second
  on that driver).
- Its frames match the Windows release's at the title screen and at "New
  save data created" (over 99.6% of the pixels within 8 levels of 255; the
  rest is the button prompt, a keyboard's there and a pad's here, and the
  text's glow).
- Guest memory committed on first touch: about 700 MiB in the menus, 800 MiB
  in the first battle, of the 4 GiB reserved. The process's resident memory
  was 1.5 GB there.
- Thread stacks: 36 threads on stacks the host placed, 4.4 MiB in use between
  them. The deepest are the SPU threads at 350 KiB of the 32 MiB each is
  given; the frame clock used 108 KiB of its 16 MiB, the game's first thread
  104 KiB. Nothing came near the cap.
- The Settings menu's pages open and write `dod3.ini` in the title's folder;
  its quit page (the title and Select menus' Quit Game entries now)
  ended the process through the console's exit.
- Everything written was under the title's folder (17 MB after a new game:
  the translated shaders, the script package, the save).
- With the two folders apart: the content mounted read-only by the kernel (a
  mount namespace; the installed game seen through links and likewise
  read-only) and an empty data folder elsewhere, the game went from the
  title screen through a new game into the first battle (330 s), wrote
  nothing under the content, and left 21 MB in the data folder.
- One folder for everything, as a PlayStation 5 has it (2026-12-04): a
  title folder with the port's files (`dod3.default.ini`, no `dod3.ini`) and
  the game. The first start made `dod3.ini` from `dod3.default.ini`, and a
  new game reached the first battle. Then a newer port was copied over the
  folder: `dod3.ini` and every save file stayed byte for byte the same, the
  new `dod3.default.ini` arrived, and the next start kept the player's
  settings.
- Prepare for PS5 on Windows (2026-12-04): the full install with the DLC and
  a PS5 build became one `PPSA93100` folder of 19,409 files (31.09 GB) in 34
  s. The game's files were hard links and the port's were copies, and the
  read-back found every file correct. On another drive, everything was
  copied and read back, and one changed byte was caught.
- Seen and not explained: in 4 of some 60 frames of the first battle, three
  overlapping black squares 9 pixels wide in the sky above the far gate,
  fixed in the scene. Not looked for on the desktop Linux build or on
  another driver.

**The device setup** (2026-12-05), on Windows in the desktop's window
(`DOD3_DEVICE_UI=1`), driven by a script of pad presses and touches, with
no hand on it:

- A scan of a folder with the US PSN game package, the 1.01 update and 20
  DLC packs (28 GB) takes a tenth of a second and names each; the European
  release's packages and licence packages are refused as what they are.
- A first install from an empty folder, everything in its install folder
  (0.7.2's code): the game from the PSN package, the update and three DLC
  packs, 15.2 GB, started from the Install button with the pad; on Done the
  pad deleted all five files from the install folder (15.2 GB freed); Play,
  by a tap, started the game, which reached its title screen 142 s after
  the start of the run.
- A cancel in the middle of a DLC pack took that pack out and kept the three
  before it.
- Every page looked at as pictures at 1280 x 720, and one at 3840 x 2160, a
  phone's shape and density, in Russian and with a made-up translation a
  third longer.

In a console build, under `hosttest` (2026-12-06, 1280 x 720 on the software
driver; every press through the console's pad, `PS3_CONSOLE_PAD_FILE`, and
every page looked at as a picture):

- `dod3 --selftest` passes, the console's side of it among the checks, and
  `dod3 --scan` of an install folder with the US PSN package, the 1.01
  update and two DLC packs names the four in a quarter of a second.
- A first start in a title folder with nothing but the port's files: the
  language page, then Game Files with the four found in the install folder.
  The D-pad moved through the rows and the buttons, Cross switched a DLC
  pack off and on again, Right went from a row to the buttons, and Install
  installed all four (14.7 GB in 7 minutes, on a computer's disk). On
  Installed, the pad deleted the four files from the install folder, and
  Play started the game in the same process: the title screen 70 s later.
  No links were made in the title's folder.
- The next start opened the launcher: Game Files (the same pages, with the
  game installed) and back with Circle, the Settings pages with R1 between
  their tabs, then Play, a new game, and the first chapter's battle three
  and a half minutes later at 4 to 6 frames a second on that driver.

On a PlayStation 5 itself (2026-12-06, a title of 0.7.3's code): the launcher and
its Settings pages on the console's display, driven with the console's pad,
and the device setup in a title folder without the game. Not yet: how long
a whole install takes there, a real touch screen, Linux, macOS, a disc
image as the game.

**PlayStation 5**: the title builds, links (no import without a module that
exports it) and is signed: `eboot.bin`, 422 MB, 370 MiB of it code.

On a console (firmware 13.60) the game has run since 2026-12-03, copied
there as a folder: about 60 frames a second at 1080p, and fewer at
3840x2160, where the console's graphics chip is the limit. The first runs
were of builds from before the launcher and the device setup were in a
console title: they started the game at once. A title of 0.7.3's code, with both, ran
there on 2026-12-06: the launcher on the console's display, its Settings
pages written to `dod3.ini` with the console's pad, then Play, and the
prologue at about 60 frames a second, with dips into the high 40s. In a
title folder with no game in it, the device setup opened in its place. A
sampling profiler
for such runs is in the runtime (`ps3recomp/runtime/platform/console_prof.h`:
a file `prof.txt` in the data folder turns it on, and
`ps3recomp/tools/console_prof.py` names what it wrote).

The list below is what was unknown before those runs. The runs answered
the first item (an executable of this size loads) and showed the pad
working; the rest has not been gone through again since:

- whether an executable of this size loads (ps3recomp's large self-test
  title has 300 MiB of code);
- the speed of the lifted code with the console's emulated thread-locals:
  it reads one after each call that may leave a tail call pending, and the
  runtime's indirect-call dispatcher two more a call;
- the driver's behaviour with the game's shaders and how long the first
  visit to each place takes to compile;
- the pad, the sound, the movies;
- whether the loader mounts the image and the title starts from it; what
  `/app0` and `/download0` then are (taken here from other projects'
  documents), and whether the title's data can be fetched as said above;
- the copy of the game's files, as an image or into the title's folder.

**The image.** `dod3_console_package ps5` on Windows, with the installed
game (19,406 files, 31.07 GB with the DLC) and the title folder: an image of
35.5 GB written in 189 s and read back in 94 s, every file in it with the
bytes of its source and nothing else in it; UFS2Tool's own check (`fsck_ufs`)
calls the image clean. On a made-up game folder the same passes on Windows
and, for the read-back of the Windows-made image, on Linux; one changed byte
in an image is found. Writing an image on Linux or macOS has not been tried
(the tool was not run there). No console has mounted one of these images:
the runs above were from a folder.

**The in-game layer** (`src/ui/overlay_vulkan.cpp`): a console build draws
the port's layer over the game's frames through ImGui's Vulkan backend, as
Linux does, into the display's image before it is presented: the
"Preparing shaders" bar (`DOD3_SHADER_BAR=0` leaves it out), the trophy
pop-ups (`DOD3_TROPHY_POPUPS=0` leaves them out), the game's message
dialogs, and the performance read-out (`DOD3_PERF_OVERLAY`), as on a
computer. `DOD3_VULKAN_LAYER=0` in `dod3.ini` keeps the bar alone, and the
layer is then taken off once the bar is over; the dialogs are then in
`dod3.log` alone (and there is no photo mode: F6's panel needs the whole
layer). The photo mode is opened with Select, then Triangle, and its panel
is worked with the pad (docs/PHOTOMODE.md); otherwise the layer takes no
input and the pad is the game's. What it costs is
ImGui's font atlas, RGBA8, which grows with the text drawn from 512 x 128
(256 KiB), each trophy icon shown (120 x 120, 56 KiB; 48 at most), each with
a copy in the process's memory, and a few small buffers. Its `[overlay]`
lines in the log give the textures' size whenever it changes and, on a
console, the memory left. None of it has run on a console or in an emulator
yet.

**PlayStation 4** (2026-12-08, 0.8.0's code with the native bodies;
nothing installed on a console):

- The title builds (all fourteen lifted units for a Jaguar, two jobs at a
  time, 37 minutes with the SPU code and the native bodies), links and is
  packaged: `eboot.bin` 393 MB, passing the kit's segment check and reading
  back out of its package unchanged; the package 395 MB. The program's
  image is 418 MiB in memory (335 MiB of code). `check_isa.sh`: no FMA,
  AVX2, BMI2, AVX-512 or XOP instruction among its 71.6 million; 95 of
  SSE4a, which the console has.
- Under `hosttest` built without FMA (`x86-64-v2`), the content folder a
  stand-in for the package (the port's files alone) and the data folder one
  for `/data/dod3` with the game in it: the first start made `dod3.ini` from
  `dod3.default.ini`, the launcher opened on the game in the data folder,
  Play started it, and a new game reached the first battle (63 s after the
  start) and was played in it until Zero fell, six minutes in all, with the
  SPU regions off (`PS3_SPU_REGIONS=0`), as on the console; 6 to 9 frames a
  second on the software driver. Nothing was written under the content
  folder. With no game in either folder, the device setup opened with its
  install folder in the data folder.
- What software FMA costs there: `ps3recomp/docs/PS4.md`.

Not on a console yet: the launcher's updates.
