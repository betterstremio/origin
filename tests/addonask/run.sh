#!/bin/bash
# tests/addonask/run.sh : "Try again" on a title without any stream addon (core/sync.c); SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
gl=""; if [ "$(uname -s)" = Linux ]; then gl="-DSB_GL_ES=1"; fi # (ui/gl.h takes a Mac's header without it)
cc -std=c11 -D_GNU_SOURCE $gl -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" "$ROOT/tests/addonask/addonask_test.c" "$ROOT/src/core/sync.c" -o "$OUT/addonask_test"
"$OUT/addonask_test"
