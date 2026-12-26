#!/bin/bash
# tests/reviews/run.sh : builds the test of what the reviews are asked by (src/core/reviews.c) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" "$ROOT/tests/reviews/reviews_test.c" "$ROOT/third_party/cjson/cJSON.c" \
  -lm -o "$OUT/reviews_test"
"$OUT/reviews_test"
