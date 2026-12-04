#!/bin/bash
# The libraries the iOS and tvOS builds use, for each slice: tools/apple/build-deps.sh [slice|ios|tvos|all] (default:
# ios, the two iOS slices).
#   device       an iPhone or iPad (arm64, iOS 15 or later)
#   simulator    Xcode's iOS simulator on an Apple Silicon Mac (arm64)
#   tvos         an Apple TV (arm64, tvOS 15 or later)
#   tvsimulator  Xcode's Apple TV simulator
# Per slice, in $IB/<slice>:
#   lib/libSDL2.a          SDL's own source (the release tarball), built with its Xcode project for that SDK
#   lib/libssl.a libcrypto.a libcurl.a, include/   OpenSSL 3.5 and curl, static (the Mac's system curl has no iOS twin)
#   Frameworks/*.dylib     (iOS only: media-kit has no tvOS build, so a tvOS package has no player yet)
#                          libmpv and its FFmpeg, libass and the rest: media-kit's build (github.com/media-kit/
#                          libmpv-darwin-build, the "video-full" set, mpv 0.36.0), loaded at run time by
#                          src/platform/apple/video_apple.c from the app's Frameworks folder
#   include/mpv/           mpv's headers at the same version, for building only (the same files tools/macos uses)
# Sources are pinned and checked. Needs Xcode with the iOS SDK (and the simulator SDK for that slice).
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/../paths.sh"
unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH OBJC_INCLUDE_PATH CPPFLAGS CFLAGS CXXFLAGS LDFLAGS LIBRARY_PATH   # (Homebrew's, not the iOS SDK's)
SRC="$IB/src"; mkdir -p "$SRC"
SDL_V=2.32.10; MK_V=v0.7.3; MPV_V=v0.36.0; OSSL_V=3.5.9; CURL_V=8.11.0; MINOS=15.0
fetch() { # url sha256 file
  [ -f "$SRC/$3" ] || curl -fsSL --retry 5 --retry-all-errors --retry-delay 10 -o "$SRC/$3" "$1"
  echo "$2  $SRC/$3" | shasum -a 256 -c - >/dev/null || { echo "checksum mismatch: $3"; shasum -a 256 "$SRC/$3"; exit 1; }
}
fetch https://github.com/libsdl-org/SDL/releases/download/release-$SDL_V/SDL2-$SDL_V.tar.gz 5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165 sdl.tgz
fetch https://github.com/openssl/openssl/releases/download/openssl-$OSSL_V/openssl-$OSSL_V.tar.gz 603f5602e2eef00d77fbd429d34dcd5822bb301757a1bc9cdb24c670f1eb859a openssl.tgz
fetch https://curl.se/download/curl-$CURL_V.tar.xz db59cf0d671ca6e7f5c2c5ec177084a33a79e04c97e71cf183a5cdea235054eb curl.txz
fetch https://github.com/media-kit/libmpv-darwin-build/releases/download/$MK_V/libmpv-libs_${MK_V}_ios-arm64-video-full.tar.gz bb6f8676172cd5d8e0dd80a8d5867ae5b082525d7ee2a7b0ba7b31b17fd3de01 mpv-device.tgz
fetch https://github.com/media-kit/libmpv-darwin-build/releases/download/$MK_V/libmpv-libs_${MK_V}_iossimulator-arm64-video-full.tar.gz 6589c0b8b90231daff2d8e86d961001de5b99feab3f55622a202bb043d9cca22 mpv-simulator.tgz
for h in client:287181025de368777fa30f6f636c1915e77cc551ffe132993528f08ff4a64ae4 render:0a93aa38bd3994f96860c1d68adafeba87c97b174456d13ec0b18a855180bd19 render_gl:7bb28b46420b7c85247ac316cec5e2146469418f03d4c78d7b268beeeb9882f2; do
  fetch https://raw.githubusercontent.com/mpv-player/mpv/$MPV_V/libmpv/${h%%:*}.h "${h#*:}" "${h%%:*}.h"
done

build_slice() {
  local slice="$1" sdk target configure_os sdltarget deploy mpv=""
  case "$slice" in
    device)      sdk=iphoneos;         target="arm64-apple-ios$MINOS";                sdltarget="Static Library-iOS";  deploy=IPHONEOS_DEPLOYMENT_TARGET; mpv=device;;
    simulator)   sdk=iphonesimulator;  target="arm64-apple-ios$MINOS-simulator";      sdltarget="Static Library-iOS";  deploy=IPHONEOS_DEPLOYMENT_TARGET; mpv=simulator;;
    tvos)        sdk=appletvos;        target="arm64-apple-tvos$MINOS";               sdltarget="Static Library-tvOS"; deploy=TVOS_DEPLOYMENT_TARGET;;
    tvsimulator) sdk=appletvsimulator; target="arm64-apple-tvos$MINOS-simulator";     sdltarget="Static Library-tvOS"; deploy=TVOS_DEPLOYMENT_TARGET;;
    *) echo "unknown slice $slice (device, simulator, tvos or tvsimulator)"; exit 1;;
  esac
  configure_os=darwin64-arm64-cc
  local O="$IB/$slice" W="$IB/work/$slice" SYSROOT; SYSROOT="$(xcrun --sdk $sdk --show-sdk-path)"
  mkdir -p "$O/lib" "$O/include/mpv" "$O/Frameworks" "$W"
  cp "$SRC/client.h" "$SRC/render.h" "$SRC/render_gl.h" "$O/include/mpv/"

  rm -rf "$O/Frameworks"/*.dylib "$W/mpv"; mkdir -p "$W/mpv"
  if [ -n "$mpv" ]; then tar -xzf "$SRC/mpv-$mpv.tgz" -C "$W/mpv" --strip-components 1; cp "$W/mpv"/*.dylib "$O/Frameworks/"; fi

  if [ ! -f "$O/lib/libSDL2.a" ]; then echo "== SDL $slice"
    rm -rf "$W/sdl"; mkdir -p "$W/sdl"; tar -xzf "$SRC/sdl.tgz" -C "$W/sdl" --strip-components 1
    # (UIKit's scene life cycle, which an app linked against the iOS 26 or later SDK must use and SDL 2.32 does not: the
    # same change SDL3 3.4 has, in the files of SDL 2)
    patch -s -p1 -d "$W/sdl" < "$ROOT/tools/apple/sdl-uiscene.patch"
    # (the project compiles SDL_shaders_metal.metal, which needs Xcode's separate Metal Toolchain download; the shaders
    # are also kept precompiled in SDL_shaders_metal_ios.h, which the renderer uses, and the app draws with GL ES only)
    grep -v 'SDL_shaders_metal.metal in Sources' "$W/sdl/Xcode/SDL/SDL.xcodeproj/project.pbxproj" > "$W/sdl/pbx" &&
      mv "$W/sdl/pbx" "$W/sdl/Xcode/SDL/SDL.xcodeproj/project.pbxproj"
    xcodebuild -project "$W/sdl/Xcode/SDL/SDL.xcodeproj" -target "$sdltarget" -configuration Release -sdk $sdk \
      ARCHS=arm64 ONLY_ACTIVE_ARCH=NO $deploy=$MINOS SYMROOT="$W/sdl/out" CODE_SIGNING_ALLOWED=NO \
      build > "$W/sdl.log" 2>&1 || { tail -30 "$W/sdl.log"; echo "SDL did not build (all of it: $W/sdl.log)"; exit 1; }
    cp "$W/sdl/out/Release-$sdk/libSDL2.a" "$O/lib/"
    mkdir -p "$O/include/SDL2"; cp "$W/sdl/include"/*.h "$O/include/SDL2/"
  fi

  if [ ! -f "$O/lib/libssl.a" ]; then echo "== OpenSSL $slice"
    rm -rf "$W/openssl"; mkdir -p "$W/openssl"; tar -xzf "$SRC/openssl.tgz" -C "$W/openssl" --strip-components 1
    # (the generic arm64 target with this slice's own -target: OpenSSL's iossimulator one builds for x86_64 or for iOS itself)
    (cd "$W/openssl" && CC="$(xcrun -f clang) -target $target -isysroot $SYSROOT" ./Configure $configure_os no-shared no-tests no-docs no-apps no-dso no-engine \
       --prefix="$O" --libdir=lib && make -j"$JOBS" build_libs && make install_dev) > "$W/openssl.log" 2>&1 ||
      { tail -30 "$W/openssl.log"; echo "OpenSSL did not build (all of it: $W/openssl.log)"; exit 1; }
  fi

  if [ ! -f "$O/lib/libcurl.a" ]; then echo "== curl $slice"
    rm -rf "$W/curl"; mkdir -p "$W/curl"; tar -xJf "$SRC/curl.txz" -C "$W/curl" --strip-components 1
    (cd "$W/curl" && PKG_CONFIG_PATH="" PKG_CONFIG_LIBDIR="$O/lib/pkgconfig" CC="$(xcrun -f clang) -target $target -isysroot $SYSROOT" CFLAGS="-O2" \
       ./configure --host=arm64-apple-darwin --prefix="$O" --disable-shared --enable-static --with-openssl="$O" \
       --without-libpsl --without-libidn2 --without-nghttp2 --without-brotli --without-zstd --without-libssh2 \
       --disable-ldap --disable-ldaps --disable-manual --disable-docs --disable-ntlm --disable-ipv6 --disable-rtsp \
       --disable-dict --disable-telnet --disable-tftp --disable-pop3 --disable-imap --disable-smtp --disable-gopher \
       --disable-mqtt --disable-smb --disable-ftp --disable-file --with-ca-bundle=/dev/null --with-ca-path=/dev/null &&
       make -j"$JOBS" && make install) > "$W/curl.log" 2>&1 ||
      { tail -30 "$W/curl.log"; echo "curl did not build (all of it: $W/curl.log)"; exit 1; }
  fi
  echo "deps in $O: SDL $SDL_V, libmpv $([ -n "$mpv" ] && echo "$MPV_V (media-kit $MK_V)" || echo "none"), OpenSSL $OSSL_V, curl $CURL_V, $(ls "$O/Frameworks" | wc -l | tr -d ' ') dylibs"
}

case "${1:-ios}" in
  ios) build_slice device; build_slice simulator;;
  tvos) build_slice tvos; build_slice tvsimulator;;
  all) build_slice device; build_slice simulator; build_slice tvos; build_slice tvsimulator;;
  *) build_slice "$1";;
esac
