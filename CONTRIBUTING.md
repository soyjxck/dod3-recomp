# Contributing

Start with [docs/BUILDING.md](docs/BUILDING.md) to get a build, then
[docs/TECHNICAL.md](docs/TECHNICAL.md) for how the port works and
[docs/DEBUGGING.md](docs/DEBUGGING.md) for the switches and the regression
tests.

## The three repositories

- This repository holds the port: `src/`, `tools/`, the docs.
- `ps3recomp/` is a submodule: the [soyjxck/ps3recomp](https://github.com/soyjxck/ps3recomp)
  fork of the toolkit (branch `master`), where the runtime, the HLE
  libraries and the RSX engine live. Changes there go to the fork first;
  fixes of general use are offered upstream as single-change pull requests
  from `pr/*` branches of the fork.
- `decomp/` is a submodule: the [soyjxck/dod3-decomp](https://github.com/soyjxck/dod3-decomp)
  repository, the native bodies (hand-written versions of lifted
  functions, built in with `-DDOD3_DECOMP=ON`). A new body or a fix to one
  goes there, with that repository's own CONTRIBUTING.md; the hook and the
  check that run them (`src/cpu/decomp.*`) are here.
- A change that spans two: commit and push the submodule's repository
  first, then commit the new submodule pointer here together with the
  port's change.

## The tree

One folder per module under `src/`; a file includes another by its module
path (`#include "install/pkg.h"`).

| Folder | What is in it |
|---|---|
| `src/main.cpp`, `src/util.*`, `src/lang.*` | the runner (boot, the frame clock, the settings file), the helpers every module shares, and the launcher's and the setup's text in the player's language (`lang.*`: `tr()`) |
| `src/cpu/` | the lifted code's glue: the guest memory base and tail-call trampoline (`ppu.h`), every address the port knows per EBOOT version (`eboot.h`), the timing wrappers and cycle counter, the SPU fast-path check mode, what a replaced script native needs of the UnrealScript VM (`uscript.h`), and the native bodies' hook, check and clock (`decomp.*`, `decomp_overlay.h`) |
| `src/input/` | the camera stick on its way to the game (its speed at any frame rate, the mouse as the camera), the keyboard and mouse as the pad, and the free camera (`freecam.cpp`) |
| `src/kernel/` | the port's own HLE: its handler registration, the SPURS queue and the LFQueue's push written out (`spurs_queue.cpp`, `spurs_lfqueue.cpp`), the installed DLC, the mods' files (`mods.cpp`), RecompLauncher's achievements (`achievements.cpp`) |
| `src/patches/` | the game's own code done natively: the garbage collector and its reachability pass, the Edge zlib inflate, ShaderPatching's LZF loops (`spu_hooks.c`), the settings-menu patch and the engine's graphics switches; and the button prompts in other pads' glyphs (`prompts.cpp`) |
| `src/apu/` | audio: MultiStream's MP3 decoder and DSP biquads, natively |
| `src/photomode/` | the photo mode: its post-processing, Zero's pose and face, the reader of the face poses in the player's game files |
| `src/install/` | the installer's core: disc, package and zip reading, SELF decryption, the keys, installing, switching and removing mods; the device setup's scan of a folder (`scan.*`), the sources it reads through (`source.*`) and what each platform supplies for it (`device.h`); the launcher's updates from GitHub (`update.*`); a console title with the game in it, as one file or as a folder (`console_package.*`, `package_ps5.cpp`) |
| `src/ui/` | the setup (`wizard.cpp`), the device setup for a pad or a touch screen (`device_setup.cpp`) and the launcher (`launcher.cpp`), Dear ImGui, on shared pieces (`look.*`, `setup_shared.*`) and the window each platform gives them (`ui_win.cpp`, `ui_mac.mm`, `ui_linux.cpp` for Linux and Android, `ui_console.cpp`); reading `dod3.ini` (`ini.*`); the in-game settings pages (`settings_menu.cpp`); the in-game layer with the trophy pop-ups, the performance read-out and the photo mode's panel (`overlay.cpp`, `photomode_ui.cpp`) |
| `src/os/win32/`, `src/os/macos/`, `src/os/linux/`, `src/os/android/`, `src/os/console/` | the platform layers: first-run setup entry, the data folder and the log, the Windows and macOS profilers, AppKit glue; Android's document picker and its Java activity (`src/os/linux/` is Android's entry too); a console's folders, its settings file and its side of the device setup; the desktop's side of the device setup (`device_desktop.cpp`) |
| `src/res/` | the Windows resources (icon and version block), the button-prompt atlases (`prompts/`), the photo mode's placeholder logo and the launcher's link icons (`icons/`, as SVG; `tools/make_link_icons.py` writes `src/ui/link_icons.h` from them) |
| `shaders/` | the shader cache a Windows release ships (`dxbc/`: the bytecode and the pipeline list of a sweep of the whole game; [docs/TECHNICAL.md](docs/TECHNICAL.md)) and the port's own version of the game's post-processing shader (`override/`) |
| `lang/` | the launcher's and the setup's translations: the list of their strings (`dod3.pot`, written by `tools/lang.py update`) and one `.po` per language ([docs/TRANSLATING.md](docs/TRANSLATING.md)) |
| `third_party/` | Dear ImGui, the Inter typeface (`fonts/inter`), the community's controller mappings (`gamecontrollerdb`), the Recomp Achievements library (`rl_achievements`) |
| `tools/` | build, lift, package, capture and regression scripts |
| `decomp/` | the native bodies: the dod3-decomp submodule (above) |
| `recompiled_101/`, `spu/`, `elf/` | generated by the lifter, not in git |

## One branch for every platform

Windows, macOS, Linux, Android and the consoles are built from the same
`main`. Keep platform code behind `#ifdef _WIN32` / `__APPLE__` /
`__linux__` / `__ANDROID__` (Android is `__linux__` too) /
`PS3RECOMP_HOST_CONSOLE`, or in `src/os/`, and keep `src/` building on all
of them: a reference to something that exists only in a
Windows-only file (`rsx_d3d12_engine.c`, `src/os/win32/prof.cpp`, ...) must sit
inside `#ifdef _WIN32`. One unguarded `extern` is enough to break another
platform's link.

Say in the commit message when a change needs a **re-lift** on other
machines: lifter changes, new lift flags or `--hook`s, new `--native-hook`s
in `tools/lift_spu.sh`. `recompiled_101/` and `spu/` are generated and not in
git.

## Before committing

Verify. For rendering and engine changes, the replay regression
(`tools/replay_regress.sh`); for everything else at least one run of the
game that exercises the change, hands-off where possible
(`tools/live_bench.sh`, `tools/autoplay.sh`). Record what you measured in
the commit message: a performance change without numbers is a guess, and a
change that was measured as no gain is worth a line too, so nobody repeats
it.

Commit messages: a short imperative subject, then a body that says why and
gives the measured effect.

## Style

C and C++ follow `.clang-format` (4 spaces, braces on their own line for
functions only, `char* p`, `/* */` comments). Run `clang-format -i` on the
files you touch in `src/`; `third_party/` and the generated
tables (`src/patches/menu_patch_data*.h`, `src/apu/mp3dec_tables.h`,
`src/apu/mp3_standin.h`, `src/ui/link_icons.h`) are not formatted.

Comments describe the code as it is and why it is that way. The history of
how a bug was found belongs in the commit message, not the source.

Python tools take a shebang, a docstring that gives the usage, and
`argparse` for anything beyond a positional argument or two. Shell scripts
are bash, and run under Git Bash on Windows as well as on macOS and Linux.

## What not to commit

Nothing from the game or the PlayStation 3: no executables, packages,
captures of the game's frames or memory, or files derived from them that
contain its data. `.gitignore` covers the usual ones (`game/`, `elf/`,
`out/`, `*.pkg`, `*.iso`, ...); when in doubt, leave it out.
