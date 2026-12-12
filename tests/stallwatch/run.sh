#!/bin/bash
# tests/stallwatch/run.sh : builds the converted-stream stall watch test (src/core/stallwatch.h) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" \
  "$ROOT/tests/stallwatch/stallwatch_test.c" -o "$ROOT/build/stallwatch_test"
"$ROOT/build/stallwatch_test"
