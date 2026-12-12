#!/bin/bash
# tests/swipe/run.sh : builds the Siri Remote swipe test (core/swipe.c, no libraries) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/swipe/swipe_test.c" "$ROOT/src/core/swipe.c" -lm -o "$OUT/swipe_test"
"$OUT/swipe_test"
