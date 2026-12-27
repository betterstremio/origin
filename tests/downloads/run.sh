#!/bin/bash
# tests/downloads/run.sh: the phone's download queue (core/downloads.c, Android's half) over a made-up server, and the
# rule for a show's next episodes (core/keepnext.c), under sanitizers.
# Needs gcc (or clang) and SDL2.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$HERE/../.."; O="${TMPDIR:-/tmp}/downloads-test.$$"; mkdir -p "$O/data"
CC="${CC:-gcc}"
SAN="${SAN:-$([ "$(uname)" = Darwin ] && echo undefined || echo address,undefined)}"
F="-std=c11 -D_GNU_SOURCE -g -O1 -w -fsanitize=$SAN -I$ROOT/src -I$ROOT/third_party/cjson -I$ROOT/third_party/crypto $(sdl2-config --cflags) -I$(sdl2-config --prefix)/include"
rc=0
UP="$ROOT/src/core/keepnext.c $ROOT/src/core/upnext.c $ROOT/src/core/reltime.c $ROOT/third_party/cjson/cJSON.c"
$CC $F "$HERE/keepnext_test.c" $UP -lz -lm -o "$O/k" && "$O/k" || rc=1
$CC $F -D__ANDROID__ -Dstatvfs=made_up_disk -DKEEP_EVERY=100 -c "$ROOT/src/core/downloads.c" -o "$O/downloads.o" &&
  $CC $F "$HERE/downloads_test.c" -Dstatvfs=made_up_disk "$O/downloads.o" $UP "$ROOT/third_party/crypto/sha256.c" $(sdl2-config --libs) -lz -lm -lpthread -o "$O/t" &&
  "$O/t" "$O/data" || rc=1
# the other platforms' half has every function the screens call
names() { nm "$1" | sed -n 's/.* T _*\(downloads_[a-z_]*\)$/\1/p' | sort; }
$CC $F -c "$ROOT/src/core/downloads.c" -o "$O/other.o" && diff <(names "$O/downloads.o") <(names "$O/other.o") || rc=1
rm -rf "$O"; [ $rc = 0 ] && echo "ALL PASSED" || echo "FAILED"; exit $rc
