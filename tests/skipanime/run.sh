#!/bin/bash
# Anime in the player: the episode's IMDb numbers from what an anime addon says, and AniSkip's times for a file's length
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
grep '^#define SKIP_BY_HAND ' "$ROOT/src/screens/player.c" > "$OUT/player_skipanime.inc"
for f in "int imdb_place" "void sk_seg" "void sk_add" "double sk_ms" "double sk_sec" "void sk_answer"; do
  sed -n "/^static $f(.*{\$/,/^}/p" "$ROOT/src/screens/player.c" >> "$OUT/player_skipanime.inc"
done
cc -std=gnu11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$OUT" -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/skipanime/skipanime_test.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/skipanime_test"
"$OUT/skipanime_test"
