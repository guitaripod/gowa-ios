#!/usr/bin/env bash
# Build the game as an iPadOS app (arm64, the live draw engine on vkd3d +
# MoltenVK). The settings come from .env (scripts/apple/env.sh); the iOS
# builds of the three libraries it links are made once with
# scripts/apple/ios-deps.sh. Sign and install with scripts/apple/sign-ios.sh.
#
#   scripts/apple/build-ios.sh               # log: build/logs/build-ios.log
#   scripts/apple/build-ios.sh --configure   # run CMake again first
#
# IOS_DEPS_DIR (default $WORK_DIR/deps) holds vkd3d-ios, sdl2-ios,
# moltenvk-ios and ffmpeg-ios, as ios-deps.sh leaves them.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=env.sh
. "$ROOT/scripts/apple/env.sh"

DEPS="${IOS_DEPS_DIR:-$WORK_DIR/deps}"
BUILD="$ROOT/build/ios"
LOGS="$ROOT/build/logs"
LOG="$LOGS/build-ios.log"
mkdir -p "$LOGS"
onoff() { [[ "$1" == "1" ]] && echo ON || echo OFF; }

for d in "$DEPS/vkd3d-ios/lib/libvkd3d.a" "$DEPS/sdl2-ios/lib/libSDL2.a" "$DEPS/moltenvk-ios/lib/libMoltenVK.a" \
         "$DEPS/ffmpeg-ios/lib/libavcodec.a"; do
    [[ -f "$d" ]] || { echo "missing $d: run scripts/apple/ios-deps.sh first"; exit 1; }
done

if [[ "${1:-}" == "--configure" || ! -f "$BUILD/build.ninja" ]]; then
    echo "configuring build/ios (log: $LOGS/configure-ios.log)"
    cmake -S "$ROOT" -B "$BUILD" -G Ninja \
        -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
        -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0 \
        -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
        -DCMAKE_PREFIX_PATH="$DEPS/sdl2-ios" \
        -DCMAKE_FIND_ROOT_PATH="$DEPS/sdl2-ios" \
        -DCMAKE_DISABLE_FIND_PACKAGE_glslang=ON -DCMAKE_DISABLE_FIND_PACKAGE_PkgConfig=ON \
        -DPS3RECOMP_DIR="$PS3KIT_DIR" \
        -DPS3RECOMP_FFMPEG_RUNTIME=ON -DPS3RECOMP_FFMPEG_INCLUDE_DIR="$DEPS/ffmpeg-ios/include" \
        -DPS3RECOMP_FFMPEG_STATIC_DIR="$DEPS/ffmpeg-ios" \
        -DPS3RECOMP_LD_VKD3D=ON -DPS3RECOMP_VKD3D_DIR="$DEPS/vkd3d-ios" \
        -DPS3RECOMP_MOLTENVK_LIBRARY="$DEPS/moltenvk-ios/lib/libMoltenVK.a" \
        -DPS3RECOMP_VULKAN_HEADERS_DIR="$DEPS/moltenvk-ios/include" \
        -DASCENSION_SPU_FMA="$(onoff "$SPU_FMA")" \
        -DASCENSION_SPU_XFLOAT_APPROX="$(onoff "$SPU_XFLOAT_APPROX")" \
        -DASCENSION_SPU_CODEGEN2="$(onoff "$SPU_CODEGEN2")" \
        -DASCENSION_PGO= \
        >"$LOGS/configure-ios.log" 2>&1 || { tail -n 20 "$LOGS/configure-ios.log"; exit 1; }
fi

t0=$SECONDS
set +e
ninja -C "$BUILD" ${JOBS:+-j "$JOBS"} >"$LOG" 2>&1
code=$?
set -e
echo "build $([[ $code == 0 ]] && echo OK || echo FAILED) in $((SECONDS - t0)) s (log: $LOG)"
grep -E "error:|FAILED:|fatal error" "$LOG" | head -n 15 || true
exit $code
