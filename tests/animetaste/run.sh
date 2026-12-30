#!/bin/bash
# tests/animetaste/run.sh : the Anime tab's taste (core/anime_taste.c) over stub libraries. Needs a C compiler.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -O1 -g \
  ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/animetaste/animetaste_test.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$ROOT/build/animetaste_test"
"$ROOT/build/animetaste_test"
