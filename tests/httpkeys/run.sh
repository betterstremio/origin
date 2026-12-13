#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
out="${OUT:-build}"
mkdir -p "$out"
cc -std=c11 -D_GNU_SOURCE -Isrc -Ithird_party/cjson -I"$(sdl2-config --prefix)/include" \
  ${SB_ASAN:+-g -fsanitize=address,undefined} tests/httpkeys/keys.c -lpthread -o "$out/httpkeys"
"$out/httpkeys"
