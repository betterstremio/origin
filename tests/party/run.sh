#!/bin/bash
# The Watch Together's logic: the pure rules (party codes, state shapes, drift correction) and a simulation of two or three
# devices, each a Party with a fake player, against a fake Nuvio backend (its RPCs, a Realtime channel with presence, network
# delay, clocks that are off). Nothing here talks to Nuvio or to the internet.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
CF="-std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-function ${SB_ASAN:+-g -fsanitize=address,undefined} ${EXTRA_CFLAGS:-}"
CC="${CC:-cc}"
$CC -c -w -I"$ROOT/third_party/cjson" "$ROOT/third_party/cjson/cJSON.c" -o "$OUT/party_cJSON.o"
$CC $CF -I"$ROOT/src" -I"$ROOT/third_party/cjson" "$ROOT/tests/party/party_test.c" "$OUT/party_cJSON.o" -lm -o "$OUT/party_test"
"$OUT/party_test"
$CC $CF -Wno-unused-parameter -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$ROOT/src/platform/desktop" -include target.h \
  $(sdl2-config --cflags) "$ROOT/tests/party/app_test.c" "$ROOT/src/core/partyapp.c" "$ROOT/src/core/party.c" \
  "$ROOT/src/core/partysync.c" "$ROOT/src/core/realtime.c" "$OUT/party_cJSON.o" -lm -o "$OUT/party_app_test"
"$OUT/party_app_test"
