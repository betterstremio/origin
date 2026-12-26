#!/bin/bash
# tests/convwait/run.sh : when a converted stream (DTS, TrueHD) that shows no picture is given up (src/screens/player.c)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
sed -n '/^static void conv_watch(void) {/,/^}/p' "$ROOT/src/screens/player.c" > "$OUT/conv_watch.inc"
sed -n '/^  if (P.dts.conv == 2 && !P.failed &&$/,/dts_conv_failed(/{ /dts_conv_failed(/!p; }' \
  "$ROOT/src/screens/player.c" > "$OUT/conv_giveup.inc"
cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -DSB_WEBOS=1 -I"$OUT" -I"$ROOT/src" \
  "$ROOT/tests/convwait/convwait_test.c" -o "$OUT/convwait_test"
"$OUT/convwait_test"
