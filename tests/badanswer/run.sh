#!/bin/bash
# tests/badanswer/run.sh : what is kept of an answer that is none: a web page in its place, a season TMDB turned away
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
D="$(mktemp -d)"; trap 'rm -rf "$D"' EXIT
one() { # one NAME [more sources]
  local n="$1"; shift
  cc -std=c11 -D_GNU_SOURCE -DSDL_MAIN_HANDLED -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
    -I"$D" -I"$ROOT/src" -I"$ROOT/third_party/cjson" "$ROOT/tests/badanswer/$n.c" "$@" "$ROOT/third_party/cjson/cJSON.c" -lm -lpthread \
    -o "$OUT/badanswer_$n"
  mkdir -p "$D/$n"
  "$OUT/badanswer_$n" "$D/$n"
}
printf '#define SBK_TMDB_API_KEY_LEN 0\nstatic const unsigned char SBK_TMDB_API_KEY[1], SBK_TMDB_API_KEY_PAD[32];\n' > "$D/sbkeys.h"
one seasons
one foryou "$ROOT/src/core/recs_core.c"
one guide
