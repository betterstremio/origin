#!/bin/bash
# tests/volwheel/run.sh : builds the wheel-to-volume test (src/core/volwheel.h) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/volwheel/volwheel_test.c" -lm -o "$OUT/volwheel_test"
"$OUT/volwheel_test"
