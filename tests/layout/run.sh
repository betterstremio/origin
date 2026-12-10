#!/bin/bash
# tests/layout/run.sh : builds and runs the screen layout test (layout.h only, no libraries); SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/layout/layout.c" -lm -o "$OUT/layout_test"
"$OUT/layout_test" && echo "all passed"
