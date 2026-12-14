#!/usr/bin/env bash
# Seed dynamically loaded SDL dependencies before recursive PE import scanning.
set -euo pipefail

root=${1:?Usage: stage_windows_sdl_runtime.sh distribution-directory}
prefix=${MINGW_PREFIX:?Run this script in an MSYS2 MinGW environment}
test -d "$root"
package=$(pacman -Qqo "$prefix/bin/SDL2.dll")
case "$package" in
  *-sdl2-compat)
    # SDL2.dll uses LoadLibrary, so objdump cannot discover this dependency.
    test -f "$prefix/bin/SDL3.dll" || {
      echo "Missing SDL3.dll required by $package" >&2
      exit 1
    }
    cp "$prefix/bin/SDL3.dll" "$root/"
    ;;
esac
