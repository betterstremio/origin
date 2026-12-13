#!/bin/bash
# Check the Windows C sources with the release target's preprocessor flags, without linking.
# WIN_HEADER_CACHE can point to downloaded archives for a local run. Every input is verified.
# WIN_CC can specify the path to another compiler or a local compiler wrapper.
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
fetch() {
  local url=$1 checksum=$2 file="$SRC/$3" temp
  if [ ! -f "$file" ]; then
    temp="$WB/$3"
    curl -fsSL --retry 3 --retry-all-errors -o "$temp" "$url"
    (cd "$WB" && printf '%s  %s\n' "$checksum" "$3" | shasum -a 256 -c -)
    mv "$temp" "$file"
  else
    printf '%s  %s\n' "$checksum" "$file" | shasum -a 256 -c -
  fi
}

# SDL, zlib and curl match tools/windows/build-deps.sh (SDL and curl from tools/native-versions.sh). Use libmpv's
# public API header.
ZLIB_V=1.3.1
fetch "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_V/SDL2-$SDL_V.tar.gz" \
  "$SDL_SHA256" sdl-$SDL_V.tgz
fetch "https://zlib.net/fossils/zlib-$ZLIB_V.tar.gz" \
  9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23 zlib.tgz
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

echo "Checking ${#sources[@]} Windows translation units"
"${WIN_CC:-$CC}" -fsyntax-only "${opt_flags[@]}" -D_GNU_SOURCE "-DSB_APP_ID=\"$APPID\"" \
  "${target_flags[@]}" -Isrc/platform/windows -include target.h -Isrc -I"$headers" -I"$B" \
  -I"$TP/freetype/include" -I"$TP/harfbuzz/src" -I"$TP/fribidi/lib" -I"$TP/config/fribidi" \
  -I"$TP/cjson" -I"$TP/stb" -I"$TP/qrcodegen" -I"$TP/webp" -I"$TP/crypto" -I"$TP/libass" \
  "${sources[@]}"
