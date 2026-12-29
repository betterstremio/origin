#!/bin/bash
# tests/pgs/run.sh : a disc's subtitles (PGS): the decoder (src/core/pgs.c) with sets built by the test, and the reader
# (src/core/mkvsubs.c) with such a track in a small Matroska file; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
CF=(-std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-missing-field-initializers -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src")
"${CC:-cc}" "${CF[@]}" "$ROOT/tests/pgs/pgs_test.c" "$ROOT/src/core/pgs.c" -o "$OUT/pgs_test" -lm
"$OUT/pgs_test"
"${CC:-cc}" "${CF[@]}" -DSB_PICTURE_SUBS=1 $(sdl2-config --cflags) ${EXTRA_CFLAGS:-} "$ROOT/tests/pgs/pgs_mkv_test.c" "$ROOT/src/core/mkvsubs.c" \
  "$ROOT/src/core/pgs.c" -lz -lm -lpthread -o "$OUT/pgs_mkv_test" 2>"$OUT/pgs_mkv_test.log" || { cat "$OUT/pgs_mkv_test.log"; exit 1; }
"$OUT/pgs_mkv_test" 2>"$OUT/pgs_mkv_test.log" || { cat "$OUT/pgs_mkv_test.log"; exit 1; }
"${CC:-cc}" "${CF[@]}" -DSB_PICTURE_SUBS=1 $(sdl2-config --cflags) ${EXTRA_CFLAGS:-} "$ROOT/tests/pgs/pgs_pass_test.c" "$ROOT/src/core/pgs.c" \
  -lz -lm -lpthread -o "$OUT/pgs_pass_test"
"$OUT/pgs_pass_test"
# what shows as the time runs, with the drawing stubbed (the GL header alone: OpenGL's on a Mac, GLES2's elsewhere)
[ "$(uname -s)" = Darwin ] || CF+=(-DSB_GL_ES=1)
"${CC:-cc}" "${CF[@]}" -Wno-unused-parameter -Wno-deprecated-declarations -I"$ROOT/src/platform/desktop" -include target.h $(sdl2-config --cflags) ${EXTRA_CFLAGS:-} \
  "$ROOT/tests/pgs/pgs_draw_test.c" "$ROOT/src/ui/pgssubs.c" "$ROOT/src/core/pgs.c" -lm -lpthread -o "$OUT/pgs_draw_test"
"$OUT/pgs_draw_test"
