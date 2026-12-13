# macOS 11 or later on Apple Silicon, or on Intel with MAC_ARCH=x86_64: Origin, the binary in Origin.app
# (packaging/macos/pack.sh). Sourced by tools/build.sh. Needs tools/macos/build-deps.sh first. SDL2.framework is linked; libmpv is loaded at run time from the
# app's Frameworks folder (video_macos.c), so only its headers are used here. curl, zlib and iconv are the system's.
unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH OBJC_INCLUDE_PATH CPPFLAGS LIBRARY_PATH   # (Homebrew's include paths: an empty entry in CPATH is "." and made ./VERSION shadow <version>)
CC="${HOSTCC:-clang}"; WEBPCC="$CC"; CXX="${HOSTCXX:-clang++}"; AR=ar
PLAT=macos
PLAT_SHARED=apple   # video_apple.c, plat_apple.c, mem_apple.c: what macOS, iOS and tvOS share
B="$BUILD_ROOT/macos$MSUF$BSUF"
OPT="$OPT -arch $MAC_ARCH -mmacosx-version-min=11.0"
MODULES_OFF="core/usb.c core/cast.c core/castlink.c"
webp_skip() { case "$MAC_ARCH:$1" in x86_64:*_neon*|arm64:*_sse*) return 0;; esac; return 1; }
[ -d "$MB/Frameworks/SDL2.framework" ] || { echo "no $MB/Frameworks/SDL2.framework: run tools/macos/build-deps.sh"; exit 1; }
TFLAGS="-DGL_SILENCE_DEPRECATION -F$MB/Frameworks -I$MB/include -Wno-sign-compare -Wno-unused-function"
LIBS="-F$MB/Frameworks -framework SDL2 -lcurl -liconv -lz -framework OpenGL -framework CoreFoundation \
  -framework AppKit -framework MediaPlayer -framework CoreGraphics -framework CoreAudio -framework IOKit -Wl,-rpath,@executable_path/../Frameworks"

link_app() {
  $CXX $OPT -o "$B/Origin" "${OBJS[@]}" "$B/tp/libass.a" "$B/tp/libtp.a" $LIBS -Wl,-dead_strip \
    -Wl,-headerpad_max_install_names
  ls -l "$B/Origin" | awk '{printf "%s  %.1f MB\n", $NF, $5/1048576}'
}
