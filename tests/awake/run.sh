#!/bin/bash
# tests/awake/run.sh : the app open for days (core/sync.c and core/clock.c, the app around them a stub): what is asked again
# after a sleep, after a while away and as the hours go by, and the clock after 49.7 days
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
gl=""; if [ "$(uname -s)" = Linux ]; then gl="-DSB_GL_ES=1"; fi # (ui/gl.h takes a Mac's header without it)
cc -std=c11 $gl -D_GNU_SOURCE -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -Dtime=test_time \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/awake/awake_test.c" "$ROOT/src/core/sync.c" "$ROOT/src/core/clock.c" -lm -o "$OUT/awake_test"
"$OUT/awake_test"
