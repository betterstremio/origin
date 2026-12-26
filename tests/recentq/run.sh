#!/bin/bash
# tests/recentq/run.sh : the last searches offered while the search box is empty; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/recentq/recentq_test.c" "$ROOT/src/core/recentq.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/recentq_test"
"$OUT/recentq_test"
