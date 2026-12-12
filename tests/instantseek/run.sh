#!/bin/bash
# Exercise the player's seek timing without the renderer or platform video libraries.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
sed -n '/^\/\* ---- seeking:/,/^\/\* ---- picture size/{ /^\/\* ---- picture size/!p; }' \
  "$ROOT/src/screens/player.c" > "$OUT/player_instantseek.inc"
cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$OUT" \
  "$ROOT/tests/instantseek/instantseek_test.c" -lm -o "$OUT/instantseek_test"
"$OUT/instantseek_test"
for platform in windows/video_win apple/video_apple; do
  source="$ROOT/src/platform/$platform.c"
  name="${platform%%/*}"
  sed -n '/^void video_seek(double/,/^double video_duration(/{ /^double video_duration(/!p; }' \
    "$source" > "$OUT/platform_seek_api.inc"
  sed -n '/^  if (seekTarget >= 0 && !seekSent && S.loaded) {/,/^  if (V\.on) {/{ /^  if (V\.on) {/!p; }' \
    "$source" > "$OUT/platform_seek_pump.inc"
  cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$OUT" \
    "$ROOT/tests/instantseek/mpv_seek_test.c" -lm -o "$OUT/${name}_seek_test"
  "$OUT/${name}_seek_test"
done
echo "all passed"
