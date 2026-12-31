#!/bin/bash
# tests/tracknames/run.sh : builds the track names test (src/core/tracknames.h) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" \
  "$ROOT/tests/tracknames/tracknames_test.c" -o "$ROOT/build/tracknames_test"
"$ROOT/build/tracknames_test"
