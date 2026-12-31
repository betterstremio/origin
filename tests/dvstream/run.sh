#!/bin/bash
# tests/dvstream/run.sh : builds the test of the converted stream's rules (src/core/dvstream.h) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" \
  "$ROOT/tests/dvstream/dvstream_test.c" -o "$ROOT/build/dvstream_test"
"$ROOT/build/dvstream_test"
