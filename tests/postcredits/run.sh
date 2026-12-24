#!/bin/bash
# tests/postcredits/run.sh : builds the Skip credits test (src/core/postcredits.h, no app) and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/postcredits/postcredits_test.c" -o "$OUT/postcredits_test" -lm
"$OUT/postcredits_test"
