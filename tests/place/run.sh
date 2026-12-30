#!/bin/bash
# tests/place/run.sh : builds the test of where a title goes on from and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/place/place_test.c" "$ROOT/src/core/resume.c" -lm -o "$OUT/place_test"
"$OUT/place_test"
