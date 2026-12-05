#!/usr/bin/env bash
# Build the game for macOS (Apple silicon, Metal). The settings come from .env
# (scripts/apple/env.sh). Needs Xcode, CMake, Ninja and, from Homebrew,
# sdl2 (or sdl2-compat), glslang, spirv-cross and ffmpeg.
#
#   scripts/apple/build.sh               # log: build/logs/build-macos.log
#   scripts/apple/build.sh --configure   # run CMake again first
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=env.sh
. "$ROOT/scripts/apple/env.sh"

BUILD="$ROOT/build/macos"
LOGS="$ROOT/build/logs"
LOG="$LOGS/build-macos.log"
mkdir -p "$LOGS"
onoff() { [[ "$1" == "1" ]] && echo ON || echo OFF; }

if [[ "${1:-}" == "--configure" || ! -f "$BUILD/build.ninja" ]]; then
    BREW="$(brew --prefix 2>/dev/null || echo /opt/homebrew)"
    echo "configuring build/macos (log: $LOGS/configure-macos.log)"
    cmake -S "$ROOT" -B "$BUILD" -G Ninja \
        -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
        -DCMAKE_OSX_ARCHITECTURES=arm64 \
        -DCMAKE_PREFIX_PATH="$BREW" \
        -DPS3RECOMP_DIR="$PS3KIT_DIR" \
        -DPS3RECOMP_FFMPEG_RUNTIME=ON -DPS3RECOMP_FFMPEG_INCLUDE_DIR="$BREW/include" \
        -DASCENSION_SPU_FMA="$(onoff "$SPU_FMA")" \
        -DASCENSION_SPU_XFLOAT_APPROX="$(onoff "$SPU_XFLOAT_APPROX")" \
        -DASCENSION_SPU_CODEGEN2="$(onoff "$SPU_CODEGEN2")" \
        -DASCENSION_PGO= \
        >"$LOGS/configure-macos.log" 2>&1 || { tail -n 20 "$LOGS/configure-macos.log"; exit 1; }
fi

t0=$SECONDS
set +e
ninja -C "$BUILD" ${JOBS:+-j "$JOBS"} >"$LOG" 2>&1
code=$?
set -e
echo "build $([[ $code == 0 ]] && echo OK || echo FAILED) in $((SECONDS - t0)) s (log: $LOG)"
grep -E "error:|FAILED:|fatal error" "$LOG" | head -n 15 || true
exit $code
