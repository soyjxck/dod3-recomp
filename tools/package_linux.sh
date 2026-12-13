#!/bin/bash
# Package a Linux release: dist/dod3-recomp-<version>-linux-x86_64.tar.gz, or
# dist/dod3-recomp-<version>-linux-x86_64-NoAVX2.tar.gz from a NoAVX2 build
# (DOD3_X86_LEVEL below x86-64-v3 in the build folder's CMakeCache.txt; its
# program is checked for instructions a processor without AVX2 lacks, with
# tools/check_noavx2.sh)
#
#   bash tools/package_linux.sh <version> [build folder]     (v0.7.1-alpha, say)
#
# Contents: dod3, the default settings (dod3.default.ini), recomplauncher.json,
# the port's own shader (shaders/override), the shader cache (cache/spirv,
# from DOD3_SPIRV_CACHE: the game's shaders translated, as the Windows zip's
# cache/dxbc), the controller mappings, the player guide as README.md, and
# the licences. Nothing else from the game: players
# install their own files with dod3's setup, into the folder the archive
# unpacks to.
#
# glslang and SPIRV-Tools are linked in statically (Ubuntu ships them so),
# and SDL3 too (-DDOD3_SDL3_STATIC=ON: Ubuntu 24.04 has no SDL3, so it is
# built from its sources into a prefix, docs/BUILDING.md); what dod3 needs
# from the system is glibc, libstdc++ and zlib, plus a Vulkan 1.3 driver at
# run time (SDL loads X11 or Wayland, PipeWire, PulseAudio or ALSA, udev and
# the rest itself when they are there).
# The libstdc++ is the system's on purpose: a bundled one older than the
# system's breaks Mesa's drivers, which load into the same process. Build in
# the oldest distribution the release is for (tools: Ubuntu 24.04, glibc 2.39)
# and check build-linux/dod3 is the one you mean to ship. The second argument
# picks another build folder.
set -euo pipefail
cd "$(dirname "$0")/.."
ver=${1:?usage: package_linux.sh <version> [build folder]}
build=${2:-build-linux}
level=$(sed -n 's/^DOD3_X86_LEVEL:[A-Z]*=//p' "$build/CMakeCache.txt" 2>/dev/null | head -1)
kind=
if ! grep -q '^DOD3_X86_LEVEL:' "$build/CMakeCache.txt" 2>/dev/null; then
  echo "package_linux: no DOD3_X86_LEVEL in $build/CMakeCache.txt: not an x86-64 build folder?"; exit 1
elif ! [[ "$level" =~ v3|v4|haswell|skylake|znver ]]; then
  kind=-NoAVX2
  echo "package_linux: a NoAVX2 build (DOD3_X86_LEVEL=$level)"
  bash tools/check_noavx2.sh "$build/dod3"
fi
name=dod3-recomp-$ver-linux-x86_64$kind
out=dist/$name
rm -rf "$out" "dist/$name.tar.gz"
mkdir -p "$out"

cp "$build/dod3" "$out/"
# The default settings as committed (a local dod3.ini may hold your own), as
# dod3.default.ini: dod3 copies them to dod3.ini when there is none, so a
# release unpacked over an older one -- by hand, or by a launcher's update --
# keeps the player's dod3.ini.
git show HEAD:dod3.ini > "$out/dod3.default.ini"
# RecompLauncher's (and Quiver Launcher's) description of the game: how it is
# set up, started and configured. At the top of the archive, beside dod3.
git show HEAD:recomplauncher.json > "$out/recomplauncher.json"
# Our own versions of a few of the title's shaders (Post-Processing
# Quality, High, and HDR: src/main.cpp finds them beside the executable).
mkdir -p "$out/shaders/override"
cp shaders/override/*.hlsl "$out/shaders/override/"
# The controller mappings the pad code reads from beside the executable.
cp third_party/gamecontrollerdb/gamecontrollerdb.txt "$out/"
# The photo mode's placeholder logo, for the player to replace with their own.
cp src/res/photomode_logo.png "$out/"
cp docs/PLAYING.md "$out/README.md"
# The shader cache (cache/spirv beside dod3, where the game keeps its own):
# the whole game's shaders already translated to SPIR-V, so a player's
# machine does not translate them while playing, about 30 ms each on a Steam
# Deck, and pipelines.list, the pipelines the game builds from them while it
# boots. DOD3_SPIRV_CACHE=<folder> made by tools/spirv_cache_linux.sh with this
# build; each file must carry the translator key this source gives
# (ps3recomp's rsx_shader_spirv.cpp and .h), or the game would not use it.
# DOD3_SPIRV_CACHE=none packages without one (a test build).
spv=${DOD3_SPIRV_CACHE:?package_linux: set DOD3_SPIRV_CACHE=<folder> (tools/spirv_cache_linux.sh) or DOD3_SPIRV_CACHE=none}
if [ "$spv" != none ]; then
  id=$({ tr -d '\r' < ps3recomp/libs/video/rsx_shader_spirv.cpp; tr -d '\r' < ps3recomp/libs/video/rsx_shader_spirv.h; } |
       sha256sum | cut -c1-23)
  n=0; stale=0
  for f in "$spv"/*.spv; do
    [ -f "$f" ] || continue
    n=$((n + 1))
    # bytes 20-42 of the header: the translator key (rsx_shader_spirv.cpp, cache_header)
    [ "$(dd if="$f" bs=1 skip=20 count=23 2>/dev/null)" = "$id" ] || stale=$((stale + 1))
  done
  [ "$n" -gt 0 ] || { echo "package_linux: no .spv files in $spv"; exit 1; }
  if [ "$stale" -gt 0 ]; then
    echo "package_linux: $stale of $n files in $spv are for another translator than $id; make the cache again with this build"; exit 1
  fi
  # ... and the list of the pipelines built from them, which the game builds
  # while it boots (ps3recomp's rsx_vulkan_engine.c, the warm-up)
  [ -f "$spv/pipelines.list" ] || { echo "package_linux: no pipelines.list in $spv; make the cache again with tools/spirv_cache_linux.sh"; exit 1; }
  np=$(grep -vc '^#' "$spv/pipelines.list" || true)
  mkdir -p "$out/cache/spirv"
  cp "$spv"/*.spv "$spv/pipelines.list" "$out/cache/spirv/"
  echo "package_linux: shader cache, $n translations (translator $id), $np pipelines listed"
else
  echo "package_linux: no shader cache (DOD3_SPIRV_CACHE=none)"
fi
cp LICENSE "$out/LICENSE.txt"
cp THIRD_PARTY_NOTICES.md "$out/THIRD_PARTY_NOTICES.md"
cp ps3recomp/LICENSE "$out/LICENSE-ps3recomp.txt"
cp third_party/imgui/LICENSE.txt "$out/LICENSE-imgui.txt"
cp third_party/gamecontrollerdb/LICENSE.txt "$out/LICENSE-gamecontrollerdb.txt"
cp third_party/fonts/inter/LICENSE.txt "$out/LICENSE-inter.txt"
cp src/res/icons/LICENSE-octicons.txt "$out/LICENSE-octicons.txt"
cp third_party/rl_achievements/LICENSE "$out/LICENSE-recomp-achievements.txt"
cp third_party/rl_achievements/sdk/third_party/rcheevos/LICENSE "$out/LICENSE-rcheevos.txt"
cp third_party/rl_achievements/sdk/third_party/cjson/LICENSE "$out/LICENSE-cjson.txt"
# FSR 3.1, compiled into the Vulkan renderer (THIRD_PARTY_NOTICES.md)
cp ps3recomp/third_party/fidelityfx_vk/LICENSE.txt "$out/LICENSE-fidelityfx-sdk-1.1.4.txt"
cp ps3recomp/third_party/fsr1/LICENSE.txt "$out/LICENSE-fidelityfx-fsr.txt"
cp ps3recomp/third_party/sgsr2/LICENSE.txt "$out/LICENSE-sgsr2.txt"
cp ps3recomp/third_party/fidelityfx_vk/LICENSE-TotK-Recomp.txt "$out/LICENSE-totk-recomp.txt"
cp ps3recomp/third_party/fidelityfx_vk/LICENSE-SavageWindRecomp.txt "$out/LICENSE-savagewind-recomp.txt"
# glslang and SPIRV-Tools (the Vulkan renderer's shader translation) are
# linked into dod3 from the build system's packages (Debian/Ubuntu
# glslang-dev, spirv-tools): their copyright files, and the Apache License
# they point to.
# SDL3: the build folder's, which must be the static library.
if ! grep -q '^DOD3_SDL3_STATIC:BOOL=ON$' "$build/CMakeCache.txt"; then
  echo "package_linux: $build is not configured with -DDOD3_SDL3_STATIC=ON: the release carries SDL3 inside dod3"; exit 1
fi
sdl3_dir=$(sed -n 's/^SDL3_DIR:[A-Z]*=//p' "$build/CMakeCache.txt" | head -1)
sdl3_prefix=$(cd "$sdl3_dir/../../.." 2>/dev/null && pwd)
sdl3_licence=$sdl3_prefix/share/licenses/SDL3/LICENSE.txt
sdl3_version=$(sed -n 's/^#define SDL_\(MAJOR\|MINOR\|MICRO\)_VERSION *\([0-9]*\).*/\2/p' "$sdl3_prefix/include/SDL3/SDL_version.h" 2>/dev/null | paste -sd.)
[ -f "$sdl3_licence" ] || { echo "package_linux: SDL3's licence not found ($sdl3_licence; SDL3_DIR=$sdl3_dir)"; exit 1; }
echo "package_linux: SDL $sdl3_version from $sdl3_prefix, linked in"
for f in /usr/share/doc/glslang-dev/copyright /usr/share/doc/spirv-tools/copyright /usr/share/common-licenses/Apache-2.0; do
  [ -f "$f" ] || { echo "package_linux: $f not found (glslang's and SPIRV-Tools' licences)"; exit 1; }
done
{
  printf 'The libraries built into dod3:\n'
  printf '\n\nSDL %s (windows, controllers and audio): zlib License\n\n' "$sdl3_version"
  cat "$sdl3_licence"
  printf '\n\nglslang (shader translation), as packaged by Debian/Ubuntu (glslang-dev):\n\n'
  cat /usr/share/doc/glslang-dev/copyright
  printf '\n\nSPIRV-Tools (shader translation), as packaged by Debian/Ubuntu (spirv-tools):\n\n'
  cat /usr/share/doc/spirv-tools/copyright
  printf '\n\nThe Apache License 2.0, as these refer to it:\n\n'
  cat /usr/share/common-licenses/Apache-2.0
} > "$out/LICENSE-libraries.txt"

# What the executable links: nothing outside this list may be needed, or the
# release only runs where that library happens to be installed.
allowed='^(libc\.so\.6|libm\.so\.6|libstdc\+\+\.so\.6|libgcc_s\.so\.1|libz\.so\.1|ld-linux-x86-64\.so\.2|libdl\.so\.2|libpthread\.so\.0)$'
needed=$(readelf -d "$out/dod3" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')
bad=$(echo "$needed" | grep -Ev "$allowed" || true)
if [ -n "$bad" ]; then echo "package_linux: dod3 needs libraries a player may not have:"; echo "$bad"; exit 1; fi
echo "package_linux: links $(echo $needed | tr '\n' ' ')"
# The newest glibc symbol version it asks for: the oldest glibc it runs on.
glibc=$(objdump -T "$out/dod3" | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sort -t. -k2,2n -u | tail -1)
echo "package_linux: needs $glibc or newer"

# Nothing the player supplies, and no build leftovers.
for bad in EBOOT.ELF EBOOT_101.ELF EBOOT.BIN flashMP3.pic PARAM.SFO keys.txt guest_programs.bin guest_pipelines.txt libsre.prx; do
  if find "$out" -iname "$bad" | grep -q .; then echo "package_linux: $bad in the package"; exit 1; fi
done
# No firmware code in the program: the console's own MP3 decoder is lifted
# only for a developer's comparisons (DOD3_FW_MP3=1, tools/lift_spu.sh), and
# a build that holds it registers it by this name.
if grep -qa 'spu_ovl_mp3_1A900' "$out/dod3"; then
  echo "package_linux: this build holds the firmware's MP3 decoder; run tools/lift_spu.sh without DOD3_FW_MP3 and build again"; exit 1
fi
# ... nor libsre's queue routines, which a build made with -DDOD3_FW_LIBSRE=ON
# holds beside the port's own to compare them; it says so in these words.
if grep -qaF "holds libsre's own queue routines" "$out/dod3"; then
  echo "package_linux: this build holds libsre's queue routines; configure with -DDOD3_FW_LIBSRE=OFF and build again"; exit 1
fi

tar -C dist -czf "dist/$name.tar.gz" "$name"
ls -la "dist/$name.tar.gz"
(cd "$out" && sha256sum dod3)
