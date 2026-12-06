#!/bin/bash
# Package an Android build: dist/dod3-recomp-<version>-android-arm64.apk
#
#   tools/package_android.sh [build folder]      (default build-android)
#
# Built from the SDK's own tools, without Gradle: SDL's Java classes (from
# tools/build_android_deps.sh, the same SDL as libSDL3.so) compiled with javac
# and d8, the manifest and the assets linked with aapt2, the libraries added,
# then zipalign and apksigner with the SDK's debug key (~/.android/debug.keystore,
# made here if it is missing). The activity is SDL's with the device setup's
# document picker added (src/os/android/java/.../Dod3Activity.java): it loads
# libSDL3.so and libmain.so and runs SDL_main, which is main.cpp's main.
#
# Contents: lib/arm64-v8a/{libmain.so, libSDL3.so, libc++_shared.so}; assets the
# data folder takes on the first run (src/os/linux/setup_linux.cpp): the default
# dod3.ini as committed, the controller mappings, our own shaders; the licences
# in assets/licenses; the icon, tools/make_icon.py's drawing as an adaptive icon
# (needs Pillow). Nothing from the game: its files go into the app's data
# folder through the app's own setup (the device setup).
#
# ANDROID_HOME picks the SDK (default ~/Library/Android/sdk); JAVA_HOME a JDK 17
# or newer (default Homebrew's openjdk@17).
set -euo pipefail
cd "$(dirname "$0")/.."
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
name=dod3-recomp-$ver-android-arm64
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
    package="io.github.soyjxck.dod3recomp"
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
    <application android:label="Drakengard 3 Recompiled"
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
            android:preferMinimalPostProcessing="true"
            android:configChanges="layoutDirection|locale|grammaticalGender|fontScale|fontWeightAdjustment|orientation|uiMode|screenLayout|screenSize|smallestScreenSize|keyboard|keyboardHidden|navigation">
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>
    </application>
</manifest>
EOF
git show HEAD:dod3.ini > "$work/assets/dod3.ini"   # as committed (a local one may hold your own)
cp third_party/gamecontrollerdb/gamecontrollerdb.txt "$work/assets/"
cp shaders/override/*.hlsl "$work/assets/shaders/override/"
# The licences, as the desktop packages carry them, and those of the
# libraries built into the APK (tools/build_android_deps.sh)
lic="$work/assets/licenses"
mkdir -p "$lic"
cp LICENSE "$lic/LICENSE.txt"
cp THIRD_PARTY_NOTICES.md "$lic/THIRD_PARTY_NOTICES.md"
cp ps3recomp/LICENSE "$lic/LICENSE-ps3recomp.txt"
cp third_party/imgui/LICENSE.txt "$lic/LICENSE-imgui.txt"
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
# Debuggable while there is no installer: `adb exec-in run-as <the app>` is
# how the game's files reach the app's internal storage (docs/ANDROID.md).
"$BT/aapt2" link --manifest "$work/AndroidManifest.xml" -I "$PLATFORM/android.jar" --debug-mode \
    --min-sdk-version 31 --target-sdk-version 36 -A "$work/assets" -o "$work/base.apk" "$work/res.zip"

# ---- libraries ------------------------------------------------------------------
"$LLVM/bin/llvm-strip" --strip-unneeded -o "$work/lib/arm64-v8a/libmain.so" "$build/libmain.so"
# Stripped as libmain.so: the NDK builds with -g, and the debug information
# names the NDK's headers by their absolute paths, under a home directory.
"$LLVM/bin/llvm-strip" --strip-unneeded -o "$work/lib/arm64-v8a/libSDL3.so" "$deps/lib/libSDL3.so"
cp "$LLVM/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" "$work/lib/arm64-v8a/"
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
ks=$HOME/.android/debug.keystore
if [ ! -f "$ks" ]; then
    mkdir -p "$HOME/.android"
    "$JAVA_HOME/bin/keytool" -genkeypair -keystore "$ks" -storepass android -alias androiddebugkey \
        -keypass android -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US"
fi
"$BT/zipalign" -f -P 16 4 "$work/unsigned.apk" "$work/aligned.apk"
"$BT/apksigner" sign --ks "$ks" --ks-pass pass:android --key-pass pass:android \
    --out "dist/$name.apk" "$work/aligned.apk"
"$BT/apksigner" verify "dist/$name.apk"
ls -la "dist/$name.apk"
