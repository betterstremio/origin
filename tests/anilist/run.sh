#!/bin/bash
# tests/anilist/run.sh : AniList's requests (core/anilist.c) with the network stubbed. Needs a C compiler.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
O="$(mktemp -d "${TMPDIR:-/tmp}/anilist.XXXXXX")"; trap 'rm -rf "$O"' EXIT
LEAKS=0; [ "$(uname -s)" = Linux ] && LEAKS=1 # (macOS AddressSanitizer has no leak checking)
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-deprecated-declarations -O1 -g \
  ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/anilist/anilist_test.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$ROOT/build/anilist_test"
ASAN_OPTIONS=detect_leaks=$LEAKS "$ROOT/build/anilist_test" "$O"
