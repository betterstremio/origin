#!/bin/bash
# tests/tizen-player/run.sh : the Samsung player (src/platform/tizen/video_tizen.c) with a made-up media player that keeps the
# rules of Samsung's header: jumps, Home while a film loads, errors, stalls, the end. No TV, no SDL.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=gnu11 -D_GNU_SOURCE -DSB_TPK=1 -O1 -g -w ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/tests/tizen-player/stub" -I"$ROOT/src" -I"$ROOT/src/platform/tizen" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/tizen-player/player_test.c" "$ROOT/src/platform/tizen/alternate_audio.c" -o "$OUT/tizen_player_test" \
  -lpthread -ldl -lm
"$OUT/tizen_player_test" "$@" 2>/dev/null
