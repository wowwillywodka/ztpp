#!/usr/bin/env bash
# Print the deployment target from the binary, for use in Info.plist.
set -euo pipefail
bin=${1:?missing binary}
arch=$(lipo -archs "$bin")
case "$arch" in
  arm64) target=11.0 ;;
  x86_64) target=10.15 ;;
  *) echo "Expected a single arm64 or x86_64 binary, got $arch" >&2; exit 1 ;;
esac
if [ "$arch" != "${2:-$arch}" ]; then
  echo "Expected $2, got $arch" >&2
  exit 1
fi

minos=$(otool -l "$bin" | awk '$1 == "minos" {print $2}')
if [ "$minos" != "$target" ]; then
  echo "Expected macOS $target for $arch, got ${minos:-unknown}. Run build_macos_$arch.sh" >&2
  exit 1
fi

# A Homebrew SDL2 shim can also pull in a newer SDL3 at runtime.
otool -L "$bin" | awk '
  NR > 1 && $1 !~ /^\/(System\/Library|usr\/lib)\// {
    print "Non-system dependency: " $1 ". Build with -DZTPP_BUNDLED_SDL2=ON" > "/dev/stderr"
    failed = 1
  }
  END { exit failed }
'
echo "$minos"
