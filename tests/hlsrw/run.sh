#!/bin/bash
# tests/hlsrw/run.sh : builds the HLS playlist rewrite test (the header proxy's addresses) and runs it
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  -I"$ROOT/third_party/crypto" "$ROOT/tests/hlsrw/hlsrw_test.c" "$ROOT/src/core/hlsrw.c" \
  "$ROOT/third_party/crypto/sbcrypto.c" "$ROOT/third_party/crypto/sha256.c" "$ROOT/third_party/crypto/aes.c" -o "$ROOT/build/hlsrw_test"
"$ROOT/build/hlsrw_test"
