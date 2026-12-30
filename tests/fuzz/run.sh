#!/bin/bash
# Short mutation fuzzers for what reads untrusted bytes: subtitle files, stream names and sizes, Matroska files, M3U
# playlists, NZBs, yEnc posts and RAR headers (Usenet). They only fail by crashing, so they are worth most under
# AddressSanitizer and UBSan (SB_ASAN=1, as in CI). Needs SDL2's headers, like tests/subs. A failing run prints the
# sanitizer's report.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SUBS="" # what the reader needs beside itself
for f in picsub pgs; do SUBS="$SUBS $ROOT/src/core/$f.c"; done
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
CF=(-std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter ${SB_ASAN:+-g -fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) ${EXTRA_CFLAGS:-})
cc "${CF[@]}" "$ROOT/tests/fuzz/subs_fuzz.c" "$ROOT/tests/subs/load_stubs.c" "$ROOT/src/core/subs.c" "$ROOT/src/core/subs_charset.c" \
  "$ROOT/src/core/subs_lang.c" "$ROOT/third_party/cjson/cJSON.c" $(sdl2-config --libs) -lz -lm -lpthread -o "$OUT/subs_fuzz"
"$OUT/subs_fuzz" 30000 1
cc "${CF[@]}" -DSB_BEST_PURE "$ROOT/tests/fuzz/best_fuzz.c" "$ROOT/src/core/best.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/best_fuzz"
"$OUT/best_fuzz" 5000 7
cc "${CF[@]}" "$ROOT/tests/fuzz/mkv_fuzz.c" "$ROOT/src/core/mkvsubs.c" $SUBS -lz -lm -lpthread -o "$OUT/mkv_fuzz"
"$OUT/mkv_fuzz" 100 1 2>"$OUT/mkv_fuzz.log" || { cat "$OUT/mkv_fuzz.log"; exit 1; }
cc "${CF[@]}" "$ROOT/tests/fuzz/iptv_fuzz.c" "$ROOT/src/core/iptv.c" "$ROOT/src/core/iptv_guide.c" -lz -o "$OUT/iptv_fuzz"
"$OUT/iptv_fuzz" 3000 1
cc "${CF[@]}" "$ROOT/tests/fuzz/usenet_fuzz.c" "$ROOT/src/core/nzb.c" "$ROOT/src/core/yenc.c" "$ROOT/src/core/rar.c" \
  "$ROOT/src/core/nntp.c" -lz -o "$OUT/usenet_fuzz"
"$OUT/usenet_fuzz" 20000 7
