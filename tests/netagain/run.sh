#!/bin/bash
# tests/netagain/run.sh : builds the test of when a load may connect again (src/core/netagain.h) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" \
  "$ROOT/tests/netagain/netagain_test.c" -o "$ROOT/build/netagain_test"
"$ROOT/build/netagain_test"
