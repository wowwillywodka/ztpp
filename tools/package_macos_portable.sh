#!/usr/bin/env bash
# Упаковка обычного macOS-бинарника (не .app) со статической SDL2.
# Использование: tools/package_macos_portable.sh <build-dir> <output-dir> <arch>
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${1:?"нужен каталог сборки"}
OUT=${2:?"нужен каталог результата"}
ARCH=${3:?"нужна архитектура (arm64 или x86_64)"}

case "$BUILD" in
  /*) ;;
  *) BUILD="$ROOT/$BUILD" ;;
esac

case "$ARCH" in
  arm64|x86_64) ;;
  *) echo "неподдерживаемая архитектура: $ARCH" >&2; exit 2 ;;
esac

case "$OUT" in
  "$ROOT"/dist/*) ;;
  *) echo "каталог результата должен находиться внутри $ROOT/dist" >&2; exit 2 ;;
esac

BIN="$BUILD/ztpp"
[ -x "$BIN" ] || { echo "нет исполняемого файла: $BIN" >&2; exit 1; }

VER=$(sed -n 's/^project(ztpp VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")
[ -n "$VER" ] || { echo "не удалось определить версию из CMakeLists.txt" >&2; exit 1; }

MINOS=$("$ROOT/tools/check_macos_binary.sh" "$BIN" "$ARCH")
ARCHIVE="$ROOT/dist/ztpp-$VER-macos-$ARCH.zip"
mkdir -p "$OUT"
cp "$BIN" "$OUT/ztpp"
codesign --force --sign - "$OUT/ztpp"
codesign --verify --verbose=1 "$OUT/ztpp"

# Only archive the executable. Never pick up local ROMs or obsolete SDL dylibs.
(
  cd "$ROOT/dist"
  rm -f "$ARCHIVE"
  zip -q "$ARCHIVE" "$(basename "$OUT")/ztpp"
)
echo "== готово: $ARCHIVE (macOS $MINOS+, $ARCH)"
