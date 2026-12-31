#!/bin/bash
# tests/kidsgate/run.sh: what a Kids profile may see (core/kidsgate.c): the check, the order and the early end of a list,
# what is asked for and how many at once, the answers kept on disk, no key, no answer, a profile that ends.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/kidsgate/kidsgate_test.c" "$ROOT/src/core/kidsgate.c" "$ROOT/src/core/videos.c" "$ROOT/third_party/cjson/cJSON.c" -lm \
  -o "$OUT/kidsgate_test"
"$OUT/kidsgate_test"
