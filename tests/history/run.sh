#!/bin/bash
# tests/history/run.sh : the watch history's pairing, refresh and disconnect (core/history.c) with the store and the network
# replaced by stand-ins, and Simkl's lists in My List (core/simkl_lists.c) with the library of core/stremio.c.
# Needs a C compiler and SDL2's headers.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
O="$(mktemp -d "${TMPDIR:-/tmp}/history.XXXXXX")"; trap 'rm -rf -- "$O"' EXIT
cc -std=c11 -D_GNU_SOURCE -g -O1 -w ${SB_ASAN:+-fsanitize=${SB_ASAN_SAN:-address,undefined}} $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" '-DSIMKL_CLIENT_ID="builtin"' \
  "$ROOT/tests/history_test.c" "$ROOT/src/core/history.c" "$ROOT/third_party/cjson/cJSON.c" -o "$O/history"
(cd "$O" && ASAN_OPTIONS=detect_leaks=0 ./history)
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip ;;
  *) dead_strip=-Wl,--gc-sections ;;
esac
cc -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -g -O1 -w ${SB_ASAN:+-fsanitize=${SB_ASAN_SAN:-address,undefined}} \
  $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  '-DSIMKL_CLIENT_ID="builtin"' "$ROOT/tests/history/simkl_lists_test.c" "$ROOT/src/core/simkl_lists.c" \
  "$ROOT/src/core/history.c" "$ROOT/src/core/stremio.c" "$ROOT/src/core/videos.c" "$ROOT/src/core/addons.c" \
  "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lm -o "$O/simkl_lists"
(cd "$O" && ASAN_OPTIONS=detect_leaks=0 ./simkl_lists)
