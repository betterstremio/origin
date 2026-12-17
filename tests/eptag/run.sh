#!/bin/bash
# tests/eptag/run.sh : builds the episode badge test (core/eptag.h only, no libraries) and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/eptag/eptag_test.c" -o "$OUT/eptag_test"
"$OUT/eptag_test" && echo "all passed"
