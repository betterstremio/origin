#!/bin/bash
# tests/livetv/run.sh : builds Live TV's arithmetic test (what is on, the chips and rows, the arrows, a logo's look) and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/livetv/livetv_test.c" "$ROOT/src/core/livetv.c" "$ROOT/src/ui/palette.c" -lm -o "$OUT/livetv_test"
"$OUT/livetv_test"
