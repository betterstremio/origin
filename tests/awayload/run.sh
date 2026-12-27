#!/bin/bash
# tests/awayload/run.sh : a film that is still loading, or still being looked for, when the app goes to the back
# (src/screens/player.c). No TV, no SDL.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
sed -n '/^int player_away(void) {/,/^#if SB_BG_AUDIO/{ /^#if SB_BG_AUDIO/!p; }' "$ROOT/src/screens/player.c" > "$OUT/away_hold.inc"
sed -n '/^static double placeAsked/,/^\/\* (also for a film/{ /^\/\* (also for a film/!p; }' "$ROOT/src/screens/player.c" > "$OUT/away_save.inc"
sed -n '/^static void start_video(void) {/,/^  if (ext_handoff())/{ /^  if (ext_handoff())/!p; }' \
  "$ROOT/src/screens/player.c" > "$OUT/away_start.inc"
sed -n '/^  if (P.startBack) {/,/^  }/p' "$ROOT/src/screens/player.c" > "$OUT/away_tick.inc"
for windowed in 0 1; do
  cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -DSB_WINDOWED=$windowed -I"$OUT" -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
    "$ROOT/tests/awayload/awayload_test.c" -o "$OUT/awayload_test"
  "$OUT/awayload_test"
done
