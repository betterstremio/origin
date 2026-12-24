#!/bin/bash
# tests/framestep/run.sh : builds the frame time test (core/framestep.c, no libraries) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/framestep/framestep_test.c" "$ROOT/src/core/framestep.c" -lm -o "$OUT/framestep_test"
"$OUT/framestep_test"
