#!/bin/bash
# Compile the Windows C sources with the release target's flags, without linking, then check that every function of the
# app's own that they call is defined in one of them (the release's link is the only other place that would see it).
# WIN_HEADER_CACHE can point to downloaded archives for a local run. Every input is verified.
# WIN_CC can specify the path to another compiler or a local compiler wrapper; WIN_NM another nm that reads COFF objects.
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/../native-versions.sh"
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
ROOT=.
source tools/paths.sh

WB=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/origin-win-syntax.XXXXXXXX")
trap 'rm -rf "$WB"' EXIT
SRC="${WIN_HEADER_CACHE:-$WB/src}"
BUILD_ROOT="$WB/build"
headers="$WB/deps/include"
mkdir -p "$SRC" "$headers"
fetch() {   # url checksum file [mirror]: from the mirror when the url's copy is missing or wrong
  local checksum=$2 file="$SRC/$3" temp="$WB/$3" u
  [ -f "$file" ] && printf '%s  %s\n' "$checksum" "$file" | shasum -a 256 -c - && return
  rm -f "$file"   # a cached copy that fails the check is fetched again
  for u in "$1" ${4:+"$4"}; do
    if curl -fsSL --retry 3 --retry-all-errors -o "$temp" "$u" && (cd "$WB" && printf '%s  %s\n' "$checksum" "$3" | shasum -a 256 -c -); then
      mv "$temp" "$file"; return
    fi
    rm -f "$temp"; echo "not the expected $3 from $u" >&2
  done
  return 1
}

# SDL, zlib and curl match tools/windows/build-deps.sh (SDL and curl from tools/native-versions.sh). Use libmpv's
# public API header.
ZLIB_V=1.3.1
fetch "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_V/SDL2-$SDL_V.tar.gz" \
  "$SDL_SHA256" sdl-$SDL_V.tgz
fetch "https://zlib.net/fossils/zlib-$ZLIB_V.tar.gz" \
  9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23 zlib.tgz \
  "https://github.com/madler/zlib/releases/download/v$ZLIB_V/zlib-$ZLIB_V.tar.gz"
fetch "https://curl.se/download/curl-$CURL_V.tar.xz" \
  "$CURL_SHA256" curl-$CURL_V.txz
fetch https://raw.githubusercontent.com/mpv-player/mpv/v0.40.0/include/mpv/client.h \
  3c073236a09cb456c6e80587d5523c8771c32fb22ca014e0f99cc3d43905b75c mpv-client.h

sdl="SDL2-$SDL_V"
tar -xf "$SRC/sdl-$SDL_V.tgz" -C "$WB" "$sdl/include" "$sdl/src/video/khronos"
mv "$WB/$sdl/include" "$headers/SDL2"
for dir in EGL GLES2 KHR; do
  mv "$WB/$sdl/src/video/khronos/$dir" "$headers/"
done
tar -xf "$SRC/zlib.tgz" -C "$WB" "zlib-$ZLIB_V/zlib.h" "zlib-$ZLIB_V/zconf.h"
mv "$WB/zlib-$ZLIB_V/"*.h "$headers/"
tar -xf "$SRC/curl-$CURL_V.txz" -C "$WB" "curl-$CURL_V/include/curl"
mv "$WB/curl-$CURL_V/include/curl" "$headers/"
mkdir -p "$headers/mpv"
cp "$SRC/mpv-client.h" "$headers/mpv/client.h"

OPT=-O0
BSUF=
source tools/targets/windows.sh
mkdir -p "$B"
python3 tools/sbkeys.py /dev/null "$B/sbkeys.h"

read -r -a opt_flags <<< "$OPT"
# TFLAGS is a shell flag list and includes a continuation line.
read -r -a target_flags <<< "${TFLAGS//$'\n'/ }"
sources=()
for file in src/core/*.c src/ui/*.c src/screens/*.c src/platform/windows/*.c src/main.c; do
  case " $MODULES_OFF " in *" ${file#src/} "*) continue;; esac
  sources+=("$file")
done

cc_flags=("${opt_flags[@]}" -D_GNU_SOURCE "-DSB_APP_ID=\"$APPID\""
  "${target_flags[@]}" -Isrc/platform/windows -include target.h -Isrc -I"$headers" -I"$B"
  -I"$TP/freetype/include" -I"$TP/harfbuzz/src" -I"$TP/fribidi/lib" -I"$TP/config/fribidi"
  -I"$TP/cjson" -I"$TP/stb" -I"$TP/qrcodegen" -I"$TP/webp" -I"$TP/crypto" -I"$TP/libass")
objects="$WB/obj"
mkdir -p "$objects"
# One object per source, named after its path (two folders can hold files of the same name), several at a time.
{
  echo '#!/bin/bash'
  printf 'exec'
  printf ' %q' "${WIN_CC:-$CC}" -c "${cc_flags[@]}"
  printf ' "$1" -o %q/"$(printf %%s "${1#src/}" | tr / _)".o\n' "$objects"
} > "$WB/compile.sh"
echo "Compiling ${#sources[@]} Windows translation units"
printf '%s\n' "${sources[@]}" | xargs -P "$JOBS" -n 1 bash "$WB/compile.sh"

# A function the shared code calls that the Windows sources never define (a new plat_ or video_ function written for the
# other platforms only, or one of a module left out here, MODULES_OFF) fails only the release's link. Compare the names
# the objects use with the ones they define, among the functions declared in src/; the libraries' own (SDL, curl,
# Windows, the C runtime, third_party) are not checked here.
nm="${WIN_NM:-$X-nm}"
export LC_ALL=C # (one order for sort and comm)
"$nm" -g --defined-only "$objects"/*.o | awk 'NF == 3 { print $3 }' | sort -u > "$WB/defined"
"$nm" -u "$objects"/*.o | awk 'NF == 2 && $1 == "U" { print $2 }' | sort -u > "$WB/used"
find src -name '*.[ch]' -exec grep -hoE '^[A-Za-z_][A-Za-z0-9_ *]*[ *][a-z_][a-z0-9_]*\(' {} + |
  grep -vE '^(static|else|if) |typedef|return' | sed -E 's/.*[ *]([a-z_][a-z0-9_]*)\($/\1/' | sort -u > "$WB/declared"
missing=$(comm -23 "$WB/used" "$WB/defined" | comm -12 - "$WB/declared")
if [ -n "$missing" ]; then
  echo "Called by the Windows build but defined in none of its sources (the release's link would fail):"
  printf '  %s\n' $missing
  exit 1
fi
echo "Every function of the app's own that the Windows build calls is defined"
