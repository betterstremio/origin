#!/bin/bash
# tests/shortcuts/run.sh : what the long press on the app's icon lists and opens (core/shortcuts.c, the app around it a stub)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -DSB_SHORTCUTS=1 \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/shortcuts/shortcuts_test.c" "$ROOT/src/core/shortcuts.c" -o "$OUT/shortcuts_test"
"$OUT/shortcuts_test"
