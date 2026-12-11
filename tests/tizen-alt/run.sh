#!/bin/bash
# tests/tizen-alt/run.sh : builds the Tizen alternate-audio state machine (src/platform/tizen/alternate_audio.c) against a mock of
# the TV's native player and a fake clock, and runs it. No TV, no SDL.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -DSB_TPK=1 -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src/platform/tizen" "$ROOT/tests/tizen-alt/alt_test.c" "$ROOT/src/platform/tizen/alternate_audio.c" \
  -o "$ROOT/build/tizen_alt_test" -lpthread
"$ROOT/build/tizen_alt_test"
