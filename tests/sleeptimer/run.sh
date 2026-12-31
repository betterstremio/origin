#!/bin/bash
# tests/sleeptimer/run.sh : the player's sleep timer (core/sleeptimer.h)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
# the player's own two places that pause the film (src/screens/player.c), over a stand-in for the video
sed -n '/^static int sleep_waits(void) {/,/^}/p' "$ROOT/src/screens/player.c" > "$OUT/sleep_waits.inc" # (what the timer waits for, when it does)
sed -n '/^void player_away_save(int leaving) {/,/^}/p' "$ROOT/src/screens/player.c" > "$OUT/sleep_away.inc"
sed -n '/^static void sleep_timer_tick(void) {/,/^}/p' "$ROOT/src/screens/player.c" > "$OUT/sleep_tick.inc"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" "$ROOT/tests/sleeptimer/sleeptimer_test.c" -o "$OUT/sleeptimer_test"
"$OUT/sleeptimer_test"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$OUT" -I"$ROOT/src" "$ROOT/tests/sleeptimer/pause_test.c" -o "$OUT/sleep_pause_test"
"$OUT/sleep_pause_test"
