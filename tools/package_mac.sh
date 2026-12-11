#!/bin/bash
# Package a macOS release: dist/dod3-recomp-<version>-macos-arm64.zip
#
#   tools/package_mac.sh v0.7.1-alpha
#
# Contents: "Drakengard 3 Recompiled.app" (the game and its installer, SDL3
# inside it; in Contents/Resources the default dod3.ini, the controller
# mappings, our own shaders (shaders/override), the shader cache of a
# playthrough and an icon drawn by tools/make_icon.py), the player guide as
# README.txt, the licences (LICENSE-libraries.txt: those of the libraries
# built in), and recomplauncher.json beside the app (RecompLauncher's
# description of the game: it installs the zip, runs the app with --prepare,
# and starts it). Nothing from the game: the
# player's own files are installed by the app's setup (src/ui/wizard.cpp)
# into ~/Library/Application Support, or by RecompLauncher's into its folder
# for the game.
#
# It builds its own Release tree, build-macos-release/ -- the 1.01 build, from
# recompiled_101/ and spu/ -- for Apple silicon and macOS
# $MACOSX_DEPLOYMENT_TARGET (default 13.0), against the libraries from
# tools/build_mac_deps.sh rather than Homebrew's, which only run on the macOS
# they were installed on. It needs this tree's lifted recompiled/ and spu/,
# as any build does. The app is signed ad hoc: without a Developer ID it is
# not notarized, so players open it the first time with right-click > Open.
set -euo pipefail
cd "$(dirname "$0")/.."
ver=${1:?usage: package_mac.sh <version>}
target=${MACOSX_DEPLOYMENT_TARGET:-13.0}
deps=$PWD/deps/macos-arm64
build=build-macos-release
product="Drakengard 3 Recompiled"
name=dod3-recomp-$ver-macos-arm64
out=dist/$name
app="$out/$product.app"
[ -d "$deps/lib" ] || { echo "package_mac: no $deps -- run tools/build_mac_deps.sh first"; exit 1; }

# ---- build ---------------------------------------------------------------------
# Homebrew is kept out of every search (CMake packages, pkg-config, plain
# find_library) so nothing in the binary needs a newer macOS than the target.
mkdir -p "$build"
PKG_CONFIG_LIBDIR="$deps/lib/pkgconfig" PKG_CONFIG_PATH="" \
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DDOD3_EBOOT=101 -DRECOMP_DIR="$PWD/recompiled_101" \
    -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET="$target" \
    -DCMAKE_PREFIX_PATH="$deps" -DCMAKE_IGNORE_PREFIX_PATH="/opt/homebrew;/usr/local" \
    -DCMAKE_FIND_FRAMEWORK=LAST > "$build/package-configure.log"
grep -E "SDL3:|Shaders:" "$build/package-configure.log" || true
cmake --build "$build"
bin="$build/dod3"
if otool -L "$bin" | grep -E "/opt/homebrew|/usr/local" ; then echo "package_mac: links Homebrew"; exit 1; fi
minos=$(otool -l "$bin" | awk '/LC_BUILD_VERSION/{f=1} f&&/minos/{print $2; exit}')
[ "$minos" = "$target" ] || { echo "package_mac: built for macOS $minos, not $target"; exit 1; }
# No firmware code in the program: the console's own MP3 decoder is lifted
# only for a developer's comparisons (DOD3_FW_MP3=1, tools/lift_spu.sh), and
# a build that holds it registers it by this name.
if grep -qa 'spu_ovl_mp3_1A900' "$bin"; then
    echo "package_mac: this build holds the firmware's MP3 decoder; run tools/lift_spu.sh without DOD3_FW_MP3 and build again"; exit 1
fi
# ... nor libsre's queue routines, which a build made with -DDOD3_FW_LIBSRE=ON
# holds beside the port's own to compare them; it says so in these words.
if grep -qaF "holds libsre's own queue routines" "$bin"; then
    echo "package_mac: this build holds libsre's queue routines; configure with -DDOD3_FW_LIBSRE=OFF and build again"; exit 1
fi

# ---- the app ---------------------------------------------------------------------
rm -rf "$out" "dist/$name.zip"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Frameworks" "$app/Contents/Resources"
cp "$bin" "$app/Contents/MacOS/dod3"
cp "$deps/lib/libSDL3.0.dylib" "$app/Contents/Frameworks/"
install_name_tool -add_rpath @executable_path/../Frameworks "$app/Contents/MacOS/dod3"
# The build's own load paths: CMAKE_PREFIX_PATH makes CMake record deps/lib
# as an rpath, an absolute path under this machine's home directory. Every
# absolute rpath goes; the package fails if any absolute path is left in the
# binary, so a home directory cannot ship again.
otool -l "$app/Contents/MacOS/dod3" | awk '/LC_RPATH/{f=1} f&&/path /{print $2; f=0}' | while read -r rp; do
    case "$rp" in /*) install_name_tool -delete_rpath "$rp" "$app/Contents/MacOS/dod3";; esac
done
if otool -l "$app/Contents/MacOS/dod3" | awk '/LC_RPATH/{f=1} f&&/path /{print $2; f=0}' | grep -q '^/'; then
    echo "package_mac: an absolute rpath is left in the binary"; exit 1
fi
if grep -q -e "/Users/" -e "$HOME" "$app/Contents/MacOS/dod3"; then
    echo "package_mac: a home directory path is in the binary"; exit 1
fi
git show HEAD:dod3.ini > "$app/Contents/Resources/dod3.ini"   # as committed (a local one may hold your own)
# The shader cache of a playthrough (cache/msl: translated shaders keyed on
# their source; cache/pipelines.list: every pipeline built; the compiled
# archive is per machine and not shipped). At first launch the game warms
# every listed pipeline up from the MSL on all cores, before the title
# screen, instead of compiling each in play. Seeded into the data folder by
# the first-run setup (src/os/macos/setup_mac.mm) from Contents/Resources/cache.
if [ -d cache/msl ] && [ -f cache/pipelines.list ]; then
    mkdir -p "$app/Contents/Resources/cache"
    cp -r cache/msl "$app/Contents/Resources/cache/"
    cp cache/pipelines.list "$app/Contents/Resources/cache/"
fi
# Our own versions of a few of the title's shaders (Post-Processing
# Quality, High: src/main.cpp finds them in Contents/Resources).
mkdir -p "$app/Contents/Resources/shaders/override"
cp shaders/override/*.hlsl "$app/Contents/Resources/shaders/override/"
# The community's controller mappings: the pad code reads them from SDL's
# base path, which in an app is Contents/Resources.
cp third_party/gamecontrollerdb/gamecontrollerdb.txt "$app/Contents/Resources/"
# The photo mode's placeholder logo, used while there is none beside dod3.ini.
cp src/res/photomode_logo.png "$app/Contents/Resources/"

# The icon: tools/make_icon.py's drawing (an original), at every size an
# .icns holds.
iconset=$(mktemp -d)/AppIcon.iconset
mkdir -p "$iconset"
"${PYTHON:-python3}" -c "import sys; sys.path.insert(0, 'tools'); import make_icon; make_icon.render().save(sys.argv[1])" \
    "$iconset/icon_512x512@2x.png"
for s in 16 32 128 256 512; do
    sips -z $s $s "$iconset/icon_512x512@2x.png" --out "$iconset/icon_${s}x${s}.png" > /dev/null
    sips -z $((s * 2)) $((s * 2)) "$iconset/icon_512x512@2x.png" --out "$iconset/icon_${s}x${s}@2x.png" > /dev/null
done
iconutil -c icns "$iconset" -o "$app/Contents/Resources/AppIcon.icns"

short=${ver#v}
cat > "$app/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key>                 <string>$product</string>
    <key>CFBundleDisplayName</key>          <string>$product</string>
    <key>CFBundleExecutable</key>           <string>dod3</string>
    <key>CFBundleIdentifier</key>           <string>io.github.soyjxck.dod3-recomp</string>
    <key>CFBundlePackageType</key>          <string>APPL</string>
    <key>CFBundleIconFile</key>             <string>AppIcon</string>
    <key>CFBundleShortVersionString</key>   <string>$short</string>
    <key>CFBundleVersion</key>              <string>$short</string>
    <key>LSMinimumSystemVersion</key>       <string>$target</string>
    <key>LSApplicationCategoryType</key>    <string>public.app-category.action-games</string>
    <key>NSHighResolutionCapable</key>      <true/>
    <key>GCSupportsControllerUserInteraction</key> <true/>
    <key>NSPrincipalClass</key>             <string>NSApplication</string>
</dict>
</plist>
EOF

# Nothing of this machine's file metadata goes along: files the game wrote
# here (the shader cache) carry com.apple.provenance, and ditto would put each
# such attribute into the archive as a "._name" entry beside its file -- which
# a plain unzip then writes out as a file inside the signed bundle.
xattr -cr "$out"

# Ad-hoc signatures, inside out. No hardened runtime: its library validation
# refuses dylibs without a Team ID, which ad-hoc signing does not give.
if grep -rq -e "/Users/" -e "$HOME" "$app"; then
    echo "package_mac: a home directory path is in the bundle:"; grep -rl -e "/Users/" -e "$HOME" "$app"; exit 1
fi
codesign --force -s - "$app/Contents/Frameworks/libSDL3.0.dylib"
codesign --force -s - "$app"
codesign --verify --deep --strict "$app"

# ---- the rest of the package ------------------------------------------------------
cp docs/PLAYING.md "$out/README.txt"
cp LICENSE "$out/LICENSE.txt"
cp THIRD_PARTY_NOTICES.md "$out/THIRD_PARTY_NOTICES.txt"
cp ps3recomp/LICENSE "$out/LICENSE-ps3recomp.txt"
cp third_party/imgui/LICENSE.txt "$out/LICENSE-imgui.txt"
cp third_party/gamecontrollerdb/LICENSE.txt "$out/LICENSE-gamecontrollerdb.txt"
cp third_party/fonts/inter/LICENSE.txt "$out/LICENSE-inter.txt"
cp src/res/icons/LICENSE-octicons.txt "$out/LICENSE-octicons.txt"
cp ps3recomp/third_party/smaa/LICENSE.txt "$out/LICENSE-smaa.txt"   # SMAA, in the Metal renderer
cp third_party/rl_achievements/LICENSE "$out/LICENSE-recomp-achievements.txt"
cp third_party/rl_achievements/sdk/third_party/rcheevos/LICENSE "$out/LICENSE-rcheevos.txt"
cp third_party/rl_achievements/sdk/third_party/cjson/LICENSE "$out/LICENSE-cjson.txt"
# RecompLauncher's description of the game, beside the app at the top of the
# zip, as in the Windows and Linux downloads
git show HEAD:recomplauncher.json > "$out/recomplauncher.json"
{
  printf 'The libraries built into the app (tools/build_mac_deps.sh):\n'
  printf '\n\nSDL 3 (libSDL3.0.dylib, controllers and audio): zlib License\n\n'
  cat deps/src/SDL3/LICENSE.txt
  printf '\n\nglslang (shader translation)\n\n'
  cat deps/src/glslang/LICENSE.txt
  printf '\n\nSPIRV-Tools (shader translation): Apache License 2.0\n\n'
  cat deps/src/glslang/External/spirv-tools/LICENSE
  printf '\n\nSPIRV-Cross (shader translation): Apache License 2.0\n\n'
  cat deps/src/SPIRV-Cross/LICENSE
} > "$out/LICENSE-libraries.txt"

# Nothing the player supplies, and no build leftovers.
for bad in EBOOT.ELF EBOOT_101.ELF EBOOT.BIN flashMP3.pic PARAM.SFO keys.txt guest_programs.bin libsre.prx; do
  if find "$out" -iname "$bad" | grep -q .; then echo "package_mac: $bad in the package"; exit 1; fi
done

(cd dist && ditto -c -k --norsrc --noextattr --noacl --keepParent "$name" "$name.zip")
if unzip -Z1 "dist/$name.zip" | grep -q -e '/\._' -e '__MACOSX'; then
    echo "package_mac: the archive has metadata entries (._name or __MACOSX)"; exit 1
fi
ls -la "dist/$name.zip"
shasum -a 256 "$app/Contents/MacOS/dod3"
