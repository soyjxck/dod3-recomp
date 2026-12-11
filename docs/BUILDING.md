# Building

The port is built in three steps: the game's PPU code is lifted to C++, the
SPU programs are lifted, and the whole is compiled with CMake. Lifting needs
the game's executable, so you need your own copy of the game first. A
release is also built with the native bodies, hand-written versions of some
of the lifted functions ([below](#native-bodies-the-decomp)).

This page is for Windows, macOS and Linux. The Android build is in
[ANDROID.md](ANDROID.md), the PlayStation 5 title in
[CONSOLES.md](CONSOLES.md); both need the lift described here.

## Prerequisites

Windows:

- Visual Studio 2022 or newer -- the Build Tools are enough -- with "Desktop
  development with C++" and the Windows SDK.
- LLVM with clang-cl (the toolchain used; MSVC's `cl` is not: the SPU
  dispatch relies on `musttail`, and the lifted code uses Clang builtins).
- CMake 3.20 or later, Ninja, Python 3.11 or later, Git for Windows (the
  `tools/*.sh` scripts run under Git Bash).
- vcpkg (`VCPKG_ROOT`, or `C:\vcpkg`). The build takes two libraries from
  it, zlib and SDL3 (SDL3 reads the controllers): `vcpkg.json` names them,
  and the commit of vcpkg's registry their versions come from, so every
  vcpkg checkout builds the same ones. Nothing is installed by hand: the
  first configure builds them into the build folder (`vcpkg_installed`),
  and the build copies `SDL3.dll` beside `dod3.exe`.
- Optional: the Vulkan SDK (`VULKAN_SDK`) for the Vulkan renderer.
- The 0.7 releases are built with LLVM 22.1 (clang-cl: 22.1.2 up to 0.7.1,
  22.1.8 from 0.7.2 on, the version the toolkit's CI installs), the Visual
  Studio 2022 Build Tools, CMake 4.3, Ninja 1.13, and vcpkg's zlib (1.3.1
  up to 0.7.1, 1.3.2 from 0.7.2 on) and SDL (SDL2 2.32 up to 0.7.1, SDL
  3.4.22 from 0.7.2 on).

macOS (Apple silicon):

- Xcode's command-line tools; from Homebrew: `cmake ninja python zlib sdl3
  glslang spirv-cross`.

Linux (x86-64):

- Clang 18 or later, CMake 3.20 or later, Ninja, Python 3.11 or later, and
  the development files of SDL3, zlib, the Vulkan headers and glslang built
  with SPIRV-Tools (the game's shaders go HLSL -> SPIR-V through it). On
  Ubuntu 24.04: `clang cmake ninja-build python3-venv
  zlib1g-dev libvulkan-dev glslang-dev glslang-tools spirv-tools`.
- SDL3 (3.2 or later; the releases use 3.4.22): `libsdl3-dev` on Debian 13,
  Ubuntu 25.04 and newer. Ubuntu 24.04 has no package of it: build SDL3 from
  its sources into a prefix (`ps3recomp/tools/ci_sdl3.sh <prefix>` does, and
  lists the X11, Wayland, PipeWire, PulseAudio and udev packages SDL itself
  is built against) and configure with `-DCMAKE_PREFIX_PATH=<prefix>`.
  `-DDOD3_SDL3_STATIC=ON` links SDL3's static library instead of the shared
  one, which is what a release does: it then runs where the system has no
  SDL3. (`dod3` is linked without an rpath: with the shared library of a
  prefix of your own, run it with `LD_LIBRARY_PATH=<prefix>/lib`.)
- A release is built in the oldest distribution it is for, since the
  executable runs on that glibc or newer: Ubuntu 24.04 (its build needs glibc 2.38) runs on
  SteamOS and on current distributions. On a Steam Deck, whose system is
  read-only and has no compiler, that is a distrobox:
  `distrobox create --name dod3-build --image docker.io/library/ubuntu:24.04`
  and the packages above in it; the build folder is in your home, so the
  result runs on the Deck itself.

Then, on any of them:

```sh
git clone --recurse-submodules https://github.com/soyjxck/dod3-recomp
cd dod3-recomp
python3 -m venv .venv                    # py -3 -m venv .venv on Windows
.venv/bin/pip install -r ps3recomp/tools/requirements.txt -r tools/requirements.txt
```

The clone brings two submodules: `ps3recomp/`, the toolkit (the
[soyjxck/ps3recomp](https://github.com/soyjxck/ps3recomp) fork), and
`decomp/`, the native bodies (the public
[soyjxck/dod3-decomp](https://github.com/soyjxck/dod3-decomp) repository).
A clone made without `--recurse-submodules` gets them with `git submodule
update --init`.

CMake uses the venv's Python (`.venv/bin/python` or `.venv\Scripts\python.exe`)
for the code it generates at build time.

## The game's files

The port is built from the game's 1.01 update: its executable, decrypted, as
`elf/EBOOT_101.ELF` (SHA-256 `ed89e80f2336a948…`, 26,872,424 bytes). The
installer makes it from the update package, and lays out `game/disc` from
your disc or the PSN release's game package at the same time. Any built `dod3` can do that into the
repository root before the first lift -- a release build, or a build from
another machine:

```sh
DOD3_INSTALL_BASE=. path/to/dod3 --install <disc .iso or folder, or PSN game .pkg> <update .pkg> [DLC .pkg ...]
```

Any other decrypted copy of the update's EBOOT.BIN with that hash works too
(RPCS3's *Utilities > Decrypt PS3 Binaries*, for one). `dod3 --check
<file>...` says what the installer makes of a file. On a platform with no
`dod3` yet (a first Linux build), RPCS3's decrypt is the way in: the update
package installed in RPCS3, then `rpcs3 --decrypt
<dev_hdd0>/game/BLUS31197/USRDIR/EBOOT.BIN`, saved as `elf/EBOOT_101.ELF`.

The build needs nothing of the console's firmware. (Up to 0.6.0 it lifted
the queue routines of the console's SPURS library from a decrypted
`libsre.prx`; they are written out in `src/kernel` since. A build can still
hold the firmware's beside them, to compare the two: `-DDOD3_FW_LIBSRE=ON`
with `libsre.prx` at `ps3recomp/fw_spu/libsre.prx` or where `LIBSRE_PRX`
points -- the firmware's `dev_flash/sys/external/libsre.sprx`, which `rpcs3
--decrypt` turns into it; see [DEBUGGING.md](DEBUGGING.md). Such a build is
not one to release, and the packaging scripts refuse it.)

## Lifting the PPU code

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

- `--code-end` is the end of the last executable section, so `.rodata` in the
  R-X segment is never promoted to functions.
- `--nonvolatile-locals` keeps the guest registers in C locals, written back
  to the register file only where they changed and something reads them
  (`ps3recomp/docs/PPU_RECOMP.md`); the port is tuned for it.
- The three `--hook`s are required: those functions are supplied natively
  (the garbage collector and its reachability pass, `src/patches/gc.cpp` and
  `src/patches/gc_native.cpp`; the collision test's timing wrapper,
  `src/cpu/hot.cpp`) and the lifted bodies are emitted as
  `func_<addr>_lifted`. A lift without them fails to link.

The lift takes a few minutes and writes about 600 MB of C++ in 14 files,
which the build compiles as they are (`DOD3_LIFT_PARTS`, below, can cut
them smaller). Keep the lifter's own cut (`--chunk-lines`, 600,000 lines): the
native bodies' `tools/gen.py` reads the 14 files by number. `recompiled_101/`
is not in git.

## Lifting the SPU programs

```sh
tools/lift_spu.sh
```

extracts the SPU programs embedded in `elf/EBOOT_101.ELF` (the SPURS tasks,
the raw ShaderPatching job, MultiStream and its DSP plugins) and lifts them
into `spu/`, with the native fast paths hooked in (`--native-hook`). It also
writes the stand-in MP3 decoder image (`tools/make_spu_overlays.py`). Lifts
already in `spu/` are kept, so a second run only redoes what changed.

Six of the images, the physics tasks, are also compiled a second time by
whole functions, with the SPU's registers in C locals (`--regions`,
`ps3recomp/tools/spu_regions.py`): a `spu_regions.c` beside each one's
`spu_recomp.c`, which CMake builds with AVX2 and FMA. The lifted code calls
into it where a compiled function starts, and runs by itself on a processor
without those instructions, in a NoAVX2 build, or with `PS3_SPU_REGIONS=0`.

## Compiling

Windows (from a plain command prompt; the script finds Visual Studio, LLVM,
CMake and vcpkg):

```bat
tools\build_win.bat            rem configure + build into build
tools\build_win.bat build      rem build only
```

The default build needs a CPU with AVX2 (`DOD3_X86_LEVEL`, below). For one
without it, set the level before configuring (`all` or `configure`; `build`
alone keeps the folder's):

```bat
set DOD3_X86_LEVEL=x86-64-v2
tools\build_win.bat
```

That is the NoAVX2 build (below), the level the releases' second download is
made at. The build folder keeps the level until it is given another:
`set DOD3_X86_LEVEL=x86-64-v3` goes back to the default. Any other level
clang knows is passed on as it is (`sandybridge`, say, for a CPU with AVX but
no AVX2); only x86-64-v2 and x86-64-v3 are built and tested for releases, and
only they check the processor at start. With CMake run directly, as below,
the same is `-DDOD3_X86_LEVEL=x86-64-v2`.

Or run CMake yourself from a "x64 Native Tools" prompt:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
      -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake
cmake --build build
```

vcpkg's toolchain file reads `vcpkg.json` (its manifest mode): at the first
configure it builds zlib and SDL3 as the manifest pins them -- zlib 1.3.2
with vcpkg's fixes, SDL 3.4.22 -- into `build\vcpkg_installed`, and the
build copies `z.dll` and `SDL3.dll` beside `dod3.exe` (zlib's DLL was
`zlib1.dll` up to zlib 1.3.1; it is `z.dll` in 1.3.2). Libraries
installed in vcpkg itself (`vcpkg install zlib:x64-windows`) are not used.
To move to newer versions, change the `baseline` commit in `vcpkg.json` (and
its `overrides`: zlib is held at 1.3.2, because zlib 1.4 renames the Windows
DLL once more, to `libz.dll`, which `tools/package_win.sh`, the updater's
list of obsolete files and the releases' file list would have to follow).

Which LLVM: `tools\build_win.bat` takes the first `clang-cl.exe` on `PATH`,
then the one in `C:\Program Files\LLVM`. It does not have to be an installed
LLVM: an LLVM release unpacked into a folder of its own works as well
(7-Zip opens the official `LLVM-<version>-win64.exe`; the toolkit's
`.github/workflows/windows.yml` has the version CI uses and its SHA-256).
Put that folder's `bin` first on `PATH` in the command prompt before
`tools\build_win.bat`, or, with CMake run directly, give
`-DCMAKE_C_COMPILER` and `-DCMAKE_CXX_COMPILER` the full path of its
`clang-cl.exe`; CMake takes `lld-link` and the other LLVM tools from beside
it. A build folder belongs to the compiler it was configured with: for
another one use a new folder, or delete `CMakeCache.txt` and configure
again (everything is compiled again). Between 22.1.2 and 22.1.8 the
compiler's output for the whole program is the same, byte for byte.

Which Visual Studio: a release is built with Visual Studio 2022's compiler
toolset (the Build Tools are enough), because `tools/package_win.sh` ships
that one's Visual C++ runtime (`Microsoft.VC143.CRT`) beside `dod3.exe`, and
nothing in the package may have been built with a newer toolset than the
runtime it runs on. Three things have to agree:

- the toolset `dod3.exe` is compiled against. `tools\build_win.bat` takes
  the newest Visual Studio installed; where a newer one than 2022 is
  installed as well, `set DOD3_VS_PATH=<Visual Studio 2022's folder>` (the
  folder that holds `VC\Auxiliary\Build`) before it. With CMake run
  directly it is the prompt you start from.
- the toolset vcpkg compiles zlib and SDL3 with. By itself vcpkg takes the
  newest Visual Studio whatever the prompt; the environment variable
  `VCPKG_VISUAL_STUDIO_PATH=<a Visual Studio's folder>` names another.
  `tools\build_win.bat` sets it to the one it builds with; set it yourself
  when you run CMake directly.
- the runtime in the package, which `tools/package_win.sh` takes from the
  Visual Studio 2022 installation.

A package can be checked afterwards: the linker version in `z.dll`'s and
`SDL3.dll`'s headers (`dumpbin /headers`, "linker version") must not be
above the version of the `vcruntime140.dll` beside them.

A build folder first configured before 0.7.2 is in vcpkg's other mode, with
the libraries installed in vcpkg itself in its cache, and vcpkg does not let
a folder change modes: `tools\build_win.bat` stops there with vcpkg's
message (it passes `-DVCPKG_MANIFEST_MODE=ON`; without that switch such a
folder would go on using the old libraries). Delete the folder's
`CMakeCache.txt` -- the objects can stay -- and configure again, with the
options the cache held given again (`DOD3_X86_LEVEL`,
`PS3RECOMP_DLSS_SDK`). The libraries' headers are in another folder now, so
everything is compiled once more.

macOS:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Linux (in the distrobox on a Deck: `distrobox enter dod3-build` first):

```sh
CC=clang CXX=clang++ cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j4
```

The renderer there is the draw engine over Vulkan 1.3 (ps3recomp's
`rsx_vulkan_engine.c`, which Windows runs with `RSX_BACKEND=vulkan`) in an
SDL3 window, and the setup's window is SDL3 too (`src/ui/ui_linux.cpp`); the
configure step stops if glslang is missing, as there would be no shaders.
Each lifted unit takes several GB of memory to compile at `-O3`: on a 16 GB
machine (a Steam Deck) build with `-j4` or fewer.

### The NoAVX2 build

Releases have a second Windows download, `...-win64-NoAVX2.zip`, and a
second Linux one, `...-linux-x86_64-NoAVX2.tar.gz`. They are for processors
without AVX2 (x86-64-v2: SSE4.2 and POPCNT). To make one, configure a build
folder of its own with `-DDOD3_X86_LEVEL=x86-64-v2`:

- the lifted PPU code is built for x86-64-v2. Every PowerPC `fmadd` becomes a
  call to the C runtime's `fma()`, which uses the processor's FMA instruction
  where it has one and an exact software routine where it does not. The
  AltiVec helpers in `ppu_vmx.h` keep their vector forms with SSE4.1 alone:
  the fused multiply-adds are worked out exactly in double precision, and
  only the shifts by a count per lane are done a lane at a time;
- the SPU code is built without `-mfma`. The SPU regions
  (`ps3recomp/tools/spu_regions.py`, AVX2 and FMA) are built as stubs, so the
  lifted SPU code runs in their place;
- the toolkit's runtime and renderer stay at SSE4.1 (the Windows build for
  AVX2 processors compiles them, and the SPU code, at the lifted code's
  level: ps3recomp's `PS3RECOMP_X86_LEVEL`). Either way the port's own
  sources are built at SSE4.1, so the check of the processor at start runs
  on any;
- the version says "NoAVX2" (launcher, log, file properties), and the
  in-place updater fetches the `-win64-NoAVX2.zip` download;
- `tools/package_win.sh` and `tools/package_linux.sh` read the level from
  the build folder, name the package `-NoAVX2`, and run
  `tools/check_noavx2.sh` on the program first. That script fails if the
  program holds an FMA, AVX2, BMI2 or other VEX instruction outside code
  that checks the processor before using it.

The normal (x86-64-v3) program checks the processor before any of its own
code runs. On a processor without AVX2 it says which download is needed and
stops, so it never crashes with an illegal instruction.

### Native bodies (the decomp)

Some of the game's hottest functions have hand-written C++ bodies that do
exactly what the lifted code does, only faster: the
[dod3-decomp](https://github.com/soyjxck/dod3-decomp) repository (MIT), in
this one as the `decomp/` submodule. 0.7.3 builds 250 of them; the
repository has a few more, marked `state=wip`, that are left out until they
have been through the in-game check. The releases are built with them, on
every platform: on a Steam Deck they take the chapter 1 battle from about 72
to about 114 frames a second uncapped, and the Linux NoAVX2 build from 52.6
(0.7.2) to about 88. A build has them whenever the submodule is checked out
(`DOD3_DECOMP`, on by default then); a build that has them runs the lifted
bodies instead with `DOD3_DECOMP=lifted` in the environment, so no second
build is needed to compare the two. `-DDOD3_DECOMP=OFF` builds without
them, as does a clone without the submodule:

```sh
git submodule update --init decomp      # once, if the clone was not recursive
```

Each configure runs the submodule's `tools/gen.py` (Python 3, some 20 s):
it reads `RECOMP_DIR` and writes the lift with the hooked functions renamed
to `<build>/recompiled_hooked` (about 600 MB), which that build compiles,
and the hooks and the check's copies of lifted bodies to `decomp/src/gen`
(ignored by git there). Configure again after adding a body or changing a
`// D3FN` line. The bodies' own README has the rest, and DEBUGGING.md the
`DOD3_DECOMP=check` mode that compares every call with the lifted body
while the game runs. A console build leaves the check's copies out
(`DOD3_DECOMP_CHECK`, off on a console: gen.py `--no-check`): they reach the
trampoline as a C++ thread-local of another unit, which the PlayStation 5's
link cannot resolve. The other modes are there.

By hand, for another checkout of the decomp: run its `tools/gen.py` with
`D3_LIFT=<the lift> D3_LIFT_OUT=<a new folder>`, then configure with
`-DRECOMP_DIR=<that folder> -DDOD3_DECOMP=OFF -DDOD3_DECOMP_DIR=<the checkout>/src`.
A folder configured that way that is to go back to the submodule needs
`-DDOD3_DECOMP=ON -DDOD3_DECOMP_DIR=` and `RECOMP_DIR` at the lift itself.

### Build folders

A build folder is configured once and then built in again and again:
ninja compiles only what changed since its last build, where a new folder
compiles all of it, some 600 MB of lifted C++ included. Keep one folder for
each configuration:

| Folder | Configuration |
|---|---|
| `build` | the normal build (x86-64-v3, the native bodies in: the defaults) |
| `build-noavx2` | the NoAVX2 build, `-DDOD3_X86_LEVEL=x86-64-v2` ([above](#the-noavx2-build)) |
| `build-ps5`, `build-hosttest` | the console builds ([CONSOLES.md](CONSOLES.md)) |

A folder belongs to the source tree it was configured from (CMake keeps
its path), to its compiler, its toolkit checkout and its lift: change one of
them and everything is compiled again. So another branch is built in the
folder's own tree, checked out there, not in a new tree; with `git
worktree`, keep a tree for the purpose:

```sh
git -C <tree> switch --detach <branch>    # --detach: the branch may be checked out in another worktree
git -C <tree> submodule update            # the toolkit and the native bodies the branch names
cmake --build <folder>                    # or: python tools/build_mem.py <folder> (below)
```

Only the files the branch changed are compiled (and once more on the way
back). A folder configured with `PS3RECOMP_DIR` at a toolkit checkout of
its own needs that one moved to the commit the branch's `ps3recomp`
submodule names. A fresh lift into the folder's `RECOMP_DIR` is seen by the
next build, which runs the configure step again by itself.

The desktop folders and the console folders want trees of their own: the
configure step writes the native bodies' generated files into its tree
(`decomp/src/gen`), the check's copies included on a desktop and left out
on a console (`DOD3_DECOMP_CHECK`), so a desktop folder and a console
folder on one tree would keep rewriting each other's files and compiling
them again. The normal and the NoAVX2 folder can share a tree, as can the
two console folders, while they build the same lift.

### Build time and options

A clean build compiles about 630 objects. Nearly all of the time and memory
goes to the lifted code: the lifter writes 14 files of 35 to 50 MB, each
compiled whole by default. `DOD3_LIFT_PARTS=4` compiles each as four pieces,
56 translation units of 6 to 13 MB. Measured with clang-cl 22 (`/O2`,
x86-64-v3) on a 24-core machine:

| Objects | Peak memory each | Time each |
|---|---|---|
| a whole lifted file (the default) | about 2.2 GB | 1.5 to 3 minutes |
| a piece of one (`DOD3_LIFT_PARTS=4`) | 0.55 to 0.8 GB | 20 to 60 s |
| a lifted SPU image, a copy for the decomp's check | about 1 to 1.2 GB | 25 to 30 s |
| the rest (port, runtime, native bodies) | 0.15 GB on average, 0.8 at most | a few seconds |

The pieces cost less in all, not only at once: the four of
`ppu_recomp_001.cpp` took 100 s of processor time together, the whole file
151 s, each compiled alone. And they fit many at a time into the memory
that held two whole files: twelve in about 9 GB. A clean build with
`tools/build_mem.py` (below) took 8.5 minutes there with 11 to 13 GB of
memory free, where the whole files had taken 20 to 25. The default stays
the whole files, as every release has been built: a timed comparison of the
two found no difference in speed within its noise (about 5 %), which is not
proof there is none. What saves the most time is building in the same
folder again (above): only what changed is compiled. `DOD3_LIFT_PARTS=8` takes
0.4 to 0.55 GB a piece, for a machine with little memory; on this one it
built no faster than 4. A header every lifted unit includes
(`ppu_recomp.h`, `ppu_vm_fast.h`) rebuilds all of them; a new native body
only the piece that holds the function gen.py renames.

`cmake --build` (ninja) starts as many compiles as the processor has
threads, which on a machine with many threads is more memory than it has
once the lifted code is reached. Give it fewer, about one for each GB of
free memory (`cmake --build <folder> -j 8`), or use `python
tools/build_mem.py <folder> [target ...]`: the same build in steps, each
with as many compiles at once as the memory available when it starts
allows; it waits while there is too little, and when memory runs out
during a step it stops that step (what was compiled stays) and goes on
with fewer. Its first lines say what it can be told. On Windows run it
from the Visual Studio prompt the folder was configured in.

A build folder keeps `RECOMP_DIR` in its cache, so one
configured for the other version must be removed, or given `-DRECOMP_DIR=`
explicitly (the scripts do); CMake refuses a lift that is not the version's.
CMake options:

| Option | Default | |
|---|---|---|
| `DOD3_EBOOT` | 101 | the version the lift is from. 100 builds the disc version instead (`elf/EBOOT.ELF`, `recompiled/`, `src/cpu/eboot.h`'s other column); kept for comparison, not maintained |
| `RECOMP_DIR` | `recompiled_101` | the lifted PPU C++ |
| `SPU_DIR` | `spu` | the lifted SPU images (`tools/lift_spu.sh` writes them there); `PORT_ENABLE_SPU=OFF` builds without them |
| `PS3RECOMP_DIR` | `ps3recomp` | the toolkit checkout: the submodule, or another one |
| `DOD3_X86_LEVEL` | x86-64-v3 | the lifted code's x86 level (clang-cl, and clang on Linux). The default needs AVX2, FMA and BMI2. `x86-64-v2` makes the NoAVX2 build (above). The executable checks for its level before anything else runs. `tools\build_win.bat` passes it from the environment variable of the same name |
| `PS3RECOMP_DLSS_SDK` | unset | a checkout of [NVIDIA's DLSS SDK](https://github.com/NVIDIA/DLSS): builds the Upscaling setting's DLSS (Windows). Give it the SDK's `DLSS` folder; `tools\build_win.bat` takes it from the environment variable of the same name. NVIDIA's licence does not let the SDK be kept in this repository; without it the build has every other upscaler, the launcher does not offer DLSS, and the renderer says so if DLSS is asked for |
| `PS3RECOMP_STREAMLINE_SDK` | unset | [NVIDIA's Streamline SDK](https://github.com/NVIDIA-RTX/Streamline) (2.14 or later): builds DLSS Frame Generation and NVIDIA Reflex (Windows). Its headers are compiled in (MIT); nothing is linked, and `sl.interposer.dll` is loaded at run time from beside the executable once NVIDIA's signature on it checks out. Without it the launcher offers neither and the renderer says so if they are asked for. `tools/package_win.sh` takes the plugins and `nvngx_dlssg.dll` from the SDK's `bin/x64` |
| `DOD3_INLINE_VM` | ON | inline the guest-memory fast path into the lifted code |
| `DOD3_SYMBOLS` | ON | Windows: `/Z7` on the port's and the runtime's sources, `/DEBUG` at link, for the profiler and the crash handler |
| `DOD3_CONSOLE` | OFF | Windows: link as a console program |
| `DOD3_FW_LIBSRE` | OFF | also build the console's own SPURS queue routines, lifted from `LIBSRE_PRX` (`tools/gen_libsre.py`), to compare the port's with (`DOD3_LIBSRE_CHECK=1`). Holds firmware code: not for a release |
| `LIBSRE_PRX` | the submodule's | the decrypted `libsre.prx` for `DOD3_FW_LIBSRE` |
| `DOD3_RECOMP_OPT` | empty | clang-cl: extra compile options for the lifted PPU code alone, for an experiment in a build folder of its own (`-DDOD3_RECOMP_OPT=/clang:-O3`) |
| `DOD3_DECOMP` | ON with the `decomp/` submodule checked out | the native bodies of the `decomp/` submodule, generated into the build folder at configure time ([above](#native-bodies-the-decomp)) |
| `DOD3_DECOMP_CHECK` | ON; OFF on a console | with `DOD3_DECOMP`: the check's copies of lifted bodies, for `DOD3_DECOMP=check` |
| `DOD3_LIFT_PARTS` | 1 | each lifted file is compiled as this many translation units (`tools/split_lift.py`, at configure time, into `<build>/recompiled_parts`); 1 compiles the files as the lifter wrote them (above) |
| `DOD3_DECOMP_DIR` | empty | the same by hand: the `src` folder of a dod3-decomp checkout after its `tools/gen.py`, with `RECOMP_DIR` at the lift that wrote (`src/cpu/decomp.h`). Empty: none, and nothing of it in the build |
| `DOD3_PGO` | empty | profile-guided optimisation of the lifted code alone, in a build folder of its own: `generate` instruments it (the game then writes the profile named by `LLVM_PROFILE_FILE` every 30 s and on exit), `use:<profdata>` compiles it on a merged profile (`llvm-profdata merge -o lifted.profdata *.profraw`) |

The replay tool (`rsx_replay`, for the rendering regression) is not part of
the default target: `cmake --build build --target rsx_replay`, or
`tools\build_win.bat build rsx_replay`.

A games console is another build of the same tree (a PlayStation 5 homebrew
title, and a console's rules on Linux to debug it under):
[CONSOLES.md](CONSOLES.md). So is Android: [ANDROID.md](ANDROID.md).

## Running

With no arguments, `dod3` runs the game installed next to it (the release
layout: `game/`, `elf/`, `dod3.ini`, `gamedata/`, `cache/` beside the
executable), and opens the installer when it is not installed yet.
`DOD3_INSTALL_BASE=<dir>` points that at another folder -- the repository
root, for a developer tree:

```sh
DOD3_INSTALL_BASE=. build/dod3
```

The developer form takes the executable to run, with the environment it
needs:

```sh
PS3_TITLE="Drakengard 3" PS3_VFS_ROOT=game/disc DOD3_FPS=60 build/dod3 elf/EBOOT_101.ELF
tools/run_timed.sh 120 out/run.log        # a bounded run with a log
```

`dod3.ini` is read from the executable's folder (CMake copies the
repository's once into the build folder) or the current one; a variable set
in the environment wins over it.

## Releases

A release is built with the native bodies (`-DDOD3_DECOMP=ON`, above) on
every platform. Each packaging script takes the build folder as it was
configured, so give it one configured with that option.

- Windows: `bash tools/package_win.sh <version> [build folder]` zips
  `build/dod3.exe` with the DLLs it needs, the default settings as `dod3.default.ini` (`dod3.exe` copies
  them to `dod3.ini` when there is none, so a release unpacked over an older
  one keeps the player's settings), `recomplauncher.json`, the shader cache
  (`shaders/dxbc` as `cache/dxbc`), the port's own shader, the controller
  mappings, the photo mode's placeholder logo, the player guide and the
  licences into `dist/`. The zip's name ends in `-win64.zip`: the
  built-in updater of 0.5.0 and later looks for that ending, and RecompLauncher
  and Quiver Launcher read `win64` as Windows on x64.
  The upscalers' libraries go in with their licence texts when they are
  there: AMD's and Intel's from the build folder (or `DOD3_UPSCALER_DLLS`),
  NVIDIA's from the SDK the build was configured with (`DOD3_SHIP_DLSS=0`
  leaves it out). The script says which the package has.
- macOS: `tools/build_mac_deps.sh` once (SDL3, glslang, SPIRV-Cross built for
  the deployment target), then `tools/package_mac.sh <version>` builds its own
  release tree and makes the signed `.app`.
- Linux: `bash tools/package_linux.sh <version> [build folder]` packs
  `build-linux/dod3` with the default settings as `dod3.default.ini`,
  `recomplauncher.json`, the port's own shader, the controller mappings, the
  player guide and the licences into
  `dist/dod3-recomp-<version>-linux-x86_64.tar.gz`, and refuses an executable
  that needs a library beyond glibc, libstdc++ and zlib (SDL3, glslang and
  SPIRV-Tools are linked in: the build folder must be configured with
  `-DDOD3_SDL3_STATIC=ON`), printing the oldest glibc it runs on.
  It also ships the shader cache, `cache/spirv`: every shader of the whole
  game already translated to SPIR-V, so a player's machine does not
  translate them while playing (about 30 ms each on a Steam Deck, a hitch
  each the first time). Make it with the build being packaged and the
  maintainers' guest list (docs/TECHNICAL.md), which stays outside the
  repository: `bash tools/spirv_cache_linux.sh <build folder> <guest list
  folder> <out folder>` (about 25 s), then package with
  `DOD3_SPIRV_CACHE=<out folder>`. The script refuses files made by another
  translator than the source's (the key is a hash of ps3recomp's
  `rsx_shader_spirv.cpp` and `.h`, so a cache stays valid across builds that
  leave them alone); `DOD3_SPIRV_CACHE=none` packages a test build without
  one.

- Android: `tools/package_android.sh --release [build folder]` makes
  `dist/dod3-recomp-<version>-android-arm64.apk`, signed with the release
  key ([ANDROID.md](ANDROID.md)).
- PlayStation 5: `tools/package_ps5.sh [build folder] [out folder]` links
  the title and lays out its folder, `PPSA93100`
  ([CONSOLES.md](CONSOLES.md#playstation-5)); the download,
  `dod3-recomp-<version>-ps5.zip`, is that folder zipped, `PPSA93100/` at
  its top. It is under the GPL as a whole
  ([THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md#the-playstation-5-title)).

`<version>` is the release's tag, such as `v0.7.3-alpha`. A NoAVX2 build
folder gives the `-NoAVX2` package (above). None of them packages anything
of the game's, and each refuses a build that holds firmware code.

## Regenerating the committed tables

| File | Tool |
|---|---|
| `src/patches/menu_patch_data_101.h` | `python tools/menu_patch.py --eboot=101 --header=src/patches/menu_patch_data_101.h` (`src/patches/menu_patch_data.h` without `--eboot`, for 1.00) |
| `src/apu/mp3dec_tables.h` | `python tools/gen_mp3_tables.py <minimp3.h> > src/apu/mp3dec_tables.h` |
| `src/apu/mp3_standin.h` | `tools/lift_spu.sh` (through `tools/make_spu_overlays.py standin`) |
| `src/res/app.ico` | `python tools/make_icon.py src/res/app.ico` |
| `src/ui/link_icons.h` | `python tools/make_link_icons.py` (the launcher's GitHub and Ko-fi icons, from `src/res/icons/*.svg`) |
| `lang/dod3.pot`, `lang/*.po` | `python tools/lang.py update` after a change to the launcher's or the setup's strings ([TRANSLATING.md](TRANSLATING.md)) |
| `shaders/override/a3e8d0b0476b7c09.hlsl` | `python tools/make_postfx_override.py <translation.hlsl>`, when the shader decompiler's output changes |
| `shaders/dxbc` | `python tools/shader_cache.py` (its header has the steps), when the shader decompilers change ([TECHNICAL.md](TECHNICAL.md)) |
| `src/res/prompts/*.png` | `python tools/prompt_atlas.py --font Roboto-Bold.ttf` (the button-prompt atlases and the sheet of key caps the keyboard's is made from; the build embeds them as `gen/prompts_data.h`) |
| `src/res/prompts/words_*.png` | `python tools/prompt_words.py --font Macondo-Regular.ttf` (the prompts the game keeps as words, "Press the START Button" and "Press START to Skip", with each pad's name for the button) |
| `src/patches/collision_native.cpp` | `python tools/lift_native.py <lift>/ppu_recomp_010.cpp func_00272E58 --name dod3_collision_native --inline-zero func_00252A70 -o src/patches/collision_native.cpp`, from a lift made with `PPU_NV_DIRTY=0` in the environment into a folder of its own (`-o <lift>/`): the tool reads the form in which every register is written back at every call, not the one the game is built from. The lifted body may be in another unit (`grep -l func_00272E58_lifted <lift>/*.cpp`) |
