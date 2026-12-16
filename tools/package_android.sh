#!/bin/bash
# Package an Android build: dist/dod3-recomp-<version>-android-arm64.apk
#
#   tools/package_android.sh [--release] [build folder]      (default build-android)
#
# Built from the SDK's own tools, without Gradle: SDL's Java classes (from
# tools/build_android_deps.sh, the same SDL as libSDL3.so) compiled with javac
# and d8, the manifest and the assets linked with aapt2, the libraries added,
# then zipalign and apksigner. The game's activity is SDL's with the device
# setup's document picker added (src/os/android/java/.../Dod3Activity.java): it
# loads libSDL3.so and libmain.so and runs SDL_main, which is main.cpp's main.
# The launcher's, LauncherActivity, is a Dod3Activity in a process of its own
# (the manifest's android:process), so EXIT TO MENU can end the game's process
# (src/os/android/device_android.cpp).
#
# Contents: lib/arm64-v8a/{libmain.so, libSDL3.so, libc++_shared.so, the
# libadrenotools hooks}; assets the
# data folder takes on the first run (src/os/linux/setup_linux.cpp): the default
# dod3.ini as committed, the controller mappings, our own shaders, the shader
# cache (DOD3_SPIRV_CACHE=<folder>|none, below; copied by a thread of its own on
# the first start of each translator); the licences
# in assets/licenses; the icon, tools/make_icon.py's drawing as an adaptive icon
# (needs Pillow). Nothing from the game: its files go into the app's data
# folder through the app's own setup (the device setup).
#
# Without --release the APK is for testing, dist/...-android-arm64-debug.apk:
# debuggable (`adb exec-in run-as` reaches its data folder) and signed with the
# SDK's debug key (~/.android/debug.keystore, made here if it is missing), or
# with DOD3_ANDROID_DEBUG_KEYSTORE's. DOD3_ANDROID_PACKAGE, DOD3_ANDROID_LABEL
# and DOD3_ANDROID_NAME give a test build a package, label and output of its
# own, for a test install beside the release.
# With --release it is the one to publish: not debuggable, signed with the
# release key, which is kept outside the repository and named by
#   DOD3_ANDROID_KEYSTORE   the keystore file
#   DOD3_ANDROID_KEY_ALIAS  the key in it (default dod3)
#   DOD3_ANDROID_KS_PASS    its password as apksigner takes one: env:<variable>
#                           or file:<path> (default stdin, asked for)
# Android installs an update only if it is signed with the same key as the
# installed app, so that key is the app's for good: a lost key means players
# uninstall (which deletes the installed game) to get the next release.
#
# ANDROID_HOME picks the SDK (default ~/Library/Android/sdk); JAVA_HOME a JDK 17
# or newer (default Homebrew's openjdk@17).
set -euo pipefail
cd "$(dirname "$0")/.."
release=0
if [ "${1:-}" = --release ]; then release=1; shift; fi
build=${1:-build-android}
SDK=${ANDROID_HOME:-$HOME/Library/Android/sdk}
export JAVA_HOME=${JAVA_HOME:-/opt/homebrew/opt/openjdk@17}
BT=$(ls -d "$SDK"/build-tools/* | sort -V | tail -1)
PLATFORM=$(ls -d "$SDK"/platforms/android-* | sort -V | tail -1)
NDK=${ANDROID_NDK_HOME:-$(ls -d "$SDK"/ndk/* | sort -V | tail -1)}
LLVM=$(ls -d "$NDK"/toolchains/llvm/prebuilt/*)
deps=$PWD/deps/android-arm64
[ -f "$build/libmain.so" ] || { echo "package_android: no $build/libmain.so (build it first)"; exit 1; }
[ -d "$deps/java" ] || { echo "package_android: no $deps (tools/build_android_deps.sh)"; exit 1; }

# the version, as CMakeLists.txt has it
vh="$build/gen/app_version.h"
maj=$(awk '/DOD3_VER_MAJOR/{print $3}' "$vh"); min=$(awk '/DOD3_VER_MINOR/{print $3}' "$vh"); pat=$(awk '/DOD3_VER_PATCH/{print $3}' "$vh")
ver="v$maj.$min.$pat-alpha"
code=$((maj * 10000 + min * 100 + pat))
# A test build beside the installed app: a package and a label of its own,
# signed with its own key, so the release install and its game data are left
# alone.
if [ $release = 1 ]; then
    pkg=io.github.soyjxck.dod3recomp
    label="Drakengard 3 Recompiled"
    name="dod3-recomp-$ver-android-arm64"
    out=dist/$name.apk
    dbg=
else
    pkg=${DOD3_ANDROID_PACKAGE:-io.github.soyjxck.dod3recomp}
    label=${DOD3_ANDROID_LABEL:-Drakengard 3 Recompiled}
    name=${DOD3_ANDROID_NAME:-dod3-recomp-$ver-android-arm64}
    out=dist/$name-debug.apk
    dbg=--debug-mode
fi
work=$build/apk
rm -rf "$work"
mkdir -p "$work/classes" "$work/dex" "$work/assets/shaders/override" "$work/lib/arm64-v8a" dist

# ---- Java: SDL's activity, and ours on it ------------------------------------------
find "$deps/java" src/os/android/java -name '*.java' > "$work/sources.txt"
"$JAVA_HOME/bin/javac" -nowarn --release 11 -encoding UTF-8 -classpath "$PLATFORM/android.jar" \
    -d "$work/classes" @"$work/sources.txt"
"$BT/d8" --release --min-api 31 --lib "$PLATFORM/android.jar" --output "$work/dex" \
    $(find "$work/classes" -name '*.class')

# ---- manifest and assets ------------------------------------------------------
cat > "$work/AndroidManifest.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="$pkg"
    android:versionCode="$code"
    android:versionName="$maj.$min.$pat"
    android:installLocation="auto">
    <!-- the Vulkan engine needs Vulkan 1.3; not required yet, so the
         emulator's and older devices' installs say what they lack in the log -->
    <uses-feature android:name="android.hardware.vulkan.version" android:version="0x403000" android:required="false" />
    <uses-feature android:name="android.hardware.touchscreen" android:required="false" />
    <uses-feature android:name="android.hardware.gamepad" android:required="false" />
    <uses-feature android:name="android.hardware.bluetooth" android:required="false" />
    <uses-feature android:name="android.hardware.usb.host" android:required="false" />
    <uses-permission android:name="android.permission.VIBRATE" />
    <!-- RecompLauncher's achievements: a connection to the launcher on the
         device itself (127.0.0.1, src/kernel/achievements.cpp) -->
    <uses-permission android:name="android.permission.INTERNET" />
    <uses-permission android:name="android.permission.REQUEST_INSTALL_PACKAGES" />
    <application android:label="$label"
        android:icon="@mipmap/ic_launcher"
        android:hasCode="true"
        android:extractNativeLibs="true"
        android:appCategory="game"
        android:isGame="true"
        android:allowBackup="false"
        android:hardwareAccelerated="true"
        android:enableOnBackInvokedCallback="false"
        android:hasFragileUserData="true"
        android:theme="@android:style/Theme.Black.NoTitleBar.Fullscreen">
        <activity android:name="io.github.soyjxck.dod3recomp.Dod3Activity"
            android:exported="true"
            android:screenOrientation="sensorLandscape"
            android:alwaysRetainTaskState="true"
            android:launchMode="singleInstance"
            android:colorMode="wideColorGamut"
            android:preferMinimalPostProcessing="true"
            android:configChanges="layoutDirection|locale|grammaticalGender|fontScale|fontWeightAdjustment|orientation|uiMode|screenLayout|screenSize|smallestScreenSize|keyboard|keyboardHidden|navigation">
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>
        <!-- The launcher in a process of its own: the game's guest cannot be
             unloaded, so EXIT TO MENU starts this activity and the game's
             process ends; Play here starts Dod3Activity again
             (src/os/android/java/.../LauncherActivity.java). -->
        <activity android:name="io.github.soyjxck.dod3recomp.LauncherActivity"
            android:exported="false"
            android:process=":launcher"
            android:screenOrientation="sensorLandscape"
            android:alwaysRetainTaskState="true"
            android:launchMode="singleInstance"
            android:preferMinimalPostProcessing="true"
            android:configChanges="layoutDirection|locale|grammaticalGender|fontScale|fontWeightAdjustment|orientation|uiMode|screenLayout|screenSize|smallestScreenSize|keyboard|keyboardHidden|navigation">
        </activity>
    </application>
</manifest>
EOF
git show HEAD:dod3.ini > "$work/assets/dod3.ini"   # as committed (a local one may hold your own)
cp third_party/gamecontrollerdb/gamecontrollerdb.txt "$work/assets/"
cp src/res/photomode_logo.png "$work/assets/"   # the photo mode's placeholder, copied beside dod3.ini once
cp shaders/override/*.hlsl "$work/assets/shaders/override/"
# The shader cache, as tools/package_linux.sh ships it (SPIR-V is the same on
# every device: it depends on the guest's program and the translator alone),
# copied into the data folder's cache/spirv on the first start of each
# translator (src/os/linux/setup_linux.cpp, ship_spirv_cache): the whole game's
# shaders already translated, about 30 ms each that a phone would otherwise
# spend while playing, and pipelines.list for the boot's warm-up.
# DOD3_SPIRV_CACHE=<folder>: tools/spirv_cache_linux.sh's output, or the
# cache/spirv of a Linux release whose translator this source still has; each
# file must carry the translator key this source gives. DOD3_SPIRV_CACHE=none
# packages without one (a test build).
spv=${DOD3_SPIRV_CACHE:?package_android: set DOD3_SPIRV_CACHE=<folder> (tools/spirv_cache_linux.sh, or the cache/spirv of a Linux release) or DOD3_SPIRV_CACHE=none}
if [ "$spv" != none ]; then
  sha256() { if command -v sha256sum > /dev/null; then sha256sum; else shasum -a 256; fi; }
  id=$({ tr -d '\r' < ps3recomp/libs/video/rsx_shader_spirv.cpp; tr -d '\r' < ps3recomp/libs/video/rsx_shader_spirv.h; } |
       sha256 | cut -c1-23)
  n=0; stale=0
  for f in "$spv"/*.spv; do
    [ -f "$f" ] || continue
    n=$((n + 1))
    # bytes 20-42 of the header: the translator key (rsx_shader_spirv.cpp, cache_header)
    [ "$(dd if="$f" bs=1 skip=20 count=23 2>/dev/null)" = "$id" ] || stale=$((stale + 1))
  done
  [ "$n" -gt 0 ] || { echo "package_android: no .spv files in $spv"; exit 1; }
  if [ "$stale" -gt 0 ]; then
    echo "package_android: $stale of $n files in $spv are for another translator than $id; make the cache again with this source"; exit 1
  fi
  [ -f "$spv/pipelines.list" ] || { echo "package_android: no pipelines.list in $spv"; exit 1; }
  mkdir -p "$work/assets/cache/spirv"
  cp "$spv"/*.spv "$spv/pipelines.list" "$work/assets/cache/spirv/"
  { echo "$id"; (cd "$spv" && ls -1 -- *.spv pipelines.list); } > "$work/assets/cache/spirv/index.txt"
  echo "package_android: shader cache, $n translations (translator $id)"
else
  echo "package_android: no shader cache (DOD3_SPIRV_CACHE=none)"
fi
# The licences, as the desktop packages carry them, and those of the
# libraries built into the APK (tools/build_android_deps.sh)
lic="$work/assets/licenses"
mkdir -p "$lic"
cp LICENSE "$lic/LICENSE.txt"
cp THIRD_PARTY_NOTICES.md "$lic/THIRD_PARTY_NOTICES.md"
cp ps3recomp/LICENSE "$lic/LICENSE-ps3recomp.txt"
cp third_party/imgui/LICENSE.txt "$lic/LICENSE-imgui.txt"
# FSR 3.1, compiled into the Vulkan renderer (THIRD_PARTY_NOTICES.md)
cp ps3recomp/third_party/fidelityfx_vk/LICENSE.txt "$lic/LICENSE-fidelityfx-sdk-1.1.4.txt"
cp ps3recomp/third_party/fsr1/LICENSE.txt "$lic/LICENSE-fidelityfx-fsr.txt"
cp ps3recomp/third_party/sgsr2/LICENSE.txt "$lic/LICENSE-sgsr2.txt"
cp third_party/libadrenotools/LICENSE "$lic/LICENSE-libadrenotools.txt"
cp third_party/libadrenotools/lib/linkernsbypass/LICENSE "$lic/LICENSE-linkernsbypass.txt"
cp ps3recomp/third_party/fidelityfx_vk/LICENSE-TotK-Recomp.txt "$lic/LICENSE-totk-recomp.txt"
cp ps3recomp/third_party/fidelityfx_vk/LICENSE-SavageWindRecomp.txt "$lic/LICENSE-savagewind-recomp.txt"
cp third_party/gamecontrollerdb/LICENSE.txt "$lic/LICENSE-gamecontrollerdb.txt"
cp third_party/fonts/inter/LICENSE.txt "$lic/LICENSE-inter.txt"
cp src/res/icons/LICENSE-octicons.txt "$lic/LICENSE-octicons.txt"
cp third_party/rl_achievements/LICENSE "$lic/LICENSE-recomp-achievements.txt"
cp third_party/rl_achievements/sdk/third_party/rcheevos/LICENSE "$lic/LICENSE-rcheevos.txt"
cp third_party/rl_achievements/sdk/third_party/cjson/LICENSE "$lic/LICENSE-cjson.txt"
{
  printf 'The libraries built into the app (tools/build_android_deps.sh):\n'
  printf '\n\nSDL 3 (libSDL3.so and its Java classes: the activity, controllers, audio): zlib License\n\n'
  cat deps/src/SDL3/LICENSE.txt
  printf '\n\nglslang (shader translation)\n\n'
  cat deps/src/glslang/LICENSE.txt
  printf '\n\nSPIRV-Tools (shader translation): Apache License 2.0\n\n'
  cat deps/src/glslang/External/spirv-tools/LICENSE
} > "$lic/LICENSE-libraries.txt"
# The icon: the flower alone on a layer of its own, over the dark square's
# colour, which the launcher masks into its own shape.
res=$work/res
mkdir -p "$res/mipmap-anydpi-v26" "$res/values"
for d in mdpi:108 hdpi:162 xhdpi:216 xxhdpi:324 xxxhdpi:432; do
    mkdir -p "$res/mipmap-${d%%:*}"
    "${PYTHON:-python3}" -c "import sys; sys.path.insert(0, 'tools'); import make_icon; make_icon.android_foreground(int(sys.argv[2])).save(sys.argv[1])" \
        "$res/mipmap-${d%%:*}/ic_launcher_foreground.png" "${d##*:}"
done
bg=$("${PYTHON:-python3}" -c "import sys; sys.path.insert(0, 'tools'); import make_icon; print('#%02X%02X%02X' % make_icon.BACKGROUND)")
cat > "$res/values/colors.xml" <<RES
<?xml version="1.0" encoding="utf-8"?>
<resources>
    <color name="icon_background">$bg</color>
</resources>
RES
cat > "$res/mipmap-anydpi-v26/ic_launcher.xml" <<'RES'
<?xml version="1.0" encoding="utf-8"?>
<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
    <background android:drawable="@color/icon_background" />
    <foreground android:drawable="@mipmap/ic_launcher_foreground" />
</adaptive-icon>
RES
"$BT/aapt2" compile --dir "$res" -o "$work/res.zip"
# The test build is debuggable: `adb exec-in run-as <the app>` reaches its
# internal storage (docs/ANDROID.md); the release is not.
"$BT/aapt2" link --manifest "$work/AndroidManifest.xml" -I "$PLATFORM/android.jar" $dbg \
    --min-sdk-version 31 --target-sdk-version 36 -A "$work/assets" -o "$work/base.apk" "$work/res.zip"

# ---- libraries ------------------------------------------------------------------
"$LLVM/bin/llvm-strip" --strip-unneeded -o "$work/lib/arm64-v8a/libmain.so" "$build/libmain.so"
# Stripped as libmain.so: the NDK builds with -g, and the debug information
# names the NDK's headers by their absolute paths, under a home directory.
"$LLVM/bin/llvm-strip" --strip-unneeded -o "$work/lib/arm64-v8a/libSDL3.so" "$deps/lib/libSDL3.so"
cp "$LLVM/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" "$work/lib/arm64-v8a/"
# libadrenotools' hook libraries (third_party/libadrenotools): they must be in
# the app's native library folder, where libadrenotools creates its namespace
# for the custom driver. extractNativeLibs is true in the manifest above.
_hook=$(find "$build" -path "${build%/}/pkg" -prune -o -path "${build%/}/apk" -prune -o -name libmain_hook.so -print -quit)
if [ -z "$_hook" ]; then echo "package_android: libadrenotools' hooks are not built (build main_hook)"; exit 1; fi
for _l in libmain_hook.so libhook_impl.so libfile_redirect_hook.so libgsl_alloc_hook.so; do
    [ -f "$(dirname "$_hook")/$_l" ] || { echo "package_android: missing $_l"; exit 1; }
    "$LLVM/bin/llvm-strip" --strip-unneeded -o "$work/lib/arm64-v8a/$_l" "$(dirname "$_hook")/$_l"
done
if grep -rlaF -e "/Users/" -e "$HOME" "$work/lib" "$work/assets"; then
    echo "package_android: a home directory path is in the files above"; exit 1
fi
if grep -qa 'spu_ovl_mp3_1A900' "$work/lib/arm64-v8a/libmain.so"; then
    echo "package_android: this build holds the firmware's MP3 decoder; run tools/lift_spu.sh without DOD3_FW_MP3 and build again"; exit 1
fi
if grep -qaF "holds libsre's own queue routines" "$work/lib/arm64-v8a/libmain.so"; then
    echo "package_android: this build holds libsre's queue routines; configure with -DDOD3_FW_LIBSRE=OFF and build again"; exit 1
fi
cp "$work/base.apk" "$work/unsigned.apk"
(cd "$work/dex" && zip -q -X "../unsigned.apk" classes.dex)
(cd "$work" && zip -q -X -r "unsigned.apk" lib)

# ---- align and sign ---------------------------------------------------------------
"$BT/zipalign" -f -P 16 4 "$work/unsigned.apk" "$work/aligned.apk"
rm -f "$out" "$out.idsig"
if [ $release = 1 ]; then
    ks=${DOD3_ANDROID_KEYSTORE:-}
    [ -f "$ks" ] || { echo "package_android --release: DOD3_ANDROID_KEYSTORE must name the release keystore"; exit 1; }
    pass=${DOD3_ANDROID_KS_PASS:-stdin}
    case $pass in env:* | file:* | stdin) ;;
        *) echo "package_android --release: DOD3_ANDROID_KS_PASS is env:<variable> or file:<path>"; exit 1 ;;
    esac
    "$BT/apksigner" sign --ks "$ks" --ks-key-alias "${DOD3_ANDROID_KEY_ALIAS:-dod3}" --ks-pass "$pass" \
        --out "$out" "$work/aligned.apk"
else
    ks=${DOD3_ANDROID_DEBUG_KEYSTORE:-$HOME/.android/debug.keystore}
    if [ ! -f "$ks" ]; then
        mkdir -p "$HOME/.android"
        "$JAVA_HOME/bin/keytool" -genkeypair -keystore "$ks" -storepass android -alias androiddebugkey \
            -keypass android -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US"
    fi
    "$BT/apksigner" sign --ks "$ks" --ks-pass pass:android --key-pass pass:android --out "$out" "$work/aligned.apk"
fi
"$BT/apksigner" verify --print-certs "$out" | tee "$work/certs.txt"
if [ $release = 1 ]; then
    # never publish a test build: no debug key, not debuggable
    if grep -q 'CN=Android Debug' "$work/certs.txt" || "$BT/aapt2" dump badging "$out" | grep -q application-debuggable; then
        rm -f "$out" "$out.idsig"
        echo "package_android --release: the APK came out debuggable or signed with the debug key"; exit 1
    fi
fi
ls -la "$out"
