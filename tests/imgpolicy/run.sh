#!/bin/bash
# tests/imgpolicy/run.sh : builds and runs the picture policy test (src/ui/img_policy.c alone, no libraries); SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/imgpolicy/imgpolicy_test.c" "$ROOT/src/ui/img_policy.c" -o "$OUT/imgpolicy_test"
test_dir=$(mktemp -d "${TMPDIR:-/tmp}/origin-img-policy.XXXXXXXX")
trap 'rm -rf "$test_dir"' EXIT
"$OUT/imgpolicy_test" "$test_dir"
