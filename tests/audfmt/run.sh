#!/bin/bash
# tests/audfmt/run.sh : builds the test of the info row's words for the sound (core/audfmt.h) and
# runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/audfmt/audfmt_test.c" -o "$OUT/audfmt_test"
"$OUT/audfmt_test"
