#!/bin/bash
# tests/lowq/run.sh : "Play in lower quality" (core/lowq.h): what a Stremio server is asked, the lists cut down
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -g -I"$ROOT/src" ${SB_ASAN:+-fsanitize=address,undefined} \
  ${EXTRA_CFLAGS:-} "$ROOT/tests/lowq/lowq_test.c" "$ROOT/src/core/lowq.c" -o "$OUT/lowq_test"
"$OUT/lowq_test"
