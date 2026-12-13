#!/bin/bash
# tests/touchmirror/run.sh : a page drawn mirrored is touched where it is seen (core/hit.c and core/touch.c as they are, the
# drawing and the app stubbed; needs SDL2 and platform GL headers); SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
gl_flags=()
if [ "$(uname -s)" = Linux ]; then
  gl_flags=(-DSB_GL_ES=1)
fi
cc -std=c11 -D_GNU_SOURCE -DSB_ADAPTIVE_LAYOUT=1 "${gl_flags[@]}" -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  $(sdl2-config --cflags) "$ROOT/tests/touchmirror/touchmirror_test.c" "$ROOT/src/core/touch.c" "$ROOT/src/core/hit.c" \
  $(sdl2-config --libs) -lm -o "$OUT/touchmirror_test"
"$OUT/touchmirror_test"
