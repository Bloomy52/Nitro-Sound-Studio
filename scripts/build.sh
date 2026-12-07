#!/usr/bin/env bash
# Fast incremental build for day-to-day work.
#
#   scripts/build.sh              build everything (Debug) into build/dev
#   scripts/build.sh test         build, then run the tests
#   scripts/build.sh run          build, then launch the window (macOS)
#   scripts/build.sh release      optimized build into build/release
#   scripts/build.sh package      release build, then fill out/ with the app
#   scripts/build.sh clean        delete the build folder for the chosen mode
#
# Uses Ninja when installed (otherwise Makefiles), ccache when installed, and every CPU core.
set -euo pipefail
cd "$(dirname "$0")/.."

mode=debug
action=build
for arg in "$@"; do
  case "$arg" in
    release) mode=release ;;
    package) mode=release; action=package ;;
    test|run|clean|build) action=$arg ;;
    *) echo "usage: scripts/build.sh [release] [build|test|run|package|clean]" >&2; exit 2 ;;
  esac
done

dir=build/dev
type=Debug
if [ "$mode" = release ]; then dir=build/release; type=Release; fi

if [ "$action" = clean ]; then rm -rf "$dir"; echo "removed $dir"; exit 0; fi

if [ ! -f "$dir/CMakeCache.txt" ]; then
  generator=()
  if command -v ninja >/dev/null 2>&1; then generator=(-G Ninja); fi
  cmake -S . -B "$dir" -DCMAKE_BUILD_TYPE="$type" ${generator[@]+"${generator[@]}"}
fi

jobs=$( (sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4) | head -1 )
targets=()
[ "$action" = package ] && targets=(--target package-gui)
cmake --build "$dir" -j "$jobs" ${targets[@]+"${targets[@]}"}

case "$action" in
  test) ctest --test-dir "$dir" --output-on-failure -j "$jobs" ;;
  run)  open "$dir/src/gui/Nitro Sound Studio.app" ;;
esac
if command -v ccache >/dev/null 2>&1; then ccache -s | grep -iE "hit rate" | head -2 || true; fi
