#!/bin/bash
# tests/scores/run.sh : builds the test of the rating sources and MDBList's answers (src/core/scores.c) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" "$ROOT/tests/scores/scores_test.c" "$ROOT/third_party/cjson/cJSON.c" \
  -lm -lpthread -o "$OUT/scores_test"
"$OUT/scores_test"
