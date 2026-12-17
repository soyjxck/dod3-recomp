#!/bin/bash
# Android PGO helper for Drakengard 3 Recompiled (lifted PPU code).
#
# Usage:
#   tools/pgo_android.sh generate [--release]
#       Configures & builds build-android-pgo with -DDOD3_PGO=generate (-j2)
#       and packages/signs the PGO-instrumented APK via tools/package_android.sh.
#
#   tools/pgo_android.sh pull [serial]
#       Pulls .profraw files from io.github.soyjxck.dod3recomp (both run-as
#       internal storage and /sdcard/Android/data/.../files/) via adb and merges
#       them into build-android-pgo/lifted.profdata with NDK llvm-profdata.
#
#   tools/pgo_android.sh use [--release] [profdata]
#       Configures & builds build-android-pgo-opt with
#       -DDOD3_PGO=use:<profdata> (-j2; default build-android-pgo/lifted.profdata)
#       and packages/signs the PGO-optimized APK via tools/package_android.sh.
set -euo pipefail
cd "$(dirname "$0")/.."

PKG=io.github.soyjxck.dod3recomp
API=${ANDROID_API:-31}
JOBS=${DOD3_PGO_JOBS:-2}
PGO_DIR=build-android-pgo
OPT_DIR=build-android-pgo-opt
PROFDATA="$PWD/$PGO_DIR/lifted.profdata"

find_sdk() {
    if [ -n "${ANDROID_HOME:-}" ] && [ -d "$ANDROID_HOME" ]; then
        echo "$ANDROID_HOME"; return
    fi
    for d in "$HOME/Library/Android/sdk" "$HOME/Android/Sdk" "$HOME/.local/opt/android-sdk"; do
        if [ -d "$d" ]; then echo "$d"; return; fi
    done
}

find_ndk() {
    if [ -n "${ANDROID_NDK_HOME:-}" ] && [ -f "$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" ]; then
        echo "$ANDROID_NDK_HOME"; return
    fi
    if [ -f "$HOME/.local/opt/android-ndk/build/cmake/android.toolchain.cmake" ]; then
        echo "$HOME/.local/opt/android-ndk"; return
    fi
    local sdk=${1:-}
    if [ -n "$sdk" ] && compgen -G "$sdk/ndk/*" > /dev/null; then
        ls -d "$sdk"/ndk/* | sort -V | tail -1
        return
    fi
}

find_java() {
    if [ -n "${JAVA_HOME:-}" ] && [ -x "$JAVA_HOME/bin/javac" ]; then
        echo "$JAVA_HOME"; return
    fi
    for d in /opt/homebrew/opt/openjdk@17 "$HOME/.local/opt/jdk21" "$HOME/.local/opt/jdk25" /usr/lib/jvm/default-java; do
        if [ -x "$d/bin/javac" ]; then echo "$d"; return; fi
    done
}

setup_toolchain_env() {
    local sdk ndk java
    sdk=$(find_sdk || true)
    ndk=$(find_ndk "$sdk" || true)
    java=$(find_java || true)
    [ -n "$sdk" ] || { echo "pgo_android: Android SDK not found (set ANDROID_HOME)"; exit 1; }
    [ -f "$ndk/build/cmake/android.toolchain.cmake" ] || { echo "pgo_android: Android NDK not found (set ANDROID_NDK_HOME)"; exit 1; }
    [ -n "$java" ] || { echo "pgo_android: JDK not found (set JAVA_HOME)"; exit 1; }
    export ANDROID_HOME="$sdk"
    export ANDROID_NDK_HOME="$ndk"
    export JAVA_HOME="$java"
    export DOD3_SPIRV_CACHE=${DOD3_SPIRV_CACHE:-none}
}

find_llvm_profdata() {
    local sdk ndk llvm profdata
    sdk=$(find_sdk || true)
    ndk=$(find_ndk "$sdk" || true)
    [ -n "$ndk" ] || { echo "pgo_android: Android NDK not found (set ANDROID_NDK_HOME)"; exit 1; }
    llvm=$(ls -d "$ndk"/toolchains/llvm/prebuilt/* | head -n 1)
    profdata="$llvm/bin/llvm-profdata"
    [ -x "$profdata" ] || { echo "pgo_android: llvm-profdata not found at $profdata"; exit 1; }
    echo "$profdata"
}

configure_and_build() {
    local bdir=$1 pgo_arg=$2
    [ -d "$PWD/deps/android-arm64/java" ] || {
        echo "pgo_android: deps/android-arm64 missing; run tools/build_android_deps.sh first"
        exit 1
    }
    cmake -S . -B "$bdir" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DDOD3_EBOOT=101 -DRECOMP_DIR="$PWD/recompiled_101" \
        -DDOD3_FW_LIBSRE=OFF \
        -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM="android-$API" -DANDROID_STL=c++_shared \
        -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON \
        -DCMAKE_PREFIX_PATH="$PWD/deps/android-arm64" \
        -DCMAKE_FIND_ROOT_PATH="$PWD/deps/android-arm64" \
        -DDOD3_PGO="$pgo_arg"
    cmake --build "$bdir" -- -j"$JOBS"
}

cmd_generate() {
    local pkg_args=()
    if [ "${1:-}" = "--release" ]; then
        pkg_args+=(--release)
        shift
    fi
    setup_toolchain_env
    configure_and_build "$PGO_DIR" "generate"
    tools/package_android.sh ${pkg_args[@]+"${pkg_args[@]}"} "$PGO_DIR"
    echo "pgo_android: instrumented APK ready. Install, play a session, then run: tools/pgo_android.sh pull [serial]"
}

cmd_pull() {
    local serial=${1:-}
    local adb_cmd=(adb)
    if [ -n "$serial" ]; then
        adb_cmd+=(-s "$serial")
    fi
    command -v adb > /dev/null 2>&1 || { echo "pgo_android: adb not found in PATH"; exit 1; }
    local llvm_profdata
    llvm_profdata=$(find_llvm_profdata)

    local raw_dir="$PGO_DIR/profraw"
    rm -rf "$raw_dir"
    mkdir -p "$raw_dir"

    local count=0
    # 1) Internal app storage via run-as (debug APK)
    local run_as_files
    run_as_files=$("${adb_cmd[@]}" shell "run-as $PKG sh -c 'find files . -maxdepth 3 -name \"*.profraw\" 2>/dev/null'" 2>/dev/null | tr -d '\r' | awk '!seen[$0]++' || true)
    if [ -n "$run_as_files" ]; then
        while IFS= read -r rel; do
            [ -n "$rel" ] || continue
            local out="$raw_dir/int_${count}_$(basename "$rel")"
            if "${adb_cmd[@]}" exec-out run-as "$PKG" cat "$rel" > "$out" 2>/dev/null && [ -s "$out" ]; then
                echo "pulled (run-as): $rel -> $out"
                count=$((count + 1))
            else
                rm -f "$out"
            fi
        done <<< "$run_as_files"
    fi

    # 2) External app data storage (/sdcard/Android/data/<pkg>/files/)
    local ext_dir="/sdcard/Android/data/$PKG/files"
    local ext_files
    ext_files=$("${adb_cmd[@]}" shell "find '$ext_dir' -maxdepth 3 -name '*.profraw' 2>/dev/null" 2>/dev/null | tr -d '\r' || true)
    if [ -n "$ext_files" ]; then
        while IFS= read -r remote; do
            [ -n "$remote" ] || continue
            local out="$raw_dir/ext_${count}_$(basename "$remote")"
            if "${adb_cmd[@]}" pull "$remote" "$out" > /dev/null 2>&1 && [ -s "$out" ]; then
                echo "pulled (sdcard): $remote -> $out"
                count=$((count + 1))
            else
                rm -f "$out"
            fi
        done <<< "$ext_files"
    fi

    if [ "$count" -eq 0 ]; then
        echo "pgo_android: no .profraw files found on device for $PKG"
        echo "  checked: run-as $PKG (files/) and $ext_dir"
        exit 1
    fi

    "$llvm_profdata" merge -output="$PROFDATA" "$raw_dir"/*.profraw
    echo "pgo_android: merged $count .profraw file(s) -> $PROFDATA"
}

cmd_use() {
    local pkg_args=()
    if [ "${1:-}" = "--release" ]; then
        pkg_args+=(--release)
        shift
    fi
    local prof=${1:-$PROFDATA}
    if [ ! -f "$prof" ]; then
        echo "pgo_android: profile not found at $prof (run 'tools/pgo_android.sh pull' first)"
        exit 1
    fi
    prof=$(cd "$(dirname "$prof")" && printf '%s/%s' "$PWD" "$(basename "$prof")")
    setup_toolchain_env
    configure_and_build "$OPT_DIR" "use:$prof"
    tools/package_android.sh ${pkg_args[@]+"${pkg_args[@]}"} "$OPT_DIR"
    echo "pgo_android: PGO-optimized APK packaged from $OPT_DIR"
}

usage() {
    cat <<'EOF'
Usage: tools/pgo_android.sh <generate|pull|use> [options]
  generate [--release]          Build & package PGO-instrumented APK (build-android-pgo)
  pull [serial]                 Pull .profraw via adb and merge into build-android-pgo/lifted.profdata
  use [--release] [profdata]    Build & package PGO-optimized APK (build-android-pgo-opt)
EOF
}

case "${1:-}" in
    generate) shift; cmd_generate "$@" ;;
    pull)     shift; cmd_pull "$@" ;;
    use)      shift; cmd_use "$@" ;;
    -h|--help|help|"") usage; [ -n "${1:-}" ] || exit 1 ;;
    *) echo "pgo_android: unknown command: $1" >&2; usage; exit 1 ;;
esac
