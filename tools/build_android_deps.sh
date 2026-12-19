#!/bin/bash
# The libraries the Android build links, built with the NDK for arm64-v8a.
#
#   tools/build_android_deps.sh        -> deps/android-arm64 (git-ignored)
#
#   SDL3          the activity, the window and its Vulkan surface, pads,
#                 touch and audio; libSDL3.so, shipped in the APK beside
#                 libmain.so, with SDL's own Java classes (tools/package_android.sh)
#   glslang       HLSL -> SPIR-V for the Vulkan engine's shaders, with
#                 SPIRV-Tools for its HLSL legalization passes (static)
#
# The sources are the ones tools/build_mac_deps.sh fetches (deps/src), so the
# Mac and Android builds use the same versions. ANDROID_NDK_HOME picks the NDK
# (default: the newest under ~/Library/Android/sdk/ndk); ANDROID_API the
# oldest Android the build runs on (default 31, Android 12).
set -euo pipefail
cd "$(dirname "$0")/.."
NDK=${ANDROID_NDK_HOME:-$(ls -d "$HOME"/Library/Android/sdk/ndk/* 2>/dev/null | sort -V | tail -1)}
[ -f "$NDK/build/cmake/android.toolchain.cmake" ] || { echo "build_android_deps: no NDK (ANDROID_NDK_HOME)"; exit 1; }
API=${ANDROID_API:-31}
PREFIX=$PWD/deps/android-arm64
SRC=$PWD/deps/src
SDL_TAG=release-3.4.22
KHR_TAG=vulkan-sdk-1.4.363.0      # glslang, SPIRV-Tools, SPIRV-Headers
fetch() {   # repo dir tag
    if [ -d "$2/.git" ]; then
        wanted=$(git -C "$2" rev-parse --verify "refs/tags/$3^{commit}" 2>/dev/null || true)
        if [ -z "$wanted" ] || [ "$(git -C "$2" rev-parse HEAD)" != "$wanted" ]; then
            echo "Expected $3 in $2. Move the existing checkout aside and rerun." >&2
            exit 1
        fi
        return
    fi
    git clone -q --depth 1 --branch "$3" "https://github.com/$1.git" "$2"
}
mkdir -p "$SRC" "$PREFIX"
fetch libsdl-org/SDL               "$SRC/SDL3"                                            "$SDL_TAG"
fetch KhronosGroup/glslang         "$SRC/glslang"                                         "$KHR_TAG"
fetch KhronosGroup/SPIRV-Tools     "$SRC/glslang/External/spirv-tools"                    "$KHR_TAG"
fetch KhronosGroup/SPIRV-Headers   "$SRC/glslang/External/spirv-tools/external/spirv-headers" "$KHR_TAG"
# -ffile-prefix-map: __FILE__ in the libraries' asserts and logs would otherwise
# carry this machine's source directory (a home directory) into what ships.
common=(-G Ninja -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake"
        -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM="android-$API" -DANDROID_STL=c++_shared
        -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON
        -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_PREFIX_PATH="$PREFIX"
        -DCMAKE_FIND_ROOT_PATH="$PREFIX"
        -DCMAKE_C_FLAGS="-ffile-prefix-map=$SRC=." -DCMAKE_CXX_FLAGS="-ffile-prefix-map=$SRC=.")
build() {   # name source-dir cmake-args...
    local name=$1 src=$2; shift 2
    echo "== $name"
    cmake -S "$src" -B "$SRC/build-android-$name" "${common[@]}" "$@" > "$SRC/build-android-$name.log"
    cmake --build "$SRC/build-android-$name" >> "$SRC/build-android-$name.log"
    cmake --install "$SRC/build-android-$name" >> "$SRC/build-android-$name.log"
}
build SDL3 "$SRC/SDL3" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF \
      -DSDL_EXAMPLES=OFF
build glslang "$SRC/glslang" -DBUILD_SHARED_LIBS=OFF -DENABLE_OPT=ON -DGLSLANG_TESTS=OFF \
      -DENABLE_GLSLANG_BINARIES=OFF -DGLSLANG_ENABLE_INSTALL=ON -DSPIRV_SKIP_TESTS=ON \
      -DSPIRV_SKIP_EXECUTABLES=ON
# SDL's Java side (org.libsdl.app), the same version as libSDL3.so
rm -rf "$PREFIX/java"
mkdir -p "$PREFIX/java"
cp -R "$SRC/SDL3/android-project/app/src/main/java/org" "$PREFIX/java/"
echo "deps: $PREFIX (Android $API, arm64-v8a, NDK $(basename "$NDK"))"
