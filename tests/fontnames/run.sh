#!/usr/bin/env bash
# which of a film's fonts its subtitles ask for (core/fontnames.h): the names in a font file, and in the lines
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"; OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
"${CC:-cc}" -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra ${SB_ASAN:+-g -fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/fontnames/fontnames_test.c" -o "$OUT/fontnames_test"
"$OUT/fontnames_test" "$ROOT/assets"
