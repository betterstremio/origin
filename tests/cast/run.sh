#!/bin/bash
# tests/cast/run.sh : a phone casting here (core/cast.c over real sockets, core/castlink.c with the app around it a stub):
# the play that waits for a profile or for the app to be in front, and long messages both ways
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
gl=""; if [ "$(uname -s)" = Linux ]; then gl="-DSB_GL_ES=1"; fi # (ui/gl.h takes a Mac's header without it)
F="-std=c11 $gl -D_GNU_SOURCE -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -Wno-deprecated-declarations -DSB_HAS_CAST=1 \
  -DTEST_PORTS=$((20000 + RANDOM % 2000 * 10)) -include $ROOT/tests/resume/ports.h -I$ROOT/src -I$ROOT/third_party/cjson"
SDL="$(sdl2-config --cflags) -I$(sdl2-config --prefix)/include"
# castlink_draw (the pairing code on the glass) is left out: it needs the whole of ui/
sed '/^\/\* the code to type on the phone: a glass pill/,$d' "$ROOT/src/core/castlink.c" > "$OUT/castlink_part.c"
cc $F $SDL -include time.h -Dclock_gettime=test_clock -c "$ROOT/src/core/cast.c" -o "$OUT/cast_part.o"
cc $F $SDL "$ROOT/tests/cast/cast_test.c" "$OUT/castlink_part.c" "$OUT/cast_part.o" "$ROOT/src/core/wsframe.c" \
  "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/cast_test"
"$OUT/cast_test"
sed -n '/^static void start_at(double pos) {/,/^}/p; /^void player_play_at(/,/^}/p' "$ROOT/src/screens/player.c" > "$OUT/cast_player.inc"
sed -n '/^  int other = P.open/,/^  } \/\* another title plays/p; /^  if (other) {/,/^  } \/\* another title while/p' \
  "$ROOT/src/screens/player.c" > "$OUT/cast_open.inc"
cc $F $SDL -I"$OUT" "$ROOT/tests/cast/player_test.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/cast_player_test"
"$OUT/cast_player_test"
