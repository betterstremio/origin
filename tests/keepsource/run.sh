#!/bin/bash
# tests/keepsource/run.sh : the source a series goes on with (player.c's own functions, with best.c's reading of names)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="$ROOT/build/keepsource"; mkdir -p "$OUT"
sed -n '/^static void info_hash(/,/^static void go_next(void) {/{ /^static void go_next(void) {/!p; }' \
  "$ROOT/src/screens/player.c" > "$OUT/source.inc"
cc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$OUT" -I"$ROOT/src" -I"$ROOT/third_party/cjson" "$ROOT/tests/keepsource/keepsource_test.c" "$ROOT/src/core/best.c" \
  "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/keepsource_test"
"$OUT/keepsource_test"
