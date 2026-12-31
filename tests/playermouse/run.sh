#!/bin/bash
# tests/playermouse/run.sh : builds the test of the mouse over a computer's film (src/core/filmclick.h, listscroll.h)
# and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/playermouse/playermouse_test.c" -lm -o "$OUT/playermouse_test"
"$OUT/playermouse_test"
