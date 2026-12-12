#!/bin/bash
# tests/convstat/run.sh : builds the conversion speed log's arithmetic test (src/core/convstat.h) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" \
  "$ROOT/tests/convstat/convstat_test.c" -o "$ROOT/build/convstat_test" -lm
"$ROOT/build/convstat_test"
