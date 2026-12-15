#!/bin/bash
# tests/audiolang/run.sh : builds the original-language lookup test (core/audiolang.c with the store, TMDB and the ids' maps
# stood in for) and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  -I"$ROOT/third_party/cjson" "$ROOT/tests/audiolang/audiolang_test.c" "$ROOT/src/core/audiolang.c" \
  "$ROOT/third_party/cjson/cJSON.c" -o "$OUT/audiolang_test"
"$OUT/audiolang_test"
