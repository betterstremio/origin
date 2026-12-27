#!/bin/bash
# tests/hidden/run.sh : the titles put away as "Not interested" (core/hidden.c) and the rows of the pages without them
# (screens/board.c, its row handling only: the linker drops the rest, which a sanitizer build would keep, so that one
# is built plain); SB_ASAN=1 for a sanitizer build of the first
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip ;;
  *) dead_strip=-Wl,--gc-sections ;;
esac
gl=""; if [ "$(uname -s)" = Linux ]; then gl="-DSB_GL_ES=1"; fi # (ui/gl.h takes a Mac's header without it)
F="-std=c11 -D_GNU_SOURCE $gl -O1 -g -I$ROOT/src -I$ROOT/third_party/cjson"
SDL="$(sdl2-config --cflags) -I$(sdl2-config --prefix)/include"
cc $F $SDL -Wall -Wextra ${SB_ASAN:+-fsanitize=address,undefined} "$ROOT/tests/hidden/hidden_test.c" \
  "$ROOT/src/core/hidden.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/hidden_test"
"$OUT/hidden_test"
cc $F $SDL -w -ffunction-sections -fdata-sections "$ROOT/tests/hidden/rows_test.c" "$ROOT/src/core/hidden.c" \
  "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lm -o "$OUT/hidden_rows_test"
"$OUT/hidden_rows_test"
