#!/bin/bash
# tests/kidspages/run.sh : "See all" of a catalogue in a Kids profile (sb_catalog_page of core/stremio.c, with a made-up
# addon and a gate that stops as kidsgate.c does): every allowed title once, whichever way the addon knows its pages
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip ;;
  *) dead_strip=-Wl,--gc-sections ;;
esac
cc -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/kidspages/kidspages_test.c" "$ROOT/src/core/stremio.c" "$ROOT/src/core/videos.c" "$ROOT/src/core/addons.c" \
  "$ROOT/src/core/upnext.c" "$ROOT/src/core/reltime.c" "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lz -lm \
  -o "$OUT/kidspages_test"
"$OUT/kidspages_test"
