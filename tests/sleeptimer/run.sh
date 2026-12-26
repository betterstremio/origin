#!/bin/bash
# tests/sleeptimer/run.sh : the player's sleep timer (core/sleeptimer.h)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" "$ROOT/tests/sleeptimer/sleeptimer_test.c" -o "$OUT/sleeptimer_test"
"$OUT/sleeptimer_test"
