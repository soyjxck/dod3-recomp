#!/bin/bash
# Make the shader cache a Linux release ships (cache/spirv): every pipeline of
# the maintainers' whole-game guest list translated to SPIR-V by the build
# that will be released, without playing.
#
#   bash tools/spirv_cache_linux.sh <build folder> <guest list folder> <out folder>
#
# <guest list folder> holds guest_pipelines.txt and guest_programs.bin, the
# draw engine's record of the game's own programs (docs/TECHNICAL.md, "The
# cache made again without playing"). They are the game's data: keep them
# outside the repository, and they never go into a release
# (tools/package_linux.sh refuses them). What this writes is their
# translation, as shaders/dxbc is for Windows.
#
# The game starts with RSX_GUEST_REBUILD=1, which translates and builds the
# list's pipelines and exits (three times: once per form of the
# post-processing composite, below); the translations land in <out folder>, keyed on
# the HLSL text and on the translator (RSX_SPIRV_TRANSLATOR_ID, a hash of
# ps3recomp's rsx_shader_spirv.cpp and .h), so they match the players' copies
# of this build and of any later one that leaves the translator alone. Needs
# the game installed in the repository root, as for tools/live_bench.sh, and
# a display (the renderer starts). tools/package_linux.sh then ships the
# folder with DOD3_SPIRV_CACHE=<out folder>.
set -euo pipefail
cd "$(dirname "$0")/.."
build=${1:?usage: spirv_cache_linux.sh <build folder> <guest list folder> <out folder>}
list=${2:?usage: spirv_cache_linux.sh <build folder> <guest list folder> <out folder>}
out=${3:?usage: spirv_cache_linux.sh <build folder> <guest list folder> <out folder>}
for f in guest_pipelines.txt guest_programs.bin; do
  [ -f "$list/$f" ] || { echo "spirv_cache_linux: no $f in $list"; exit 1; }
done
case "$(realpath -m "$out")/" in
  "$(realpath .)"/*) echo "spirv_cache_linux: $out is inside the repository; write it elsewhere"; exit 1;;
esac
mkdir -p "$out"
[ -z "$(ls -A -- "$out")" ] || { echo "spirv_cache_linux: choose an empty output folder"; exit 1; }
id=$({ tr -d '\r' < ps3recomp/libs/video/rsx_shader_spirv.cpp; tr -d '\r' < ps3recomp/libs/video/rsx_shader_spirv.h; } |
     sha256sum | cut -c1-23)
log=$(mktemp)
work=$(mktemp -d)
trap 'rm -rf "$log" "$work"' EXIT
# The engine adds the pipelines it builds to the list in the folder it is
# given: it works on a copy, and the original is only read. No launcher, and
# saves in the temporary folder.
# The post-processing composite has a form per setting (docs/TECHNICAL.md):
# its translation, the port's override (with HDR on), and the override with
# POSTFX_HIGH (Post-Processing Quality, High). The list is rebuilt once for
# each, into the same folder, so a player finds the composite whatever is set.
for form in translation override high; do
  case $form in
    translation) set -- ;;
    override)    set -- RSX_HDR=1 ;;
    high)        set -- DOD3_POSTFX_QUALITY=high ;;
  esac
  rm -rf "$work/list" "$work/save"
  mkdir -p "$work/list" "$work/save"
  cp "$list/guest_pipelines.txt" "$list/guest_programs.bin" "$work/list/"
  env RSX_GUEST_REBUILD=1 PS3RECOMP_GUEST_DIR="$work/list" PS3RECOMP_SPIRV_CACHE="$(realpath "$out")" \
    DOD3_LAUNCHER=0 DOD3_INSTALL_BASE=. PS3_SAVEDATA_ROOT="$work/save" DOD3_POSTFX_QUALITY= RSX_HDR= "$@" \
    "$build/dod3" elf/EBOOT_101.ELF > "$log" 2>&1 || true
  echo "spirv_cache_linux: $form: $(grep -F 'guest rebuild' "$log" | tail -1 | sed 's/^.*guest rebuild: //; s/;.*//')"
done
n=$(find "$out" -name '*.spv' | wc -l)
if [ "$n" -eq 0 ]; then echo "spirv_cache_linux: nothing written; the log:"; tail -20 "$log"; exit 1; fi
# The engine lists every pipeline it builds beside the translations
# (pipelines.list: the programs by their files' names and the state, no
# program text); the game builds the listed ones while it boots.
[ -f "$out/pipelines.list" ] || { echo "spirv_cache_linux: the build wrote no pipelines.list (an older ps3recomp?)"; exit 1; }
np=$(grep -vc '^#' "$out/pipelines.list" || true)
echo "spirv_cache_linux: $n translations for translator $id and $np pipelines in $out ($(du -sh "$out" | cut -f1))"
