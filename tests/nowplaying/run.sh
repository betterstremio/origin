#!/bin/bash
# tests/nowplaying/run.sh : builds the Now Playing command queue test (platform/apple/nowplaying_queue.c, no libraries) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/nowplaying/nowplaying_test.c" "$ROOT/src/platform/apple/nowplaying_queue.c" -lpthread -o "$OUT/nowplaying_test"
"$OUT/nowplaying_test"
