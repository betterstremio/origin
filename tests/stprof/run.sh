#!/bin/bash
# tests/stprof/run.sh: a Stremio account's profiles on this device (core/stprof.c) over the real store, under sanitizers.
# Needs gcc (or clang) and SDL2's headers. SAN=... sets the sanitizers (a Mac's AddressSanitizer aborts at start once
# SDL2 is linked, so there: undefined only).
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$HERE/../.."; O="${TMPDIR:-/tmp}/stprof-test.$$"; mkdir -p "$O/data"
CC="${CC:-gcc}"
SAN="${SAN:-$([ "$(uname)" = Darwin ] && echo undefined || echo address,undefined)}"
F="-std=c11 -D_GNU_SOURCE -g -O1 -w -fsanitize=$SAN -I$ROOT/src -I$ROOT/third_party/cjson"
$CC $F $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" "$HERE/stprof_test.c" "$ROOT/src/core/stprof.c" "$ROOT/src/core/kidslock.c" "$ROOT/src/core/store.c" "$ROOT/src/core/storescope.c" "$ROOT/third_party/cjson/cJSON.c" $(sdl2-config --libs) -lm -lpthread -o "$O/stprof" || exit 1
$CC $F $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" "$HERE/rating_test.c" "$ROOT/src/core/rating.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$O/rating" || exit 1
rc=0
ASAN_OPTIONS=detect_leaks=0 "$O/rating" || rc=1
# each phase is a start of the app over what the last one left on disk
run() { d="$1"; shift; mkdir -p "$O/$d"; for p in "$@"; do ASAN_OPTIONS=detect_leaks=0 "$O/stprof" "$O/$d" "$p" || rc=1; done; }
run nuvio nv-mark nv-hold nv-switch verify
run stremio st-mark st-hold verify
run old old-lock old-restart
run guess guess guess-restart guess-end verify
run failed failed
run failed-old failed-old verify
chmod -R u+rwx "$O" 2>/dev/null
ASAN_OPTIONS=detect_leaks=0 "$O/stprof" "$O/data" || rc=1
rm -rf "$O"; [ $rc = 0 ] && echo "ALL PASSED" || echo "FAILED"; exit $rc
