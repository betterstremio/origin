#!/bin/bash
# tests/loadwatch/run.sh : builds the TV player's load watch test (src/core/loadwatch.h) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" \
  "$ROOT/tests/loadwatch/loadwatch_test.c" -o "$ROOT/build/loadwatch_test"
"$ROOT/build/loadwatch_test"
