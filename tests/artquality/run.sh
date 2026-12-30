#!/bin/bash
# tests/artquality/run.sh : the sizes stremio.c asks the picture servers for, at each Artwork quality, on four kinds of
# device; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip ;;
  *) dead_strip=-Wl,--gc-sections ;;
esac
for kind in "" -DSB_IMG_HIQ=1 -DSB_WEBOS=1 "-DSB_WEBOS=1 -DMEM_MB=3000"; do
  cc -std=c11 -D_GNU_SOURCE $kind -ffunction-sections -fdata-sections -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
    -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
    "$ROOT/tests/artquality/artquality_test.c" "$ROOT/src/core/stremio.c" "$ROOT/src/core/videos.c" \
    "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lz -lm -o "$OUT/artquality_test"
  "$OUT/artquality_test"
done
