#!/bin/bash
# Package a Windows Free Cam drop-in release:
#   dist/dod3-recomp-<version>-dropin-win64.zip
#
#   bash tools/package_freecam_win.sh <version> [build folder]
#
# Ships dod3-freecam.exe (side-by-side beside the player's vanilla dod3.exe),
# libz.dll if this build imports it, and FREECAM.txt (install steps +
# docs/FREECAM.md with CRLF line endings).
set -euo pipefail
cd "$(dirname "$0")/.."
ver=${1:?usage: package_freecam_win.sh <version> [build folder]}
build=${2:-build}
name=dod3-recomp-$ver-dropin-win64
out=dist/$name
rm -rf "$out" "dist/$name.zip"
mkdir -p "$out"

cp "$build/dod3.exe" "$out/dod3-freecam.exe"
if [ -f "$build/libz.dll" ]; then
  cp "$build/libz.dll" "$out/libz.dll"
fi

{
  cat <<'EOF'
# Installation (Side-by-side drop-in for dod3-recomp 0.6.4 alpha, Windows x64)

1. Extract `dod3-freecam.exe` (and `libz.dll`, if included) into your existing
   `dod3-recomp` folder. Your original `dod3.exe` is not overwritten.
2. Launch `dod3-freecam.exe` for Free Cam / Photomode, or `dod3.exe` for vanilla
   (on first start each automatically updates `game\patch101\...\SQEX03GAME.XXX`
   as needed).
3. The upstream update check is disabled by default in `dod3-freecam.exe`, so no
   `dod3.ini` edit is required.

---

EOF
  cat docs/FREECAM.md
  printf '\n---\n\n'
  cat docs/PHOTOMODE.md
} | sed 's/\r$//; s/$/\r/' > "$out/FREECAM.txt"

# Nothing the player supplies, and no build leftovers.
for bad in EBOOT.ELF EBOOT_101.ELF EBOOT.BIN flashMP3.pic PARAM.SFO keys.txt guest_programs.bin; do
  if find "$out" -iname "$bad" | grep -q .; then echo "package_freecam_win: $bad in the package"; exit 1; fi
done
# No firmware code in the program.
if grep -qa 'spu_ovl_mp3_1A900' "$out/dod3-freecam.exe"; then
  echo "package_freecam_win: this build holds the firmware's MP3 decoder; run tools/lift_spu.sh without DOD3_FW_MP3 and build again"; exit 1
fi
if grep -qaF "holds libsre's own queue routines" "$out/dod3-freecam.exe"; then
  echo "package_freecam_win: this build holds libsre's queue routines; configure with -DDOD3_FW_LIBSRE=OFF and build again"; exit 1
fi

powershell -NoProfile -Command "Compress-Archive -Path '$out' -DestinationPath 'dist/$name.zip' -CompressionLevel Optimal"
ls -la "dist/$name.zip"
(cd "$out" && sha256sum dod3-freecam.exe)
sha256sum "dist/$name.zip"
