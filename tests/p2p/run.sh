#!/bin/bash
# The file a P2P stream plays, out of what the engine lists (core/p2p.c with an engine of the test's own). No network.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra ${SB_ASAN:+-g -fsanitize=address,undefined} -I"$ROOT/src" \
  -I"$ROOT/third_party/cjson" -I"$ROOT/src/platform/desktop" -include target.h $(sdl2-config --cflags) \
  "$ROOT/tests/p2p/pick_test.c" "$ROOT/src/core/clock.c" $(sdl2-config --libs) -lpthread -o "$OUT/p2p_pick_test"
"$OUT/p2p_pick_test"
