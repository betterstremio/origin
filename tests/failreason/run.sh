#!/bin/bash
# tests/failreason/run.sh : builds the test of why a stream did not play or stopped (src/core/failreason.h) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/failreason/failreason_test.c" -o "$ROOT/build/failreason_test"
"$ROOT/build/failreason_test"
