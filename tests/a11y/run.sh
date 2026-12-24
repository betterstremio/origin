#!/bin/bash
# tests/a11y/run.sh : the screen reader's announcements (core/a11y.c) with the platform and the clock faked
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  $(pkg-config --cflags sdl2) "$ROOT/tests/a11y/a11y_test.c" -o "$OUT/a11y_test"
"$OUT/a11y_test"
