#!/bin/bash
# Build the PlayStation 4 title: the folder the installer packs together with
# the game, and a package of the title alone.
#
#   bash tools/package_ps4.sh [build folder] [out folder]
#
# The build folder (default build-ps4-game) is configured here with
# ps3recomp/cmake/toolchains/ps4.cmake and built two jobs at a time (a lifted
# unit takes about 2.5 GB of memory and four to eight minutes): the game's
# code linked by ps4-kit's recipe with the runtime and the Vulkan driver, and
# eboot.bin made of it. What comes out:
#
#   <out>/title/                         the title, nothing from the game:
#     eboot.bin, sce_sys/, sce_module/     the program, its icon, its modules
#     dod3.default.ini                     the settings it starts with
#                                          (src/os/console/dod3.ini); the first
#                                          start makes /data/dod3/dod3.ini of it
#     shaders/override/                    the port's own post-processing shader
#     LICENSE*.txt, THIRD_PARTY_NOTICES.md
#   <out>/IV0000-<title id>_00-DRAKENGARD3RECOM.pkg
#                                        (the content id the installer's
#                                        package of the title with the game
#                                        in it has too: either installs over
#                                        the other)
#                                        the same as a package: the port alone.
#                                        It reads the game from /data/dod3 (put
#                                        there once: dod3_console_package
#                                        ps4-folder), and a newer one installs
#                                        over it without touching the game, the
#                                        settings or the saves.
#
# The other way: one package with the game packed in, made from <out>/title
# and an installed game by the installer (dod3_console_package ps4,
# src/install/package_ps4.cpp): docs/CONSOLES.md. <build folder>/dod3 is the
# linked program: keep it, a crash log's addresses are named against it.
#
# The toolchain is ps3recomp/tools/ps4/setup.sh's (ps3recomp/docs/PS4.md).
# Start-up code and link stubs come from the OpenOrbis toolchain (GPL-3.0):
# this script makes a title for a console of your own.
#
#   RECOMP_DIR, SPU_DIR    the lifted code, as any other build (docs/BUILDING.md)
#   DOD3_DECOMP_DIR        native bodies for hooked lifted functions (CMakeLists.txt)
#   DOD3_PS4_FLEXIBLE_MB   the title's flexible memory in MiB, asked for in the
#                          program (default: the system's; docs/CONSOLES.md)
#   DOD3_PS4_TITLE_ID      the title id (default DRAK30001)
#   DOD3_PS4_VERSION       the package's version, XX.YY (default 00.01)
#   JOBS_GAME              parallel jobs (default 2)
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
source "$root/ps3recomp/tools/ps4/env.sh"
build=${1:-build-ps4-game}
out=${2:-dist/ps4}
jobs=${JOBS_GAME:-2}
title_id=${DOD3_PS4_TITLE_ID:-DRAK30001}
version=${DOD3_PS4_VERSION:-00.01}
mkdir -p "$build" "$out"
build=$(cd "$build" && pwd)
out=$(cd "$out" && pwd)
# the compiler's and the package tool's temporary files beside the build, not in the system's folder
export TMPDIR="$build/tmp"
mkdir -p "$TMPDIR"

python=python3
[ -x "$root/.venv/bin/python" ] && python="$root/.venv/bin/python"
# the home screen's icon: the port's own (docs/images/icon.png, as the
# PlayStation 5 title has it), 512 pixels square; drawn by tools/ps4_icon.py
# where Pillow is not there to scale it
if "$python" -c "import PIL" 2> /dev/null && [ -f "$root/docs/images/icon.png" ]; then
    "$python" -I - "$root/docs/images/icon.png" "$build/icon0.png" << 'PY'
import sys
from PIL import Image
Image.open(sys.argv[1]).convert("RGB").resize((512, 512), Image.LANCZOS).save(sys.argv[2])
PY
else
    "$python" -I "$root/tools/ps4_icon.py" "$build/icon0.png" > /dev/null
fi

args=(-DCMAKE_TOOLCHAIN_FILE="$root/ps3recomp/cmake/toolchains/ps4.cmake" -DCMAKE_BUILD_TYPE=Release
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DDOD3_PS4_ICON="$build/icon0.png"
      -DDOD3_PS4_TITLE_ID="$title_id" -DDOD3_PS4_VERSION="$version")
[ -n "${RECOMP_DIR:-}" ] && args+=(-DRECOMP_DIR="$RECOMP_DIR")
[ -n "${SPU_DIR:-}" ] && args+=(-DSPU_DIR="$SPU_DIR")
[ -n "${DOD3_DECOMP_DIR:-}" ] && args+=(-DDOD3_DECOMP_DIR="$DOD3_DECOMP_DIR")
# (always passed, so that a run without it takes back an earlier run's)
args+=(-DDOD3_PS4_FLEXIBLE_MB="${DOD3_PS4_FLEXIBLE_MB:-}")
env -u CFLAGS -u CXXFLAGS -u CPPFLAGS -u LDFLAGS -u LIBS \
    cmake -S "$root" -B "$build" -G Ninja "${args[@]}" > "$build/configure.log" 2>&1 ||
    { grep -B2 -A12 "CMake Error" "$build/configure.log" | head -60 >&2; exit 1; }

ninja -C "$build" -j "$jobs" dod3_eboot > "$build/build.log" 2>&1 ||
    { grep -E "^FAILED|rror:|undefined symbol|check-oelf" "$build/build.log" | cut -c1-300 | head -40 >&2
      echo "the build failed ($build/build.log)" >&2; exit 1; }
# (the layout check's line; none when nothing had to be built again)
{ grep -h "check-oelf" "$build/build.log" || true; } | sed 's/^-- //' | cut -c1-200
# No instruction the console's processor lacks (FMA, AVX2, BMI2, AVX-512, XOP):
# one would stop the title the first time it is reached.
bash "$root/ps3recomp/tools/ps4/check_isa.sh" "$build/dod3" > "$build/check_isa.log" 2>&1 ||
    { cat "$build/check_isa.log" >&2; exit 1; }
tail -1 "$build/check_isa.log"
# No firmware code in the program (as the other packaging scripts check).
if grep -qa 'spu_ovl_mp3_1A900' "$build/dod3"; then
    echo "package_ps4: this build holds the firmware's MP3 decoder; run tools/lift_spu.sh without DOD3_FW_MP3 and build again" >&2; exit 1
fi
if grep -qaF "holds libsre's own queue routines" "$build/dod3"; then
    echo "package_ps4: this build holds libsre's queue routines; configure with -DDOD3_FW_LIBSRE=OFF and build again" >&2; exit 1
fi

# What the game reads from beside itself.
beside="$build/beside"
rm -rf "$beside"
mkdir -p "$beside/shaders"
# The settings ship as dod3.default.ini: the first start makes dod3.ini from
# it in /data/dod3, and a new package never brings a dod3.ini that would
# stand for the player's own.
cp "$root/src/os/console/dod3.ini" "$beside/dod3.default.ini"
cp -r "$root/shaders/override" "$beside/shaders/override"
cp "$root/LICENSE" "$beside/LICENSE.txt"
cp "$root/THIRD_PARTY_NOTICES.md" "$beside/THIRD_PARTY_NOTICES.md"
cp "$root/ps3recomp/LICENSE" "$beside/LICENSE-ps3recomp.txt"

# (the package tool is a .NET program, which does not start with its
# temporary folder on a Windows drive seen through WSL)
unset TMPDIR
bash "$root/ps3recomp/tools/ps4/title/package.sh" --eboot "$build/dod3_eboot/eboot.bin" \
    --title-id "$title_id" --name "Drakengard 3 Recompiled" --version "$version" --label "Drakengard 3 Recompiled" \
    --icon "$build/icon0.png" --add "$beside" --work "$build/pkgwork" --out "$out" --keep-title "$out/title"
( cd "$out/title" && find . -type f | sort | sed 's|^\./||' | tr '\n' ' ' ); echo
# The port alone: nothing the player keeps (settings, saves) and nothing of
# the game, so that a new package of the port is safe to install over the old.
for bad in dod3.ini gamedata savedata game elf EBOOT_101.ELF guest_programs.bin; do
    if find "$out/title" -iname "$bad" | grep -q .; then
        echo "package_ps4: $bad in the title; the package must hold the port alone" >&2; exit 1
    fi
done
ls -la "$build/dod3"
