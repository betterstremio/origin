#!/bin/bash
# tests/updinst/run.sh : builds the Apple update logic test (src/core/updlogic.c: versions, checksum, the new app in a disk
# image, whether an app may replace itself, the AltStore and SideStore links) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/updinst/updinst_test.c" "$ROOT/src/core/updlogic.c" -o "$ROOT/build/updinst_test"
"$ROOT/build/updinst_test"
