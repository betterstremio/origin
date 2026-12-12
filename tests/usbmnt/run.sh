#!/bin/bash
# tests/usbmnt/run.sh : builds the /proc/mounts line judge (which mounts count as a USB drive) test and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" \
  "$ROOT/tests/usbmnt/usbmnt_test.c" "$ROOT/src/core/usbmnt.c" -o "$ROOT/build/usbmnt_test"
"$ROOT/build/usbmnt_test"
