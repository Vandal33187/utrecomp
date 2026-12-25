#!/bin/sh
# Builds SDL2 and FreeType for the macOS release into build/deps/prefix, universal for Apple silicon and Intel.
# Homebrew's are built for the machine's own macOS and chip, so an app bundling them won't start anywhere else.
set -e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEPS=$ROOT/build/deps
PREFIX=$DEPS/prefix
TARGET=11.0
ARCHS="arm64;x86_64"
SDL_VERSION=2.32.10
FT_VERSION=2.13.3

# file names in error messages are relative, not full paths from the PC that built it
export CFLAGS="-ffile-prefix-map=$DEPS/src/="
export OBJCFLAGS="$CFLAGS"

rm -rf "$PREFIX" "$DEPS/build-sdl2" "$DEPS/build-freetype"
mkdir -p "$DEPS/src"
cd "$DEPS/src"

[ -f SDL2-$SDL_VERSION.tar.gz ] || curl -sSLO https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL2-$SDL_VERSION.tar.gz
[ -f freetype-$FT_VERSION.tar.xz ] || curl -sSLO https://download.savannah.gnu.org/releases/freetype/freetype-$FT_VERSION.tar.xz
[ -d SDL2-$SDL_VERSION ] || tar xf SDL2-$SDL_VERSION.tar.gz
[ -d freetype-$FT_VERSION ] || tar xf freetype-$FT_VERSION.tar.xz

cmake -S SDL2-$SDL_VERSION -B "$DEPS/build-sdl2" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=$TARGET -DCMAKE_OSX_ARCHITECTURES="$ARCHS" -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF
cmake --build "$DEPS/build-sdl2"
cmake --install "$DEPS/build-sdl2"

# static, and without the optional png/brotli/bzip2/harfbuzz support nothing here needs
cmake -S freetype-$FT_VERSION -B "$DEPS/build-freetype" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=$TARGET -DCMAKE_OSX_ARCHITECTURES="$ARCHS" -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DBUILD_SHARED_LIBS=OFF \
    -DFT_DISABLE_PNG=ON -DFT_DISABLE_BROTLI=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_ZLIB=ON
cmake --build "$DEPS/build-freetype"
cmake --install "$DEPS/build-freetype"
