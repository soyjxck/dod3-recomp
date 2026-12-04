#!/bin/bash
# Package a Windows release: dist/dod3-recomp-<version>-win64.zip
#
#   bash tools/package_win.sh v0.1.0 [build folder]
#
# Contents: dod3.exe and the DLLs it needs that Windows 10/11 does not ship
# (zlib1.dll from the build; the Visual C++ runtime, app-local, as
# Microsoft's redistribution terms allow), the default dod3.ini, the player
# guide as README.txt, and the licences. Nothing from the game: players
# install their own files with dod3.exe's setup.
#
# Build first (tools\build_win.bat) and check build/dod3.exe is the one you
# mean to ship. The second argument picks another build folder.
set -euo pipefail
cd "$(dirname "$0")/.."
ver=${1:?usage: package_win.sh <version> [build folder]}
build=${2:-build}
name=dod3-recomp-$ver-win64
out=dist/$name
rm -rf "$out" "dist/$name.zip"
mkdir -p "$out"

cp "$build/dod3.exe" "$build/zlib1.dll" "$build/SDL2.dll" "$out/"
crt=$(ls -d /c/Program\ Files*/Microsoft\ Visual\ Studio/*/*/VC/Redist/MSVC/*/x64/Microsoft.VC143.CRT 2>/dev/null | sort | tail -1)
[ -n "$crt" ] || { echo "package_win: the Visual C++ redistributable folder was not found"; exit 1; }
for dll in msvcp140.dll vcruntime140.dll vcruntime140_1.dll; do cp "$crt/$dll" "$out/"; done
# the default settings as committed (a local dod3.ini may hold your own)
git show HEAD:dod3.ini > "$out/dod3.ini"
# The shader cache a release ships (shaders/dxbc: the bytecode of a sweep of
# the whole game, keyed on the shader text this build generates, and the
# pipeline list the game builds ahead at start-up): most shaders are never
# compiled on a player's machine. The game reads it from cache/dxbc beside
# the executable.
mkdir -p "$out/cache/dxbc"
cp shaders/dxbc/*.dxbc shaders/dxbc/pipelines.bin "$out/cache/dxbc/"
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
sed 's/$/\r/' THIRD_PARTY_NOTICES.md > "$out/THIRD_PARTY_NOTICES.txt"
sed 's/$/\r/' ps3recomp/LICENSE > "$out/LICENSE-ps3recomp.txt"
sed 's/$/\r/' third_party/imgui/LICENSE.txt > "$out/LICENSE-imgui.txt"
sed 's/$/\r/' third_party/gamecontrollerdb/LICENSE.txt > "$out/LICENSE-gamecontrollerdb.txt"
sed 's/$/\r/' third_party/fonts/inter/LICENSE.txt > "$out/LICENSE-inter.txt"
sed 's/$/\r/' src/res/icons/LICENSE-octicons.txt > "$out/LICENSE-octicons.txt"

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
