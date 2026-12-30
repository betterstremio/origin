#!/bin/bash
# tests/slowaddon/run.sh : one addon that never answers and the ones behind it: the rules (core/slowaddon.h), then net.c's
# quick requests against a local server. Without python3 the second half is skipped out loud.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/slowaddon/rules_test.c" -o "$OUT/slowaddon_rules_test"
"$OUT/slowaddon_rules_test"
if ! command -v python3 >/dev/null; then echo "SKIPPED slowaddon requests: python3 not found"; exit 0; fi
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$ROOT/src/platform/desktop" -include target.h \
  ${SB_ASAN:+-g -fsanitize=address,undefined} $(sdl2-config --cflags) ${EXTRA_CFLAGS:-} "$ROOT/third_party/cjson/cJSON.c" \
  "$ROOT/tests/slowaddon/net_test.c" "$ROOT/src/core/logurl.c" -lcurl -ldl -lpthread -lz -o "$OUT/slowaddon_net_test"
PORT=$((20000 + RANDOM % 20000))
python3 "$ROOT/tests/slowaddon/server.py" $PORT 2>/dev/null & SRV=$!
for _ in $(seq 100); do (exec 3<>/dev/tcp/127.0.0.1/$PORT) 2>/dev/null && break; sleep 0.1; done   # until the server answers
RC=0; "$OUT/slowaddon_net_test" $PORT || RC=$?
kill $SRV
exit $RC
