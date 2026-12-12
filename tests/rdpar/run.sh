#!/bin/bash
# tests/rdpar/run.sh : builds the heavy-file connection count test (src/core/rdpar.h) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" \
  "$ROOT/tests/rdpar/rdpar_test.c" -o "$ROOT/build/rdpar_test"
"$ROOT/build/rdpar_test"
