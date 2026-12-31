#!/bin/bash
# tests/ownart/run.sh : builds the test of the pictures chosen for a title (core/ownart.c, the store stood in for) and
# runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  -I"$ROOT/third_party/cjson" "$ROOT/tests/ownart/ownart_test.c" "$ROOT/src/core/ownart.c" "$ROOT/third_party/cjson/cJSON.c" \
  -o "$OUT/ownart_test"
"$OUT/ownart_test"
