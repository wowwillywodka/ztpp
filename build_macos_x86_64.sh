#!/usr/bin/env bash
# Xcode Command Line Tools + CMake. SDL2 is built for the target architecture.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")" && pwd)
cd "$ROOT"
[ "$(uname -s)" = Darwin ] || { echo "этот скрипт предназначен для macOS" >&2; exit 1; }

ARCH=x86_64
BUILD="build-macos-$ARCH"
cmake -S . -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="$ARCH" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=10.15 -DZTPP_BUNDLED_SDL2=ON
cmake --build "$BUILD" --parallel --target ztpp
exec "$ROOT/tools/package_macos_portable.sh" "$BUILD" "$ROOT/dist/ztpp-macos-$ARCH" "$ARCH"
