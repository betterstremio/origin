#!/bin/bash
# tests/tedit/run.sh : builds the text line editing test (src/ui/tedit.c, the clipboard stubbed: SDL's headers only)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/tedit/tedit_test.c" "$ROOT/src/ui/tedit.c" -o "$OUT/tedit_test"
"$OUT/tedit_test"
