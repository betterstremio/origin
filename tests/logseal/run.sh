#!/bin/bash
# tests/logseal/run.sh : Share logs sealed to several people (src/core/logseal.c, the list in src/core/logkeys.inc): 3 recipients
# open it and a fourth key does not, the first format still opens, any change is caught (logseal_test.c, needs a compiler and
# zlib); then tools/unseal-log.js and tools/logkey-gen.js read what the C code sealed (unseal_test.js, needs node; skipped out
# loud without it). SB_ASAN=1 for a sanitizer build.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"; TP="$ROOT/third_party/crypto"
B="$(mktemp -d "$OUT/logseal.XXXXXX")"; trap 'rm -rf "$B"' EXIT
for f in sha256 aes sbcrypto ecc; do "${CC:-cc}" -O2 -w -c "$TP/$f.c" -I"$TP" -o "$B/$f.o"; done   # vendored code: its own warnings are not ours
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$TP" \
  -o "$B/logseal_test" "$ROOT/tests/logseal/logseal_test.c" "$ROOT/src/core/logseal.c" "$B"/*.o -lz
mkdir "$B/fx"
"$B/logseal_test" "$B/fx"
if command -v node >/dev/null; then node "$ROOT/tests/logseal/unseal_test.js" "$B/fx"
else echo "SKIPPED tools/unseal-log.js checks: node not found"; fi
