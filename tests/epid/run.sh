#!/bin/bash
# tests/epid/run.sh : builds the video id test (core/epid.h only, no libraries) and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/epid/epid_test.c" -o "$OUT/epid_test"
"$OUT/epid_test" && echo "all passed"
