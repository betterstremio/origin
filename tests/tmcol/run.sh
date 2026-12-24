#!/bin/bash
# tests/tmcol/run.sh : builds the movie-collection lookup test (core/tmcol.c with TMDB stood in for) and runs it;
# SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  -I"$ROOT/third_party/cjson" "$ROOT/tests/tmcol/tmcol_test.c" "$ROOT/src/core/tmcol.c" "$ROOT/third_party/cjson/cJSON.c" \
  -o "$OUT/tmcol_test"
"$OUT/tmcol_test"
