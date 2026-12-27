#!/bin/bash
# tests/reader/run.sh : what a screen reader finds on a phone's page, and what it does there (core/reader.c with core/hit.c
# and core/touch.c as they are, the drawing and the app stubbed); SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
gl_flags=()
if [ "$(uname -s)" = Linux ]; then
  gl_flags=(-DSB_GL_ES=1)
fi
cc -std=gnu11 -D_GNU_SOURCE -DSB_ADAPTIVE_LAYOUT=1 "${gl_flags[@]}" -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  $(sdl2-config --cflags) "$ROOT/tests/reader/reader_test.c" "$ROOT/src/core/touch.c" "$ROOT/src/core/hit.c" \
  $(sdl2-config --libs) -lm -o "$OUT/reader_test"
# (macOS: as in tests/nuvio, a sanitizer build has to be told where SDL's own library is)
[ "$(uname -s)" = Darwin ] && export DYLD_FALLBACK_LIBRARY_PATH="$(sdl2-config --prefix)/lib:${DYLD_FALLBACK_LIBRARY_PATH:-$HOME/lib:/usr/local/lib:/lib:/usr/lib}"
"$OUT/reader_test"
