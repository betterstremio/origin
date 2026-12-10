#!/bin/bash
# tests/best/tags.sh : builds and runs the tags test (tests/best/tags_test.c)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/best/tags_test.c" "$ROOT/src/core/best.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$ROOT/build/tags_test"
"$ROOT/build/tags_test"
