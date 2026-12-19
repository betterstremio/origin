#!/bin/bash
# tests/logurl/run.sh : builds the test of a stream address as the log shows it (src/core/logurl.c) and runs it; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/logurl/logurl_test.c" "$ROOT/src/core/logurl.c" -o "$OUT/logurl_test"
"$OUT/logurl_test"
