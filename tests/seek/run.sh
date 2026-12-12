#!/bin/bash
# Exercise the player's seek functions without the renderer or platform video libraries.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
sed -n '/^static void seek_by(/,/^\/\* ---- picture size/{ /^\/\* ---- picture size/!p; }' \
  "$ROOT/src/screens/player.c" > "$OUT/player_seek.inc"
cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$OUT" \
  "$ROOT/tests/seek/seek_test.c" -lm -o "$OUT/seek_test"
"$OUT/seek_test" && echo "all passed"
