#!/bin/bash
# tests/faces/run.sh : the cast's photos (src/screens/faces.c as it is) over a network and a disk cache that stand in
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -g -O1 -Wall -Wno-unused-function -Wno-deprecated-declarations ${SB_ASAN:+-fsanitize=address,undefined} $(sdl2-config --cflags) \
  -I"$(sdl2-config --prefix)/include" -I"$ROOT/src" -I"$ROOT/third_party/cjson" "$ROOT/tests/faces/faces_test.c" \
  "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/faces_test"
"$OUT/faces_test"
