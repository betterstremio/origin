#!/bin/bash
# The libraries the Windows build links against, cross-compiled in Linux or WSL with mingw-w64 (posix threads):
#   SDL2, zlib, mbedTLS, curl with Windows Schannel (all static, so the exe needs no runtime DLLs of its own)
#   ANGLE (libEGL.dll, libGLESv2.dll): GLES2 on Direct3D 11, taken from a pinned Electron release (the version VS Code 1.145
#   ships; Electron 44 builds ANGLE into its exe and has no separate DLLs)
#   libmpv (libmpv-2.dll and its header): shinchiro's build, loaded at run time by video_win.c, not linked. The stock
#   build (about 116 MB) stands in until a smaller one is built
#   vulkan-1.dll: the Khronos Vulkan loader, which libmpv-2.dll links. GPU drivers install it, Windows does not: on a PC
#   without one (a VM, Remote Desktop, the basic display driver) libmpv would not load. Shipped in fallback/, used only
#   when the PC has none (video_win.c); mpv draws with Direct3D 11 there and never calls Vulkan
# Output: $WB/deps/{include,lib,bin}. Sources are pinned and checked (needs 7z: apt install p7zip-full).
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/../native-versions.sh"
source "$(dirname "${BASH_SOURCE[0]}")/../paths.sh"
X=x86_64-w64-mingw32; CC="$X-gcc-posix"; CXX="$X-g++-posix"
SRC="$WB/src"; O="$WB/deps"; mkdir -p "$SRC" "$O/include" "$O/lib" "$O/bin"
fetch() { # url sha256 file [mirror]: from the mirror when the url's copy is missing or wrong
  local u t
  echo "$2  $SRC/$3" | sha256sum -c - >/dev/null 2>&1 && return 0   # the cached copy
  rm -f "$SRC/$3"; t="$(mktemp "$SRC/$3.XXXXXX")"   # each download is checked before it takes the cache's name
  for u in "$1" ${4:+"$4"}; do
    curl -fsSL --retry 5 --retry-all-errors --retry-delay 10 -o "$t" "$u" && echo "$2  $t" | sha256sum -c - >/dev/null 2>&1 &&
      { mv "$t" "$SRC/$3" && return 0; rm -f "$t"; echo "could not store $3"; exit 1; }
    echo "not the expected $3 from $u"
  done
  rm -f "$t"; echo "checksum mismatch: $3"; exit 1
}
ELECTRON_V=43.8.3
fetch https://github.com/libsdl-org/SDL/releases/download/release-$SDL_V/SDL2-$SDL_V.tar.gz "$SDL_SHA256" sdl-$SDL_V.tgz
fetch https://github.com/madler/zlib/releases/download/v$ZLIB_V/zlib-$ZLIB_V.tar.gz "$ZLIB_SHA256" zlib-$ZLIB_V.tgz \
  https://zlib.net/fossils/zlib-$ZLIB_V.tar.gz
fetch https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$MBED_V/mbedtls-$MBED_V.tar.bz2 "$MBED_SHA256" mbedtls-$MBED_V.tbz
fetch https://curl.se/download/curl-$CURL_V.tar.xz "$CURL_SHA256" curl-$CURL_V.txz
fetch https://github.com/electron/electron/releases/download/v$ELECTRON_V/electron-v$ELECTRON_V-win32-x64.zip 98efbd2d1c7bd44150c0aa800cd9ac5fefcefd2d44fd94958a95d6744d86c6de electron.zip
VK_V=1.4.304
fetch https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/v$VK_V.tar.gz 5e1a06b3f27e7581b55d1dea176fd97ee0a2f299406db2f437c1d2f297ceba5b vulkan-headers-$VK_V.tgz
fetch https://github.com/KhronosGroup/Vulkan-Loader/archive/refs/tags/v$VK_V.tar.gz 368d8281604a3f4dee038bfcc55c44e305031ec67f6e3fdd50cdeb83586c99f9 vulkan-loader-$VK_V.tgz
MPV_V=20261110; MPV_F=mpv-dev-x86_64-$MPV_V-git-a61f6c3abd.7z
fetch https://github.com/shinchiro/mpv-winbuild-cmake/releases/download/$MPV_V/$MPV_F f07b97a72f2394a7798d6e1d36d952bbfd63577e25cef051f716751ea5dc9688 mpv-dev.7z
for p in sdl-$SDL_V.tgz:SDL2-$SDL_V zlib-$ZLIB_V.tgz:zlib-$ZLIB_V mbedtls-$MBED_V.tbz:mbedtls-$MBED_V curl-$CURL_V.txz:curl-$CURL_V; do
  IFS=: read -r f d <<<"$p"; [ -d "$SRC/$d" ] || tar -xf "$SRC/$f" -C "$SRC"; done

TC="$WB/mingw.cmake"
cat > "$TC" <<T
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $CC)
set(CMAKE_CXX_COMPILER $CXX)
set(CMAKE_RC_COMPILER $X-windres)
set(CMAKE_FIND_ROOT_PATH /usr/$X $O)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
T
C=(-G Ninja -DCMAKE_TOOLCHAIN_FILE="$TC" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$O" -DCMAKE_C_FLAGS="-O2")
if [ ! -f "$O/lib/libSDL2.a" ] || [ "$(cat "$O/.sdl-version" 2>/dev/null || true)" != "$SDL_V" ]; then echo "== SDL2"
  cmake -S "$SRC/SDL2-$SDL_V" -B "$WB/b/sdl-$SDL_V" "${C[@]}" -DSDL_STATIC=ON -DSDL_SHARED=OFF -DSDL_TEST=OFF -DSDL_RENDER_D3D=OFF -DSDL_VULKAN=OFF >/dev/null
  ninja -C "$WB/b/sdl-$SDL_V" install >/dev/null; echo "$SDL_V" > "$O/.sdl-version"; fi
if [ ! -f "$O/lib/libz.a" ] || [ "$(cat "$O/.zlib-version" 2>/dev/null || true)" != "$ZLIB_V" ]; then echo "== zlib"
  rm -f "$O"/lib/libz*.a "$O"/lib/libzlib*.dll.a "$O"/bin/libzlib*.dll
  cmake -S "$SRC/zlib-$ZLIB_V" -B "$WB/b/zlib-$ZLIB_V" "${C[@]}" -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_TESTING=OFF >/dev/null
  ninja -C "$WB/b/zlib-$ZLIB_V" install >/dev/null; cp "$O/lib/libzs.a" "$O/lib/libz.a"; echo "$ZLIB_V" > "$O/.zlib-version"; fi   # (the static library of zlib 1.4's CMake is named libzs.a on Windows)
if [ ! -f "$O/lib/libmbedtls.a" ] || [ "$(cat "$O/.mbed-version" 2>/dev/null || true)" != "$MBED_V" ]; then echo "== mbedTLS"
  cmake -S "$SRC/mbedtls-$MBED_V" -B "$WB/b/mbed-$MBED_V" "${C[@]}" -DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DUSE_SHARED_MBEDTLS_LIBRARY=OFF -DMBEDTLS_FATAL_WARNINGS=OFF >/dev/null
  ninja -C "$WB/b/mbed-$MBED_V" install >/dev/null; echo "$MBED_V" > "$O/.mbed-version"; fi
if [ ! -f "$O/lib/libcurl.a" ] || [ "$(cat "$O/.curl-version" 2>/dev/null || true)" != "$CURL_V" ] || [ ! -x "$O/bin/curl-config" ] || [ "$("$O/bin/curl-config" --ssl-backends)" != Schannel ]; then echo "== curl"
  cmake -S "$SRC/curl-$CURL_V" -B "$WB/b/curl-$CURL_V" "${C[@]}" -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF \
    -DCURL_USE_MBEDTLS=OFF -DCURL_USE_SCHANNEL=ON -DCURL_USE_OPENSSL=OFF \
    -DZLIB_INCLUDE_DIR="$O/include" -DZLIB_LIBRARY="$O/lib/libz.a" \
    -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DUSE_NGHTTP2=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DUSE_LIBIDN2=OFF -DUSE_WIN32_IDN=OFF -DCURL_DISABLE_LDAP=ON \
    -DENABLE_THREADED_RESOLVER=ON -DCURL_CA_BUNDLE=none -DCURL_CA_PATH=none -DCURL_DISABLE_SRP=ON >/dev/null
  ninja -C "$WB/b/curl-$CURL_V" install >/dev/null; echo "$CURL_V" > "$O/.curl-version"; fi
if [ ! -f "$O/lib/libGLESv2.dll.a" ]; then echo "== ANGLE (Electron $ELECTRON_V)"
  rm -rf "$WB/b/angle"; mkdir -p "$WB/b/angle"
  (cd "$WB/b/angle" && unzip -q -o "$SRC/electron.zip" libEGL.dll libGLESv2.dll LICENSES.chromium.html)
  cp "$WB/b/angle/libEGL.dll" "$WB/b/angle/libGLESv2.dll" "$O/bin/"
  gzip -9 -c "$WB/b/angle/LICENSES.chromium.html" > "$O/bin/LICENSES.chromium.html.gz"
  { echo "LIBRARY libGLESv2.dll"; echo EXPORTS; $X-objdump -p "$O/bin/libGLESv2.dll" | awk '$NF ~ /^gl[A-Za-z0-9_]+$/ {print $NF}' | sort -u; } > "$WB/b/angle/GLESv2.def"
  $X-dlltool -d "$WB/b/angle/GLESv2.def" -l "$O/lib/libGLESv2.dll.a"
  # the Khronos headers (GLES2, EGL, KHR) from SDL's source tree
  for d in GLES2 EGL KHR; do mkdir -p "$O/include/$d"; cp "$SRC/SDL2-$SDL_V/src/video/khronos/$d/"*.h "$O/include/$d/"; done
fi
if [ ! -f "$O/bin/libmpv-2.dll" ]; then echo "== libmpv ($MPV_V)"
  rm -rf "$WB/b/mpv"; mkdir -p "$WB/b/mpv"; (cd "$WB/b/mpv" && 7z x -y "$SRC/mpv-dev.7z" >/dev/null)
  mkdir -p "$O/include/mpv"; cp "$WB/b/mpv/include/mpv/client.h" "$O/include/mpv/"; cp "$WB/b/mpv/libmpv-2.dll" "$O/bin/"
fi
if [ ! -f "$O/bin/fallback/vulkan-1.dll" ]; then echo "== Vulkan loader ($VK_V)"
  for r in Headers Loader; do [ -d "$SRC/Vulkan-$r-$VK_V" ] || tar -xf "$SRC/vulkan-${r,,}-$VK_V.tgz" -C "$SRC"; done
  cmake -S "$SRC/Vulkan-Headers-$VK_V" -B "$WB/b/vkh" -G Ninja -DCMAKE_INSTALL_PREFIX="$WB/b/vkh/out" >/dev/null && cmake --install "$WB/b/vkh" >/dev/null
  cmake -S "$SRC/Vulkan-Loader-$VK_V" -B "$WB/b/vkl" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$TC" -DCMAKE_BUILD_TYPE=Release -DVULKAN_HEADERS_INSTALL_DIR="$WB/b/vkh/out" \
    -DUSE_GAS=ON -DBUILD_TESTS=OFF -DENABLE_WERROR=OFF -DCMAKE_SHARED_LINKER_FLAGS="-static-libgcc -static-libstdc++ -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic" >/dev/null
  cmake --build "$WB/b/vkl" >/dev/null
  mkdir -p "$O/bin/fallback"; cp "$(find "$WB/b/vkl" -name 'vulkan-1.dll' | head -1)" "$O/bin/fallback/"; $X-strip "$O/bin/fallback/vulkan-1.dll"
  cp "$SRC/Vulkan-Loader-$VK_V/LICENSE.txt" "$O/bin/fallback/LICENSE-vulkan-loader.txt"
fi
ls "$O/lib" "$O/bin" | tr '\n' ' '; echo
echo DEPS_OK
