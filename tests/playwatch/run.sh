#!/bin/bash
# tests/playwatch/run.sh : builds the test of the watch over Play after a long pause (src/core/playwatch.h) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" \
  "$ROOT/tests/playwatch/playwatch_test.c" -o "$ROOT/build/playwatch_test"
"$ROOT/build/playwatch_test"
