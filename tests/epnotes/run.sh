#!/bin/bash
# tests/epnotes/run.sh : the list of new episodes the phone is given to say (core/epnotes.c, the app around it a stub)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
gl=""; if [ "$(uname -s)" = Linux ]; then gl="-DSB_GL_ES=1"; fi # (ui/gl.h takes a Mac's header without it)
cc -std=c11 $gl -D_GNU_SOURCE -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -DSB_EP_NOTES=1 \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/epnotes/epnotes_test.c" "$ROOT/src/core/epnotes.c" -o "$OUT/epnotes_test"
"$OUT/epnotes_test"
