#!/bin/bash
# tests/i18n/run.sh : the translation files agree (tools/i18n-check.py: valid JSON, one translation per string, the same
# placeholders as the English text) and the strings of a language are read in name order (order_test.c, needs SDL2's
# headers for plat.h, like tests/subs); SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
python3 "$ROOT/tools/i18n-check.py"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) \
  "$ROOT/tests/i18n/order_test.c" "$ROOT/src/core/i18n.c" "$ROOT/third_party/cjson/cJSON.c" -lm -lpthread -o "$OUT/i18n_order_test"
"$OUT/i18n_order_test"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) \
  "$ROOT/tests/i18n/status_test.c" "$ROOT/src/core/i18n.c" "$ROOT/third_party/cjson/cJSON.c" -lm -lpthread -o "$OUT/i18n_status_test"
"$OUT/i18n_status_test" "$ROOT/assets"
stage="$(mktemp -d "$OUT/i18n.XXXXXX")"
trap 'rm -rf "$stage"' EXIT
python3 "$ROOT/tools/i18n-check.py" --stage-assets "$stage"
python3 "$ROOT/tests/i18n/packed_test.py" "$ROOT/assets/i18n" "$stage/i18n"
"$OUT/i18n_status_test" "$stage"
