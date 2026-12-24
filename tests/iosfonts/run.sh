#!/bin/bash
# tests/iosfonts/run.sh : builds the test of the CoreText lookup of the fallback fonts' files (src/platform/ios/fonts_ios.c)
# against a Mac's CoreText, the same calls an iPhone answers, and runs it. Only on a Mac
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
[ "$(uname -s)" = Darwin ] || { echo "iosfonts: skipped (CoreText is on a Mac)"; exit 0; }
cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/iosfonts/iosfonts_test.c" "$ROOT/src/platform/ios/fonts_ios.c" -framework CoreText \
  -framework CoreFoundation -o "$ROOT/build/iosfonts_test"
"$ROOT/build/iosfonts_test"
