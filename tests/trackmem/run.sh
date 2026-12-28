#!/bin/bash
# tests/trackmem/run.sh : the per-series audio and subtitle memory; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/trackmem/trackmem_test.c" "$ROOT/src/core/trackmem.c" "$ROOT/src/core/subs_lang.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/trackmem_test"
"$OUT/trackmem_test"
