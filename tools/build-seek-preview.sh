#!/bin/bash
# Build the replaceable seek thumbnail decoder. No protocols or external libraries in FFmpeg.
# Usage: bash tools/build-seek-preview.sh webos|desktop|android-<abi> output-directory
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh"
unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH LIBRARY_PATH CFLAGS CPPFLAGS LDFLAGS
target="${1:?target}"; out="${2:?output directory}"
mkdir -p "$out"; out="$(cd "$out" && pwd)"
work="$BUILD_ROOT/preview"; mkdir -p "$work"; work="$(cd "$work" && pwd)"
v=9.1
sha=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
file="$work/ffmpeg-$v.tar.xz"
if [ ! -f "$file" ]; then
  curl -fsSL --retry 3 "https://ffmpeg.org/releases/ffmpeg-$v.tar.xz" -o "$file.part"
  mv "$file.part" "$file"
fi
echo "$sha  $file" | shasum -a 256 -c -
[ -f "$work/ffmpeg-$v/configure" ] || tar -xJf "$file" -C "$work"
b="$work/$target-$v"; mkdir -p "$b"
opts=(--disable-everything --disable-autodetect --disable-network --disable-programs --disable-doc --disable-debug
      --disable-avdevice --disable-avfilter --disable-swresample --disable-swscale --disable-shared --enable-static
      --enable-pic --enable-small --disable-asm --disable-pthreads --disable-vulkan --disable-iconv
      --enable-demuxer=matroska,mov --enable-decoder=h264,hevc --enable-parser=h264,hevc
      --extra-cflags="-ffunction-sections -fdata-sections -fvisibility=hidden")
cc=cc
suffix=so
link=(-Wl,--gc-sections -Wl,--exclude-libs,ALL -Wl,-z,defs -Wl,-soname,libseekpreview.so)
case "$target" in
  webos)
    case "$(uname -s)-$(uname -m)" in Darwin-arm64) host=aarch64-macos;; *) host=x86_64-linux;; esac
    zig="${ZIG:-$ORIGIN_BUILD/zig-$host-0.17.0/zig}"
    echo '{ global: sp_decode_v1; local: *; };' > "$b/exports.map"
    link=(-Wl,--gc-sections -Wl,--version-script="$b/exports.map" -Wl,--strip-all -Wl,-soname,libseekpreview.so)
    cc="$b/cc"
    printf '#!/bin/sh\nexec "%s" cc -target arm-linux-gnueabi.2.17 -mcpu=cortex_a9-neon -mfloat-abi=softfp "$@"\n' "$zig" > "$cc"
    chmod +x "$cc"
    opts+=(--enable-cross-compile --arch=arm --target-os=linux --cc="$cc" --ar="$zig ar" --ranlib="$zig ranlib" --nm=nm)
    ;;
  android-*)
    source "$ROOT/tools/android/ndk.sh"
    case "${target#android-}" in
      arm64-v8a) arch=aarch64; triple=aarch64-linux-android;;
      armeabi-v7a) arch=arm; triple=armv7a-linux-androideabi;;
      x86) arch=x86; triple=i686-linux-android;;
      x86_64) arch=x86_64; triple=x86_64-linux-android;;
      *) exit 1;;
    esac
    cc="$NDKBIN/$triple$API-clang"
    opts+=(--enable-cross-compile --arch="$arch" --target-os=android --cc="$cc" --cross-prefix="$NDKBIN/llvm-")
    link+=(-Wl,-z,max-page-size=16384)
    ;;
  desktop)
    if [ "$(uname -s)" = Darwin ]; then suffix=dylib; link=(-Wl,-dead_strip); fi;;
  *) exit 1;;
esac
cd "$b"
if [ ! -f config.mak.stamp ] || [ "$ROOT/tools/build-seek-preview.sh" -nt config.mak.stamp ]; then
  "$work/ffmpeg-$v/configure" "${opts[@]}"
  touch config.mak.stamp
fi
if [ "$target" = webos ] && grep -q '^#define HAVE_SYSCTL 1' config.h; then
  sed -i.orig 's/^#define HAVE_SYSCTL 1/#define HAVE_SYSCTL 0/' config.h
fi
make -j"$JOBS" libavformat/libavformat.a libavcodec/libavcodec.a libavutil/libavutil.a
"$cc" -std=c11 -O2 -fPIC -shared -fvisibility=hidden -I. -I"$work/ffmpeg-$v" -I"$ROOT/src" \
  "$ROOT/tools/seek-decoder.c" libavformat/libavformat.a libavcodec/libavcodec.a libavutil/libavutil.a \
  "${link[@]}" -lm -o "$out/libseekpreview.$suffix"
