#!/bin/bash
# tests/downloads/run.sh: the phone's download queue (core/downloads.c, Android's half) over a made-up server, under sanitizers.
# Needs gcc (or clang) and SDL2.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$HERE/../.."; O="${TMPDIR:-/tmp}/downloads-test.$$"; mkdir -p "$O/data"
CC="${CC:-gcc}"
SAN="${SAN:-$([ "$(uname)" = Darwin ] && echo undefined || echo address,undefined)}"
F="-std=c11 -D_GNU_SOURCE -g -O1 -w -fsanitize=$SAN -I$ROOT/src -I$ROOT/third_party/cjson -I$ROOT/third_party/crypto $(sdl2-config --cflags) -I$(sdl2-config --prefix)/include"
dead_strip=$([ "$(uname)" = Darwin ] && echo -Wl,-dead_strip || echo -Wl,--gc-sections)
rc=0
$CC $F -D__ANDROID__ -c "$ROOT/src/core/downloads.c" -o "$O/downloads.o" &&
  $CC $F -ffunction-sections -fdata-sections "$HERE/downloads_test.c" "$ROOT/src/core/addons.c" "$dead_strip" "$O/downloads.o" "$ROOT/third_party/cjson/cJSON.c" "$ROOT/third_party/crypto/sha256.c" $(sdl2-config --libs) -lm -lpthread -o "$O/t" &&
  "$O/t" "$O/data" || rc=1
# the other platforms' half has every function the screens call
names() { nm "$1" | sed -n 's/.* T _*\(downloads_[a-z_]*\)$/\1/p' | sort; }
$CC $F -c "$ROOT/src/core/downloads.c" -o "$O/other.o" && diff <(names "$O/downloads.o") <(names "$O/other.o") || rc=1
rm -rf "$O"; [ $rc = 0 ] && echo "ALL PASSED" || echo "FAILED"; exit $rc
