#!/bin/bash
# tests/streamid/run.sh : builds the remembered-stream matching test and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/streamid/streamid_test.c" "$ROOT/src/core/streamid.c" -o "$OUT/streamid_test"
"$OUT/streamid_test"
