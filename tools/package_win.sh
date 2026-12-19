#!/bin/bash
# Package a Windows release: dist/dod3-recomp-<version>-win64.zip, or
# dist/dod3-recomp-<version>-win64-NoAVX2.zip from a NoAVX2 build
#
#   bash tools/package_win.sh <version> [build folder]     (v0.7.1-alpha, say)
#
# Contents: dod3.exe and the DLLs it needs that Windows 10/11 does not ship
# (zlib's z.dll and SDL3.dll from the build; the Visual C++ runtime, app-local,
# as Microsoft's redistribution terms allow), the default settings
# (dod3.default.ini), recomplauncher.json, the shader cache (cache/dxbc), the
# port's own shader (shaders/override), the controller mappings, the photo
# mode's placeholder logo, the upscalers' libraries when they are there, the
# player guide as README.txt, and the licences. Nothing from the game:
# players install their own files with dod3.exe's setup.
#
# Build first (tools\build_win.bat) and check build/dod3.exe is the one you
# mean to ship. The second argument picks another build folder.
#
# The kind of build is read from the build folder's CMakeCache.txt: one
# whose DOD3_X86_LEVEL is below x86-64-v3 (x86-64-v2) is the NoAVX2 build,
# for processors without AVX2. Its package is named so, and its dod3.exe is
# checked for instructions such a processor lacks (tools/check_noavx2.sh).
set -euo pipefail
cd "$(dirname "$0")/.."
ver=${1:?usage: package_win.sh <version> [build folder]}
build=${2:-build}
level=$(sed -n 's/^DOD3_X86_LEVEL:[A-Z]*=//p' "$build/CMakeCache.txt" 2>/dev/null | tr -d '\r' | head -1)
kind=
if ! grep -q '^DOD3_X86_LEVEL:' "$build/CMakeCache.txt" 2>/dev/null; then
  echo "package_win: no DOD3_X86_LEVEL in $build/CMakeCache.txt: not a clang-cl build folder?"; exit 1
elif ! [[ "$level" =~ v3|v4|haswell|skylake|znver ]]; then
  kind=-NoAVX2
  echo "package_win: a NoAVX2 build (DOD3_X86_LEVEL=$level)"
  bash tools/check_noavx2.sh "$build/dod3.exe"
fi
name=dod3-recomp-$ver-win64$kind
out=dist/$name
rm -rf "$out" "dist/$name.zip"
mkdir -p "$out"

# zlib's DLL is z.dll since zlib 1.3.2 (zlib1.dll before): the one dod3.exe is linked against.
[ -f "$build/z.dll" ] || { echo "package_win: no z.dll in $build: a build folder from before vcpkg.json? (docs/BUILDING.md)"; exit 1; }
cp "$build/dod3.exe" "$build/z.dll" "$build/SDL3.dll" "$out/"
# The Visual C++ runtime beside them: the newest installed, on any drive
# (Visual Studio 2022's VC143 under <year>/<edition>, 2026's VC145 under
# "Microsoft Visual Studio 2026"). vcpkg builds z.dll and SDL3.dll with the
# newest Visual Studio it finds, and a DLL needs a runtime at least as new as
# the toolset that linked it. DOD3_VC_CRT=<a Microsoft.VC14x.CRT folder>
# picks one by hand.
crt=${DOD3_VC_CRT:-$(for d in c d e f g h; do
  [ -d "/$d/" ] || continue
  ls -d /$d/Program\ Files*/Microsoft\ Visual\ Studio*/VC/Redist/MSVC/*/x64/Microsoft.VC14*.CRT \
        /$d/Program\ Files*/Microsoft\ Visual\ Studio/*/*/VC/Redist/MSVC/*/x64/Microsoft.VC14*.CRT 2>/dev/null || true
done | awk -F/ '{for (i = 1; i <= NF; i++) if ($i ~ /^14\.[0-9]+\.[0-9]+$/) print $i "\t" $0}' | sort -V | tail -1 | cut -f2-)}
[ -n "$crt" ] || { echo "package_win: the Visual C++ redistributable folder was not found"; exit 1; }
echo "package_win: the Visual C++ runtime from $crt"
for dll in msvcp140.dll vcruntime140.dll vcruntime140_1.dll; do cp "$crt/$dll" "$out/"; done
# The default settings as committed (a local dod3.ini may hold your own), as
# dod3.default.ini: dod3.exe copies them to dod3.ini when there is none, so a
# release unpacked over an older one -- by hand, or by a launcher's update --
# keeps the player's dod3.ini.
git show HEAD:dod3.ini > "$out/dod3.default.ini"
# RecompLauncher's (and Quiver Launcher's) description of the game: how it is
# set up, started and configured. At the top of the zip, beside dod3.exe.
git show HEAD:recomplauncher.json > "$out/recomplauncher.json"
# The shader cache a release ships (shaders/dxbc: the bytecode of a sweep of
# the whole game, keyed on the shader text this build generates, and the
# pipeline list the game builds ahead at start-up): most shaders are never
# compiled on a player's machine. The game reads it from cache/dxbc beside
# the executable.
mkdir -p "$out/cache/dxbc"
cp shaders/dxbc/*.dxbc shaders/dxbc/pipelines.bin "$out/cache/dxbc/"
# For the Vulkan renderer (RSX_BACKEND=vulkan), the same game's shaders
# translated to SPIR-V and its pipeline list, in cache/spirv where it keeps
# its own: made by this build (glslang's version is in every file, and a
# build takes only its own), e.g. RSX_GUEST_REBUILD with RSX_BACKEND=vulkan.
# DOD3_SPIRV_CACHE=<folder>; none, the default, ships none.
spv=${DOD3_SPIRV_CACHE:-none}
if [ "$spv" != none ]; then
  id=$({ tr -d '\r' < ps3recomp/libs/video/rsx_shader_spirv.cpp; tr -d '\r' < ps3recomp/libs/video/rsx_shader_spirv.h; } |
       sha256sum | cut -c1-23)
  n=0; stale=0; vers=""
  for f in "$spv"/*.spv; do
    [ -f "$f" ] || continue
    n=$((n + 1))
    # bytes 20-42 of the header: the translator key; bytes 8-19: glslang's major, minor, patch (rsx_shader_spirv.cpp, cache_header)
    [ "$(dd if="$f" bs=1 skip=20 count=23 2>/dev/null)" = "$id" ] || stale=$((stale + 1))
    v=$(od -An -tu4 -j8 -N12 "$f" | tr -s ' ' '.' | sed 's/^\.//; s/\.$//')
    case " $vers " in *" $v "*) ;; *) vers="$vers $v";; esac
  done
  [ "$n" -gt 0 ] || { echo "package_win: no .spv files in $spv"; exit 1; }
  [ "$stale" -eq 0 ] || { echo "package_win: $stale of $n files in $spv are for another translator than $id"; exit 1; }
  [ "$(echo $vers | wc -w)" -eq 1 ] || { echo "package_win: the files in $spv come from more than one glslang:$vers"; exit 1; }
  [ -f "$spv/pipelines.list" ] || { echo "package_win: no pipelines.list in $spv"; exit 1; }
  np=$(grep -vc '^#' "$spv/pipelines.list" || true)
  mkdir -p "$out/cache/spirv"
  cp "$spv"/*.spv "$spv/pipelines.list" "$out/cache/spirv/"
  echo "package_win: shader cache, $n translations (translator $id, glslang$vers), $np pipelines listed"
fi
# Our own versions of a few of the title's shaders (Post-Processing
# Quality, High: src/main.cpp), beside the executable.
mkdir -p "$out/shaders/override"
cp shaders/override/*.hlsl "$out/shaders/override/"
# The controller mappings the pad code reads from beside the executable.
cp third_party/gamecontrollerdb/gamecontrollerdb.txt "$out/"
# The photo mode's placeholder logo, for the player to replace with their own.
cp src/res/photomode_logo.png "$out/"
# Windows line endings, for Notepad.
sed 's/$/\r/' docs/PLAYING.md > "$out/README.txt"
sed 's/$/\r/' LICENSE > "$out/LICENSE.txt"
# Also include the shader compiler notices when packaging on a host without the SDK.
sed 's/\r$//; s/$/\r/' third_party/LICENSE-shader-tools.txt > "$out/LICENSE-shader-tools.txt"
sed 's/$/\r/' THIRD_PARTY_NOTICES.md > "$out/THIRD_PARTY_NOTICES.txt"
sed 's/$/\r/' ps3recomp/LICENSE > "$out/LICENSE-ps3recomp.txt"
sed 's/$/\r/' third_party/imgui/LICENSE.txt > "$out/LICENSE-imgui.txt"
sed 's/$/\r/' third_party/gamecontrollerdb/LICENSE.txt > "$out/LICENSE-gamecontrollerdb.txt"
sed 's/$/\r/' third_party/fonts/inter/LICENSE.txt > "$out/LICENSE-inter.txt"
sed 's/$/\r/' src/res/icons/LICENSE-octicons.txt > "$out/LICENSE-octicons.txt"
# Recomp Achievements (RecompLauncher's achievements) and the two libraries it carries
sed 's/\r$//; s/$/\r/' third_party/rl_achievements/LICENSE > "$out/LICENSE-recomp-achievements.txt"
sed 's/\r$//; s/$/\r/' third_party/rl_achievements/sdk/third_party/rcheevos/LICENSE > "$out/LICENSE-rcheevos.txt"
sed 's/\r$//; s/$/\r/' third_party/rl_achievements/sdk/third_party/cjson/LICENSE > "$out/LICENSE-cjson.txt"
sed 's/\r$//; s/$/\r/' ps3recomp/third_party/fsr1/LICENSE.txt > "$out/LICENSE-fidelityfx-fsr.txt"
sed 's/\r$//; s/$/\r/' ps3recomp/third_party/sgsr2/LICENSE.txt > "$out/LICENSE-sgsr2.txt"
# FSR 3.1 in the Vulkan renderer (RSX_BACKEND=vulkan; THIRD_PARTY_NOTICES.md)
sed 's/\r$//; s/$/\r/' ps3recomp/third_party/fidelityfx_vk/LICENSE.txt > "$out/LICENSE-fidelityfx-sdk-1.1.4.txt"
sed 's/\r$//; s/$/\r/' ps3recomp/third_party/fidelityfx_vk/LICENSE-TotK-Recomp.txt > "$out/LICENSE-totk-recomp.txt"
sed 's/\r$//; s/$/\r/' ps3recomp/third_party/fidelityfx_vk/LICENSE-SavageWindRecomp.txt > "$out/LICENSE-savagewind-recomp.txt"
# The upscalers' and frame generation's libraries (docs/PLAYING.md, Upscaling):
# the vendors' own files, unmodified, loaded from beside the executable if
# they are there. Taken from the build folder, or DOD3_UPSCALER_DLLS=<folder>:
# AMD's from the FidelityFX SDK's Kits/FidelityFX/signedbin, Intel's from the
# XeSS SDK's bin. Each kind goes in whole or not at all, with its licence.
up=${DOD3_UPSCALER_DLLS:-$build}
if [ -f "$up/amd_fidelityfx_loader_dx12.dll" ] && [ -f "$up/amd_fidelityfx_upscaler_dx12.dll" ]; then
  cp "$up/amd_fidelityfx_loader_dx12.dll" "$up/amd_fidelityfx_upscaler_dx12.dll" "$out/"
  [ -f "$up/amd_fidelityfx_framegeneration_dx12.dll" ] && cp "$up/amd_fidelityfx_framegeneration_dx12.dll" "$out/"
  sed 's/\r$//; s/$/\r/' ps3recomp/third_party/fidelityfx/license.md > "$out/LICENSE-fidelityfx-sdk.txt"
else
  echo "package_win: no FSR libraries in $up: the package has no FSR upscaling or frame generation"
fi
if [ -f "$up/libxess.dll" ]; then
  cp "$up/libxess.dll" "$out/"
  sed 's/\r$//; s/$/\r/' ps3recomp/third_party/xess/LICENSE.txt > "$out/LICENSE-xess.txt"
else
  echo "package_win: no libxess.dll in $up: the package has no XeSS"
fi
# NVIDIA's DLSS library, when the build was made with its SDK: taken from
# that SDK (PS3RECOMP_DLSS_SDK in the build folder's CMakeCache.txt, or
# DOD3_DLSS_SDK=<its DLSS folder>), not from the build folder: the release
# build of nvngx_dlss.dll (the SDK's dev one draws a read-out over the game)
# and the SDK's licence text. That licence also has the application name
# NVIDIA in its credits, which the launcher's Credits and the notices do.
# DOD3_SHIP_DLSS=0 leaves it out (the launcher then does not offer DLSS).
dlss_sdk=${DOD3_DLSS_SDK:-$(sed -n 's/^PS3RECOMP_DLSS_SDK:[A-Z]*=//p' "$build/CMakeCache.txt" 2>/dev/null | tr -d '\r' | head -1)}
if [ "${DOD3_SHIP_DLSS:-1}" != 0 ] && [ -n "$dlss_sdk" ]; then
  [ -f "$dlss_sdk/lib/Windows_x86_64/rel/nvngx_dlss.dll" ] && [ -f "$dlss_sdk/LICENSE.txt" ] || { echo "package_win: no lib/Windows_x86_64/rel/nvngx_dlss.dll or LICENSE.txt in $dlss_sdk"; exit 1; }
  cp "$dlss_sdk/lib/Windows_x86_64/rel/nvngx_dlss.dll" "$out/"
  sed 's/\r$//; s/$/\r/' "$dlss_sdk/LICENSE.txt" > "$out/LICENSE-nvidia-dlss.txt"
else
  echo "package_win: the build has no DLSS SDK (or DOD3_SHIP_DLSS=0): the package has no DLSS"
fi
# NVIDIA Streamline (DLSS Frame Generation and Reflex), when the build was
# made with its headers: the release builds of its plugins and of
# nvngx_dlssg.dll from that SDK's bin/x64 (PS3RECOMP_STREAMLINE_SDK in the
# build folder's CMakeCache.txt, or DOD3_STREAMLINE_SDK=<the SDK>; not its
# development/ folder, whose builds draw a watermark), all or none, with
# Streamline's licence and those of the DLSS and Reflex binaries.
# DOD3_SHIP_STREAMLINE=0 leaves them out (the launcher then offers neither).
sl_sdk=${DOD3_STREAMLINE_SDK:-$(sed -n 's/^PS3RECOMP_STREAMLINE_SDK:[A-Z]*=//p' "$build/CMakeCache.txt" 2>/dev/null | tr -d '\r' | head -1)}
if [ "${DOD3_SHIP_STREAMLINE:-1}" != 0 ] && [ -n "$sl_sdk" ]; then
  for f in sl.interposer.dll sl.common.dll sl.dlss_g.dll sl.reflex.dll sl.pcl.dll nvngx_dlssg.dll nvngx_dlss.license.txt reflex.license.txt; do
    [ -f "$sl_sdk/bin/x64/$f" ] || { echo "package_win: no bin/x64/$f in $sl_sdk"; exit 1; }
  done
  [ -f "$sl_sdk/license.txt" ] || { echo "package_win: no license.txt in $sl_sdk"; exit 1; }
  for f in sl.interposer.dll sl.common.dll sl.dlss_g.dll sl.reflex.dll sl.pcl.dll nvngx_dlssg.dll; do cp "$sl_sdk/bin/x64/$f" "$out/"; done
  sed 's/\r$//; s/$/\r/' "$sl_sdk/license.txt" > "$out/LICENSE-nvidia-streamline.txt"
  sed 's/\r$//; s/$/\r/' "$sl_sdk/bin/x64/nvngx_dlss.license.txt" > "$out/LICENSE-nvidia-dlss-frame-generation.txt"
  sed 's/\r$//; s/$/\r/' "$sl_sdk/bin/x64/reflex.license.txt" > "$out/LICENSE-nvidia-reflex.txt"
else
  echo "package_win: the build has no Streamline SDK (or DOD3_SHIP_STREAMLINE=0): the package has no DLSS Frame Generation or Reflex"
fi

# Nothing the player supplies, and no build leftovers.
for bad in EBOOT.ELF EBOOT_101.ELF EBOOT.BIN flashMP3.pic PARAM.SFO keys.txt guest_programs.bin; do
  if find "$out" -iname "$bad" | grep -q .; then echo "package_win: $bad in the package"; exit 1; fi
done
# No firmware code in the program: the console's own MP3 decoder is lifted
# only for a developer's comparisons (DOD3_FW_MP3=1, tools/lift_spu.sh), and
# a build that holds it registers it by this name.
if grep -qa 'spu_ovl_mp3_1A900' "$out/dod3.exe"; then
  echo "package_win: this build holds the firmware's MP3 decoder; run tools/lift_spu.sh without DOD3_FW_MP3 and build again"; exit 1
fi
# ... nor libsre's queue routines, which a build made with -DDOD3_FW_LIBSRE=ON
# holds beside the port's own to compare them; it says so in these words.
if grep -qaF "holds libsre's own queue routines" "$out/dod3.exe"; then
  echo "package_win: this build holds libsre's queue routines; configure with -DDOD3_FW_LIBSRE=OFF and build again"; exit 1
fi

powershell -NoProfile -Command "Compress-Archive -Path '$out' -DestinationPath 'dist/$name.zip' -CompressionLevel Optimal"
ls -la "dist/$name.zip"
(cd "$out" && sha256sum dod3.exe)
