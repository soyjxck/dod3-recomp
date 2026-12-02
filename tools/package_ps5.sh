#!/bin/bash
# Link the PlayStation 5 title and lay out its folder: <out>/PPSA93100
#
#   bash tools/package_ps5.sh [build folder] [out folder]
#
# The build folder (default build-ps5) is a build of this tree with
# ps3recomp/cmake/toolchains/ps5.cmake: the game's objects, listed in its
# dod3.objects, and the runtime's archive. A PlayStation 5 title is not
# linked by CMake: ps3recomp/tools/ps5/link-title.sh links those with the
# Vulkan driver and the console's start-up code, converts and signs the
# result, and writes the title's folder (docs/CONSOLES.md, ps3recomp's
# docs/PS5.md). This script adds what the game reads from beside itself:
#
#   PPSA93100/eboot.bin, sce_module/, sce_sys/   the title (link-title.sh)
#   PPSA93100/dod3.ini                           the settings (src/os/console/dod3.ini)
#   PPSA93100/shaders/override/                  the port's own post-processing shader
#   PPSA93100/LICENSE*.txt, THIRD_PARTY_NOTICES.md
#   PPSA93100.elf                                the linked program, for a crash's addresses
#
# Nothing from the game: the installed game (game/disc, elf/EBOOT_101.ELF) is
# copied into the title's folder on the console by its owner.
#
# A title links the payload SDK's platform layer and PS5_Vulkan's start-up
# code, both GPL-3.0: one that is handed to anyone else is under the GPL as a
# whole. This script makes a title for a console of your own.
#
#   PS5_PAYLOAD_SDK, PS5_VULKAN_DIR   as ps3recomp/tools/ps5/link-title.sh
#   PS5_DEPS                          where ps3recomp/tools/ps5/build-deps.sh installed
#   DOD3_PS5_FLEXIBLE_MB              the title's flexible memory, 448 (the console's default) to 1024
#   DOD3_PS5_DOWNLOAD_MB              the room for the title's data folder, in MiB (2048)
set -euo pipefail
cd "$(dirname "$0")/.."
build=${1:-build-ps5}
out=${2:-dist/ps5}
title_id=PPSA93100
name="Drakengard 3 Recompiled"
sdk=${PS5_PAYLOAD_SDK:?set PS5_PAYLOAD_SDK to the PS5 payload SDK}
deps=${PS5_DEPS:-$(dirname "$sdk")/ps5-deps}

list="$build/dod3.objects"
library="$build/ps3recomp_sdk/libps3recomp_runtime.a"
[ -f "$list" ] || { echo "package_ps5: no $list (configure $build with ps3recomp/cmake/toolchains/ps5.cmake)"; exit 1; }
[ -f "$library" ] || { echo "package_ps5: no $library (build the target ps3recomp_runtime)"; exit 1; }
objects=()
while IFS= read -r o; do
  [ -n "$o" ] || continue
  [ -f "$o" ] || { echo "package_ps5: $o is not built (build the target dod3)"; exit 1; }
  objects+=("$o")
done < "$list"
archives=("$library")
for a in "$deps"/lib/*.a; do archives+=("$a"); done

# No firmware code in the program (as the other packaging scripts check).
for o in "${objects[@]}"; do
  if grep -qa 'spu_ovl_mp3_1A900' "$o"; then
    echo "package_ps5: this build holds the firmware's MP3 decoder; run tools/lift_spu.sh without DOD3_FW_MP3 and build again"; exit 1
  fi
  if grep -qaF "holds libsre's own queue routines" "$o"; then
    echo "package_ps5: this build holds libsre's queue routines; configure with -DDOD3_FW_LIBSRE=OFF and build again"; exit 1
  fi
done

mkdir -p "$out"
work="$build/link-$title_id"
# the home screen's icon: the port's own drawing, 512 pixels square
icon=()
if python3 -c "import PIL" 2>/dev/null; then
  mkdir -p "$work"
  python3 -I - docs/images/icon.png "$work/icon0.png" << 'PY'
import sys
from PIL import Image
Image.open(sys.argv[1]).convert("RGB").resize((512, 512), Image.LANCZOS).save(sys.argv[2])
PY
  icon=(--icon "$work/icon0.png")
fi
flexible=()
[ -n "${DOD3_PS5_FLEXIBLE_MB:-}" ] && flexible=(--flexible-mb "$DOD3_PS5_FLEXIBLE_MB")

# (the title's version is left at link-title.sh's 01.000.000: what the console
# makes of another one has not been tried)
# /download0 is the title's data folder when its content cannot be written (an
# image, a package: docs/CONSOLES.md): the settings, the log, the saves, the
# script package the port makes (10 MB), the translated shaders and the
# driver's cache (held to 512 MB by the title) have to fit in it.
bash ps3recomp/tools/ps5/link-title.sh --out "$out" --title-id "$title_id" --name "$name" \
    "${icon[@]}" "${flexible[@]}" --download-mb "${DOD3_PS5_DOWNLOAD_MB:-2048}" \
    --work "$work" -- "${objects[@]}" "${archives[@]}"

app="$out/$title_id"
grep -qF "\"titleName\": \"$name\"" "$app/sce_sys/param.json" ||
  { echo "package_ps5: $app/sce_sys/param.json does not carry the title's name"; exit 1; }
cp src/os/console/dod3.ini "$app/dod3.ini"
mkdir -p "$app/shaders/override"
cp shaders/override/*.hlsl "$app/shaders/override/"
cp LICENSE "$app/LICENSE.txt"
cp THIRD_PARTY_NOTICES.md "$app/THIRD_PARTY_NOTICES.md"
cp ps3recomp/LICENSE "$app/LICENSE-ps3recomp.txt"

# Nothing the player supplies, and no build leftovers. (The game's own
# EBOOT.BIN is not looked for by name: the title's executable is eboot.bin.)
for bad in EBOOT.ELF EBOOT_101.ELF flashMP3.pic PARAM.SFO keys.txt guest_programs.bin libsre.prx; do
  if find "$app" -iname "$bad" | grep -q .; then echo "package_ps5: $bad in the title's folder"; exit 1; fi
done

find "$app" -type f -printf '%12s  %P\n' | sort -k2
(cd "$app" && sha256sum eboot.bin)
echo "package_ps5: $app (copy it to /data/homebrew/$title_id/ on the console, and the installed game into it: docs/CONSOLES.md)"
