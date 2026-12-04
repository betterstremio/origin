#!/bin/bash
# tests/upnext/run.sh : builds the Up next list reading test and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/upnext/upnext_test.c" "$ROOT/src/core/upnext.c" "$ROOT/src/core/reltime.c" "$ROOT/third_party/cjson/cJSON.c" -lz -lm -o "$OUT/upnext_test"
"$OUT/upnext_test"
