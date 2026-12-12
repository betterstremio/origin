#!/bin/bash
# tests/textcase/run.sh : builds and runs the text case test (src/ui/textcase.c alone, no libraries); SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/textcase/textcase_test.c" "$ROOT/src/ui/textcase.c" -o "$OUT/textcase_test"
"$OUT/textcase_test" && echo "all passed"
