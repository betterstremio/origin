#!/bin/bash
# tests/epstill/run.sh : builds the episode still test (core/epstill.h only, no libraries) and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/epstill/epstill_test.c" -o "$OUT/epstill_test"
"$OUT/epstill_test" && echo "all passed"
