#!/bin/bash
# tests/iptv/run.sh : builds the playlist test (M3U parser, Xtream login address, channel ids) and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/iptv/iptv_test.c" "$ROOT/src/core/iptv.c" -o "$OUT/iptv_test"
"$OUT/iptv_test"
# the playlists kept for Live TV (core/iptv_lists.c) with the store, network and cache stubbed; needs SDL2's headers (core/app.h)
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$ROOT/third_party/crypto" $(sdl2-config --cflags) \
  "$ROOT/tests/iptv/lists_test.c" "$ROOT/src/core/iptv_lists.c" "$ROOT/src/core/iptv.c" "$ROOT/src/core/iptv_guide.c" "$ROOT/src/core/livetv.c" \
  "$ROOT/third_party/crypto/"{sbcrypto,aes,sha256}.c "$ROOT/third_party/cjson/cJSON.c" -lz -lm -lpthread -o "$OUT/iptv_lists_test"
"$OUT/iptv_lists_test"
for how in 0 1 2; do "$OUT/iptv_lists_test" $how; done # a search is the first thing asked of a kept playlist
