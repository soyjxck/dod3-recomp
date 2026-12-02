# Games consoles

The port builds for a games console through ps3recomp's console layer
(`ps3recomp/runtime/platform/host_console.h`, `ps3recomp/docs/PS5.md`): the
same game, with what a console does not have left out and what it does
differently behind one switch. This page is what the game's side of that is,
how it is built, and what has and has not been run.

| Console | `PS3RECOMP_CONSOLE` | State |
| --- | --- | --- |
| a console's rules on Linux | `hosttest` | builds and runs: see [State](#state) |
| PlayStation 5 (homebrew) | `ps5` | builds and links; **not yet run on a console** |

`hosttest` is not a release: it is where the console code paths are run and
debugged on a computer (memory committed 64 KiB at a time on first touch,
thread stacks cut to a console's size, no window, no pad, no current folder).

## What differs from a desktop build

Selected in `CMakeLists.txt` by the runtime's `PS3RECOMP_CONSOLE` (a console's
toolchain file sets it) and in the sources by `PS3RECOMP_HOST_CONSOLE`:

- **No SDL, no launcher, no setup window.** The installer's core is still
  built (the game uses its file layout), its pages and their window layer
  are not. The game is installed on a computer and copied over.
- **The renderer** is the runtime's draw engine over Vulkan, its console
  variant: the console's display in one of its modes instead of a window.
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
- **Paths.** A console gives a title one folder and no current folder, so
  every path is a whole one under it (`src/os/console/setup_console.cpp`):

  | In the title's folder | |
  | --- | --- |
  | `dod3.ini` | the settings |
  | `dod3.log` | the log (PlayStation 5: both of the game's output streams) |
  | `game/disc/`, `elf/EBOOT_101.ELF` | the installed game, as the setup lays it out on a computer |
  | `gamedata/dev_hdd0/home/00000001/savedata/` | the saves |
  | `gamedata/trophies/` | the trophies earned |
  | `game/disc/cache/` | the game's own disc cache (empty files) |
  | `game/patch101/` | the game's script package with the Settings pages added, made at the first start |
  | `cache/spirv/` | the game's shaders, translated once (below) |
  | `shaders/override/` | the port's own post-processing shader |

- **The end.** The process ends by asking the console to close the title
  (`ps3_console_exit`), from Quit Game in the Settings menu as from anywhere
  else.

## Settings

There is no launcher to write `dod3.ini`:

- the title's folder comes with one (`src/os/console/dod3.ini`: the settings
  that mean something on a console, most of them commented out);
- the game's own Settings menu writes it (Graphics Settings, System Settings,
  Advanced Graphics, Picture Settings), and makes it when it is missing. On a
  console the Graphics page has the display's mode in place of the window's,
  and the rows for a window, a mouse and a choice of renderer are left out;
- it is a text file: fetch it, edit it, send it back.

`PS3_CONSOLE_MODE` (the display's mode, `1920x1080`, `2560x1440` or
`3840x2160` on a PlayStation 5) and `PS3_CONSOLE_STACK_MB` are the console
layer's own and can be set there too.

## Shaders

The game's shaders are translated on the console (RSX programs to HLSL to
SPIR-V, the last step by glslang, which is linked in) the first time each is
met, and compiled by the driver. Two caches keep that to the first time:

- `cache/spirv/<hash>.spv`: the runtime's, one file a translated program,
  keyed by the HLSL text. A file is valid for the build that wrote it (its
  header carries glslang's version and the translator's build time), so the
  cache starts again after an update of the title, and one made on a
  computer is not taken by a console's build.
- the Vulkan driver's own cache of compiled pipelines (on a PlayStation 5,
  RADV's, in `radv-shader-cache` in the title's folder).

Neither is shipped: a first visit to each place compiles as it goes.

## Building

Both builds need the lifted code (`docs/BUILDING.md`) and take `RECOMP_DIR`
and `SPU_DIR` as any other. Each lifted unit needs about 2.5 GB of memory to
compile. The SPU lift has to be this tree's (`tools/lift_spu.sh`, a minute):
an older one may still carry the firmware's MP3 decoder, which
`tools/package_ps5.sh` refuses, and lacks the direct calls the runtime now
expects.

### A console's rules on Linux

The Linux build's packages without SDL2 (`docs/BUILDING.md`).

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
bash tools/package_ps5.sh build-ps5 dist/ps5       # dist/ps5/PPSA93100
```

CMake builds objects there, not a program (`DOD3_TITLE_OBJECTS`, on for this
console; `build-ps5/dod3.objects` lists them): a title is linked by the
console's own recipe, `ps3recomp/tools/ps5/link-title.sh`, which
`tools/package_ps5.sh` runs before it puts the settings file and the port's
shader in the title's folder. The link needs about 7 GB of memory and takes
two minutes; it refuses a title that imports a function no module of the
console exports (such a call would jump to address 0 there).

| | |
| --- | --- |
| `PPSA93100/eboot.bin` | the title, 422 MB (the lifted code is most of it) |
| `PPSA93100/sce_sys/`, `sce_module/` | its name, icon and C library |
| `PPSA93100/dod3.ini`, `shaders/override/` | the settings and the port's shader |
| `PPSA93100.elf` | the linked program before conversion, for a crash's addresses |

The lifted code is compiled for the console's own processor, which the
console's compiler targets without being asked (Zen 2: AVX2, FMA, BMI2), with
the switches the Windows and Linux builds have (`-ffp-contract=off`,
`-fno-math-errno`), so it rounds as it does there.

A title links the payload SDK's platform layer and PS5_Vulkan's start-up
code, both GPL-3.0. One built for a console of your own is yours to run; one
handed to anybody else is under the GPL as a whole.

### On the console

1. Copy the title's folder to `/data/homebrew/PPSA93100/` (FTP).
2. Copy the installed game into it, from a computer on which the port's
   setup has installed it: the folders `game/disc` and `elf`, as they are.
   `game/disc` holds `PS3_GAME` (15 GB), `game/BLES00000` (the 1.01 update,
   155 MB), with the DLC `game/NPUB31251` (14 GB), and
   `game/BLES00000DATA`. That last one is the game's own install of its
   data: on a computer it is two links onto the disc's folders, and an FTP
   client sends what they point at, 5 GB of copies. Send them: a
   PlayStation 5 title can make no links, so without the folder the game
   installs its data itself at the first start, copying the same 5 GB one
   step a frame (about 8 minutes on a PlayStation 3; not tried here).
3. Start the title from the home screen.

The log is `dod3.log` in the title's folder; the saves are under `gamedata/`.
Nothing is written outside the title's folder.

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
  Quit Game ends the process through the console's exit.
- Everything written was under the title's folder (17 MB after a new game:
  the translated shaders, the script package, the save).
- Seen and not explained: in 4 of some 60 frames of the first battle, three
  overlapping black squares 9 pixels wide in the sky above the far gate,
  fixed in the scene. Not looked for on the desktop Linux build or on
  another driver.

**PlayStation 5**: the title builds, links (no import without a module that
exports it) and is signed: `eboot.bin`, 422 MB, 370 MiB of it code.
**Nothing has been run on a console.** Unknown until it is:

- whether an executable of this size loads (ps3recomp's large self-test
  title has 300 MiB of code);
- the speed of the lifted code with the console's emulated thread-locals:
  it reads one after each call that may leave a tail call pending, and the
  runtime's indirect-call dispatcher two more a call;
- the driver's behaviour with the game's shaders and how long the first
  visit to each place takes to compile;
- the pad, the sound, the movies;
- the copy of the game's files into the title's folder (above), and whether
  the files the title writes can be fetched and replaced over FTP.

Not on a console yet: the trophy pop-ups and the performance read-out (the
overlay is drawn by the Direct3D 12 presenter only), the launcher's pages
(mods, updates, languages other than the game's own).
