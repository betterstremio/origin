#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
"${CC:-cc}" -std=c11 -I"$ROOT/src" ${SB_ASAN:+-g -fsanitize=address,undefined} ${EXTRA_CFLAGS:-} \
  "$ROOT/tests/lanstream/lanstream_test.c" -o "$OUT/lanstream_test"
"$OUT/lanstream_test"
