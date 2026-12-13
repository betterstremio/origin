#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
sed -n '/^static const float PH_RATES/,/^\/\* ---- phone controls ----/{ /^\/\* ---- phone controls ----/!p; }' \
  "$ROOT/src/screens/player.c" > "$OUT/player_holdboost.inc"
sed -n '/^  float a = P.playHoldA.v;/,/^  if (!form_touch())/{ /^  if (!form_touch())/!p; }' \
  "$ROOT/src/screens/player.c" > "$OUT/player_hold_notice.inc"
cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$OUT" \
  "$ROOT/tests/holdboost/holdboost_test.c" -lm -o "$OUT/holdboost_test"
"$OUT/holdboost_test"
for platform in windows/video_win apple/video_apple; do
  sed -n '/^int video_set_rate(float rate)/,/^int video_rate_supported(void)/{ /^int video_rate_supported(void)/!p; }' \
    "$ROOT/src/platform/$platform.c" > "$OUT/platform_rate.inc"
  cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$OUT" \
    "$ROOT/tests/holdboost/mpv_rate_test.c" -o "$OUT/${platform%%/*}_rate_test"
  "$OUT/${platform%%/*}_rate_test"
done
echo "all passed"
