#!/bin/bash
# tests/ahead/run.sh : builds the test of the answers asked for ahead (src/core/ahead.c) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/ahead/ahead_test.c" -o "$OUT/ahead_test"
"$OUT/ahead_test"
