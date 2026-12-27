#!/bin/bash
# tests/subs2/run.sh : the second subtitle (src/core/subs2.c): which file, when, and which lines; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/subs2/subs2_test.c" "$ROOT/src/core/subs2.c" "$ROOT/src/core/subs_lang.c" -o "$OUT/subs2_test"
"$OUT/subs2_test"
