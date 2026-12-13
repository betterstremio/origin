#!/bin/bash
# tests/androidmem/run.sh : builds the Android memory warning test (platform/android/mem_android.c, no libraries) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -DSB_APPLE_MEM_WARNING=1 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/androidmem/androidmem_test.c" "$ROOT/src/platform/android/mem_android.c" -lpthread -o "$OUT/androidmem_test"
"$OUT/androidmem_test"
