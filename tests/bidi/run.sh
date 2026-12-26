#!/bin/bash
# tests/bidi/run.sh : the order a line's letters and runs are drawn in (src/ui/bidi.c and FriBidi); SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -DHAVE_CONFIG_H -w -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  -I"$ROOT/third_party/config/fribidi" -I"$ROOT/third_party/fribidi/lib" "$ROOT/tests/bidi/bidi_test.c" \
  "$ROOT/src/ui/bidi.c" "$ROOT"/third_party/fribidi/lib/fribidi*.c -o "$OUT/bidi_test"
"$OUT/bidi_test"
