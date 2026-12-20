#!/bin/bash
# tests/clockfmt/run.sh : builds the clock format test (12 or 24 hours) and runs it; needs SDL2's headers for plat.h
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" $(sdl2-config --cflags) \
  "$ROOT/tests/clockfmt/clockfmt_test.c" "$ROOT/src/core/clockfmt.c" -o "$ROOT/build/clockfmt_test"
"$ROOT/build/clockfmt_test"
