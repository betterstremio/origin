#!/bin/bash
# tests/contain/run.sh : builds and runs the logo-on-a-plate test (src/ui/img_contain.c alone, no libraries); SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/contain/contain_test.c" "$ROOT/src/ui/img_contain.c" -lm -o "$OUT/contain_test"
"$OUT/contain_test" && echo "all passed"
