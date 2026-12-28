#!/bin/bash
# tests/addonguide/run.sh : an addon's TV guide (core/addon_guide.c): what it asks, page after page and day after day, and
# what it keeps of the answers; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-deprecated-declarations -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/addonguide/addonguide_test.c" "$ROOT/src/core/livetv.c" "$ROOT/src/core/reltime.c" \
  "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/addonguide_test"
"$OUT/addonguide_test"
