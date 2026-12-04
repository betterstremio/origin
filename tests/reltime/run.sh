#!/bin/bash
# tests/reltime/run.sh : builds the release-time parser test and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" \
  "$ROOT/tests/reltime/reltime_test.c" "$ROOT/src/core/reltime.c" -o "$ROOT/build/reltime_test"
"$ROOT/build/reltime_test"
