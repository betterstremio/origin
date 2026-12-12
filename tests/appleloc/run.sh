#!/bin/bash
# tests/appleloc/run.sh : builds the test of the language tag the Apple packages give the app (src/platform/apple/loctag.h:
# a script or a numeric region is not a region) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/appleloc/appleloc_test.c" -o "$ROOT/build/appleloc_test"
"$ROOT/build/appleloc_test"
