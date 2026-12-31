#!/bin/bash
# tests/blackbars/run.sh : the black bars that are part of a film, found from its small pictures (core/seekpreview.h)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/blackbars/blackbars_test.c" -lm -o "$OUT/blackbars_test"
"$OUT/blackbars_test"
