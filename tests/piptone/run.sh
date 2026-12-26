#!/bin/bash
# tests/piptone/run.sh : the HDR to SDR mapping of the picture in picture window (platform/ios/pip_tone.c, no libraries)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O2 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/piptone/piptone_test.c" "$ROOT/src/platform/ios/pip_tone.c" -lm -o "$OUT/piptone_test"
"$OUT/piptone_test"
