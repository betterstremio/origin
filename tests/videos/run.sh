#!/bin/bash
# tests/videos/run.sh : builds the test of how videos and their channels are told apart (core/videos.c alone) and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/videos/videos_test.c" "$ROOT/src/core/videos.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/videos_test"
"$OUT/videos_test" && echo "all passed"
