#!/bin/bash
# tests/sysfont/run.sh : builds and runs the system font test (src/ui/sysfont.c alone, no libraries; the fonts it reads
# are made by the test itself); SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
# the reader on mutated font files first (offsets, lengths and counts at their edges, cut and grown files)
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/fuzz/sysfont_fuzz.c" "$ROOT/src/ui/sysfont.c" -o "$OUT/sysfont_fuzz"
"$OUT/sysfont_fuzz" 2000 1
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/sysfont/sysfont_test.c" "$ROOT/src/ui/sysfont.c" -o "$OUT/sysfont_test"
"$OUT/sysfont_test" && echo "all passed"
