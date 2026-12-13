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
#   PPSA93100/dod3.default.ini                   the starting settings (src/os/console/dod3.ini)
#   PPSA93100/shaders/override/                  the port's own post-processing shader
#   PPSA93100/photomode_logo.default.png         the photo mode's placeholder logo
#   PPSA93100/cache/spirv/                       the game's shaders translated (DOD3_SPIRV_CACHE)
#   PPSA93100/LICENSE*.txt, THIRD_PARTY_NOTICES.md
#   PPSA93100/README.txt                         how to put it on the console and update it
#   PPSA93100.elf                                the linked program, for a crash's addresses
#
# Nothing from the game: the installed game (game/disc, elf/EBOOT_101.ELF) is
# copied into the title's folder on the console by its owner (the setup's
# "Prepare for PS5" makes the whole folder). Nothing the title writes either:
# no dod3.ini, no saves. A new version is copied over the old folder, so
# every file here replaces the player's copy of it.
#
# A title links the payload SDK's platform layer and PS5_Vulkan's start-up
# code, both GPL-3.0-or-later: one that is handed to anyone else is under the
# GPL as a whole, with its source (THIRD_PARTY_NOTICES.md says where), and
# carries the GPL's text as LICENSE-GPL-3.0.txt. A title to hand out may be
# built with DOD3_DECOMP=ON (native bodies from the decomp/ submodule, the
# public dod3-decomp repository); its source is then that repository at the
# submodule's commit, so build it from that commit as it is.
#
#   PS5_PAYLOAD_SDK, PS5_VULKAN_DIR   as ps3recomp/tools/ps5/link-title.sh
#   PS5_DEPS                          where ps3recomp/tools/ps5/build-deps.sh installed
#   DOD3_PS5_FLEXIBLE_MB              the title's flexible memory, 448 (the console's default) to 1024
#   DOD3_PS5_DOWNLOAD_MB              the room for the title's data folder, in MiB (2048)
#   DOD3_SPIRV_CACHE                  a folder of translated shaders to ship in cache/spirv (below)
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
# (dod3.ini is the player's: the title makes it from this one at its first start)
rm -f "$app/dod3.ini"
cp src/os/console/dod3.ini "$app/dod3.default.ini"
# the photo mode's placeholder logo; a photomode_logo.png of the player's own beside dod3.ini wins
cp src/res/photomode_logo.png "$app/photomode_logo.default.png"
mkdir -p "$app/shaders/override"
cp shaders/override/*.hlsl "$app/shaders/override/"
# The shader cache (cache/spirv, where the title keeps its own in its data
# folder, which is this folder when the title is installed as a folder): the
# whole game's shaders translated to SPIR-V, so the console does not translate
# them while the game is played, and pipelines.list, the pipelines it builds
# while it boots. The files must come from a PlayStation 5 build of this
# translator: each carries glslang's version (the console's is 15.1.0) and the
# translator key, and the title takes only its own. A console's cache/spirv
# after a guest list's warm-up is one (local tools fetch it by FTP).
# DOD3_SPIRV_CACHE=<folder>; none, the default, ships none. An update copied
# over the folder replaces the player's pipelines.list with this one.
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
  [ "$n" -gt 0 ] || { echo "package_ps5: no .spv files in $spv"; exit 1; }
  [ "$stale" -eq 0 ] || { echo "package_ps5: $stale of $n files in $spv are for another translator than $id"; exit 1; }
  [ "$(echo $vers | wc -w)" -eq 1 ] || { echo "package_ps5: the files in $spv come from more than one glslang:$vers"; exit 1; }
  [ -f "$spv/pipelines.list" ] || { echo "package_ps5: no pipelines.list in $spv"; exit 1; }
  np=$(grep -vc '^#' "$spv/pipelines.list" || true)
  mkdir -p "$app/cache/spirv"
  cp "$spv"/*.spv "$spv/pipelines.list" "$app/cache/spirv/"
  echo "package_ps5: shader cache, $n translations (translator $id, glslang$vers), $np pipelines listed"
fi
cp LICENSE "$app/LICENSE.txt"
cp THIRD_PARTY_NOTICES.md "$app/THIRD_PARTY_NOTICES.md"
cp ps3recomp/LICENSE "$app/LICENSE-ps3recomp.txt"
# FSR 3.1, compiled into the Vulkan renderer (THIRD_PARTY_NOTICES.md)
cp ps3recomp/third_party/fidelityfx_vk/LICENSE.txt "$app/LICENSE-fidelityfx-sdk-1.1.4.txt"
cp ps3recomp/third_party/fsr1/LICENSE.txt "$app/LICENSE-fidelityfx-fsr.txt"
cp ps3recomp/third_party/sgsr2/LICENSE.txt "$app/LICENSE-sgsr2.txt"
cp ps3recomp/third_party/fidelityfx_vk/LICENSE-TotK-Recomp.txt "$app/LICENSE-totk-recomp.txt"
cp ps3recomp/third_party/fidelityfx_vk/LICENSE-SavageWindRecomp.txt "$app/LICENSE-savagewind-recomp.txt"
# the GPL's text, from the PS5_Vulkan checkout the title was linked with
# (THIRD_PARTY_NOTICES.md, "The PlayStation 5 title")
gpl="${PS5_VULKAN_DIR:?set PS5_VULKAN_DIR to a PS5_Vulkan checkout}/LICENSE"
grep -q "GNU GENERAL PUBLIC LICENSE" "$gpl" && grep -q "Version 3, 29 June 2007" "$gpl" ||
  { echo "package_ps5: $gpl is not the GPL-3.0's text"; exit 1; }
cp "$gpl" "$app/LICENSE-GPL-3.0.txt"
# how to put it on the console and update it, in plain words (CRLF: it is
# read on a Windows computer too)
sed 's/$/\r/' > "$app/README.txt" << 'TXT'
Drakengard 3 Recompiled on a PlayStation 5 (homebrew title PPSA93100)
=====================================================================

Everything goes in one folder on the console: /data/homebrew/PPSA93100.
It holds the port (this folder), your game files, and what the game
writes: your settings (dod3.ini), your saves (gamedata), the log
(dod3.log) and its caches.

The first time
--------------
The game is installed from your own files, on a computer or on the
console.

On a computer (the quicker way):
1. Install the game with the port's setup (Windows, macOS or Linux
   release).
2. In the setup (Game Files in the launcher, or dod3.exe --setup), press
   "Prepare for PS5" and choose this folder as the port. It writes a
   folder named PPSA93100 with the port and your game in it, about 31 GB
   with the DLC, and checks it.
3. Copy that PPSA93100 folder to /data/homebrew/ on the console: with an
   FTP program, or to a USB drive first and then with a file manager on
   the console.
4. Start "Drakengard 3 Recompiled" from the home screen.

On the console:
1. Copy this PPSA93100 folder to /data/homebrew/ on the console.
2. Copy your files into /data/homebrew/PPSA93100/install (make the
   folder, or start the title once: it makes it): the game (a decrypted
   disc image, a folder with PS3_GAME in it, or the US PSN package), the
   1.01 update package, and any DLC packages.
3. Start "Drakengard 3 Recompiled". With no game installed yet it opens
   its setup: a list of what it found in the install folder. Move with
   the D-pad or the left stick, press Cross, go back with Circle. Choose
   Install. When it is done it offers to delete the files in the install
   folder, and Play starts the game.
A console lets a title write quickly for the first gigabyte or so and
slowly after that, so the whole game may take hours to install this way.
DLC can be added the same way later: copy the packages into the install
folder and open Game Files in the launcher.

The launcher
------------
Once the game is installed, the title opens its launcher at every start:
Play, Game Files (the setup above), the Settings pages, the trophies.
DOD3_LAUNCHER = 0 in dod3.ini starts the game at once; holding R1 while
the title starts opens the launcher all the same.

Updating to a new version
-------------------------
Copy the new version's PPSA93100 folder OVER the one on the console,
letting it replace the files it has. Do not delete the old folder first:
your game files, settings and saves are in it, and the new version does
not bring any of them. It has no dod3.ini, only dod3.default.ini (the
starting settings), so your dod3.ini stays as it is.

Settings
--------
Use Settings in the launcher or in the game's title menu, or edit
dod3.ini in the folder (a text file: fetch it with FTP, change it, send
it back). With no dod3.ini, the game makes one from dod3.default.ini at
its next start.

Free space
----------
A homebrew title cannot ask the console how much space is free, so the
setup shows only how much the install needs. Check that there is room
yourself: about 31 GB with all DLC, plus the files in the install folder
while they are there.

If something goes wrong
-----------------------
The log of the last start is dod3.log in this folder, and the one before
it dod3.before.log. Fetch them with FTP and attach them to an issue on
GitHub (soyjxck/dod3-recomp).

Licence and source
------------------
This download links code under the GNU General Public License, version 3
or later (the PS5 homebrew SDK's platform layer and the start-up code of
PS5_Vulkan), so this folder as a whole is under the GPL:
LICENSE-GPL-3.0.txt has its text and THIRD_PARTY_NOTICES.md the parts.
Its source: github.com/soyjxck/dod3-recomp at this release's tag, with
its submodules soyjxck/ps3recomp and soyjxck/dod3-decomp at the commits
the tag names, and the projects listed in THIRD_PARTY_NOTICES.md.
TXT

# Nothing the player supplies or the title writes, and no build leftovers.
# (The game's own EBOOT.BIN is not looked for by name: the title's
# executable is eboot.bin.)
for bad in EBOOT.ELF EBOOT_101.ELF flashMP3.pic PARAM.SFO keys.txt guest_programs.bin libsre.prx dod3.ini gamedata; do
  if find "$app" -iname "$bad" | grep -q .; then echo "package_ps5: $bad in the title's folder"; exit 1; fi
done

find "$app" -type f -printf '%12s  %P\n' | sort -k2
(cd "$app" && sha256sum eboot.bin)
echo "package_ps5: $app (the setup's Prepare for PS5 adds the installed game; copy the result to /data/homebrew/ on the console: $app/README.txt)"
