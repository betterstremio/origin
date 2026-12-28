#!/bin/bash
# tests/onlystart/run.sh : a film from a server that cannot send a part of a file
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/onlystart/onlystart_test.c" -lm -o "$ROOT/build/onlystart_test"
"$ROOT/build/onlystart_test"
