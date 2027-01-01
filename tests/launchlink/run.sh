#!/bin/bash
# tests/launchlink/run.sh : builds the launcher link test (core/launchlink.h with cJSON) and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  -I"$ROOT/third_party/cjson" "$ROOT/tests/launchlink/launchlink_test.c" "$ROOT/third_party/cjson/cJSON.c" \
  -o "$OUT/launchlink_test"
"$OUT/launchlink_test" && echo "all passed"
