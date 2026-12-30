#!/bin/bash
# tests/webos-load/run.sh : builds the webOS load request (src/platform/webos/loadjson.h) and runs it on addresses with
# quotes, backslashes and control characters; and the video plane's space (planespace.h) on display modes. No TV, no SDL.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-deprecated-declarations -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src/platform/webos" -I"$ROOT/third_party/cjson" "$ROOT/tests/webos-load/load_test.c" \
  "$ROOT/third_party/cjson/cJSON.c" -o "$ROOT/build/webos_load_test" -lm
"$ROOT/build/webos_load_test"
