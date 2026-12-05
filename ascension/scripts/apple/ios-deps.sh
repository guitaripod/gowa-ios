#!/usr/bin/env bash
# Build the three libraries the iPadOS app links, as static arm64 iOS
# libraries, into IOS_DEPS_DIR (default $WORK_DIR/deps): MoltenVK (Vulkan on
# Metal), vkd3d (D3D12 on Vulkan), SDL2 (pads and audio) and FFmpeg's
# MPEG-2 and H.264 decoders (the game's movies). Needs Xcode,
# CMake, Ninja, autotools, and Homebrew's bison and vulkan-headers. Each one
# is skipped once built; delete its directory to build it again.
#
#   scripts/apple/ios-deps.sh    # logs: build/logs/ios-deps-*.log
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=env.sh
. "$ROOT/scripts/apple/env.sh"

DEPS="${IOS_DEPS_DIR:-$WORK_DIR/deps}"
SRC="$DEPS/src"
LOGS="$ROOT/build/logs"
BREW="$(brew --prefix 2>/dev/null || echo /opt/homebrew)"
MOLTENVK_TAG=v1.4.2
VKD3D_VERSION=2.2
SDL2_TAG=release-2.32.10
FFMPEG_TAG=n9.0.3
MIN_IOS=18.0
mkdir -p "$SRC" "$LOGS"

if [[ ! -f "$DEPS/moltenvk-ios/lib/libMoltenVK.a" ]]; then
    echo "MoltenVK $MOLTENVK_TAG (log: $LOGS/ios-deps-moltenvk.log, ~20 min)"
    rm -rf "$SRC/MoltenVK"
    git clone -q --depth 1 --branch "$MOLTENVK_TAG" https://github.com/KhronosGroup/MoltenVK.git "$SRC/MoltenVK"
    (cd "$SRC/MoltenVK" && ./fetchDependencies --ios && make ios) >"$LOGS/ios-deps-moltenvk.log" 2>&1
    pkg="$SRC/MoltenVK/Package/Release/MoltenVK"
    mkdir -p "$DEPS/moltenvk-ios/lib"
    cp "$pkg/static/MoltenVK.xcframework/ios-arm64/libMoltenVK.a" "$DEPS/moltenvk-ios/lib/"
    rm -rf "$DEPS/moltenvk-ios/include"
    cp -R "$pkg/include" "$DEPS/moltenvk-ios/include"
fi

if [[ ! -f "$DEPS/vkd3d-ios/lib/libvkd3d.a" ]]; then
    echo "vkd3d $VKD3D_VERSION (log: $LOGS/ios-deps-vkd3d.log)"
    if [[ ! -d "$SRC/vkd3d-$VKD3D_VERSION" ]]; then
        curl -fsSL "https://dl.winehq.org/vkd3d/source/vkd3d-$VKD3D_VERSION.tar.xz" -o "$SRC/vkd3d-$VKD3D_VERSION.tar.xz"
        tar -xJf "$SRC/vkd3d-$VKD3D_VERSION.tar.xz" -C "$SRC"
    fi
    hdrs="$DEPS/ios-hdrs"
    mkdir -p "$hdrs"
    ln -sfn "$DEPS/moltenvk-ios/include/vulkan" "$hdrs/vulkan"
    ln -sfn "$DEPS/moltenvk-ios/include/vk_video" "$hdrs/vk_video"
    ln -sfn "$BREW/include/spirv" "$hdrs/spirv"
    sdk="$(xcrun -sdk iphoneos --show-sdk-path)"
    b="$SRC/vkd3d-$VKD3D_VERSION/build-ios"
    rm -rf "$b" && mkdir -p "$b"
    (cd "$b" && ../configure --host=aarch64-apple-darwin --prefix="$DEPS/vkd3d-ios" \
        --enable-static --disable-shared --disable-tests --disable-doxygen-doc \
        --without-ncurses --without-xcb --without-opengl \
        ac_cv_lib_soname_MoltenVK=libMoltenVK.dylib BISON="$BREW/opt/bison/bin/bison" \
        CC="$(xcrun -sdk iphoneos -f clang) -arch arm64 -isysroot $sdk -miphoneos-version-min=$MIN_IOS" \
        CPPFLAGS="-I$hdrs" CFLAGS="-O2" && make -j"${JOBS:-8}" install) >"$LOGS/ios-deps-vkd3d.log" 2>&1
    for h in "$SRC/vkd3d-$VKD3D_VERSION"/include/vkd3d_dxgi*.h; do
        [[ -f "$DEPS/vkd3d-ios/include/vkd3d/$(basename "$h")" ]] || cp "$h" "$DEPS/vkd3d-ios/include/vkd3d/"
    done
fi

if [[ ! -f "$DEPS/sdl2-ios/lib/libSDL2.a" ]]; then
    echo "SDL2 $SDL2_TAG (log: $LOGS/ios-deps-sdl2.log)"
    rm -rf "$SRC/SDL2"
    git clone -q --depth 1 --branch "$SDL2_TAG" https://github.com/libsdl-org/SDL.git "$SRC/SDL2"
    (cmake -S "$SRC/SDL2" -B "$SRC/SDL2/build-ios" -G Ninja \
        -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_ARCHITECTURES=arm64 \
        -DCMAKE_OSX_DEPLOYMENT_TARGET="$MIN_IOS" -DCMAKE_BUILD_TYPE=Release \
        -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST=OFF -DSDL_OPENGLES=OFF -DSDL_OPENGL=OFF \
        -DCMAKE_INSTALL_PREFIX="$DEPS/sdl2-ios" && ninja -C "$SRC/SDL2/build-ios" install) \
        >"$LOGS/ios-deps-sdl2.log" 2>&1
fi

if [[ ! -f "$DEPS/ffmpeg-ios/lib/libavcodec.a" ]]; then
    echo "FFmpeg $FFMPEG_TAG decoders (log: $LOGS/ios-deps-ffmpeg.log)"
    rm -rf "$SRC/ffmpeg"
    git clone -q --depth 1 --branch "$FFMPEG_TAG" https://github.com/FFmpeg/FFmpeg.git "$SRC/ffmpeg"
    sdk="$(xcrun -sdk iphoneos --show-sdk-path)"
    (cd "$SRC/ffmpeg" && ./configure --prefix="$DEPS/ffmpeg-ios" --enable-cross-compile --target-os=darwin \
        --arch=aarch64 --cc="$(xcrun -sdk iphoneos -f clang)" --sysroot="$sdk" \
        --extra-cflags="-arch arm64 -miphoneos-version-min=$MIN_IOS" \
        --extra-ldflags="-arch arm64 -miphoneos-version-min=$MIN_IOS" \
        --enable-static --disable-shared --disable-programs --disable-doc --disable-everything \
        --disable-avdevice --disable-avformat --disable-swscale --disable-swresample --disable-avfilter \
        --disable-network --disable-autodetect --enable-decoder=mpeg2video,h264 \
        && make -j"${JOBS:-8}" install) >"$LOGS/ios-deps-ffmpeg.log" 2>&1
fi

echo "iOS libraries ready in $DEPS: moltenvk-ios, vkd3d-ios, sdl2-ios, ffmpeg-ios"
