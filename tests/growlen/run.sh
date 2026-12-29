#!/bin/bash
# tests/growlen/run.sh : builds the test of a length that is not known and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/growlen/growlen_test.c" -lm -o "$OUT/growlen_test"
"$OUT/growlen_test"
