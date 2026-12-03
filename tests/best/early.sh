#!/bin/bash
# tests/best/early.sh : builds and runs the early-pick test (tests/best/early_test.c)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/best/early_test.c" "$ROOT/src/core/best.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$ROOT/build/early_test"
"$ROOT/build/early_test"
# Link the production autoplay callbacks and discard unrelated app entry points.
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip ;;
  *) dead_strip=-Wl,--gc-sections ;;
esac
cc -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -pthread \
  ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/best/early_flow_test.c" "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lm -o "$ROOT/build/early_flow_test"
"$ROOT/build/early_flow_test"
