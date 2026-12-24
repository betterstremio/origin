# Keep host headers and libraries out of the Android sysroot.
unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH OBJC_INCLUDE_PATH LIBRARY_PATH
# The NDK uses the darwin-x86_64 directory on Apple Silicon as well.
NDK="${NDK:-${ANDROID_HOME:-$HOME/android-sdk}/ndk/30.0.16248370}"
API="${API:-24}"
case "$(uname -s)" in
  Darwin) NDK_HOST=darwin-x86_64;;
  Linux) NDK_HOST=linux-x86_64;;
  *) echo "Android builds need Linux or macOS" >&2; exit 1;;
esac
NDKBIN="$NDK/toolchains/llvm/prebuilt/$NDK_HOST/bin"
[ -x "$NDKBIN/clang" ] || { echo "Android NDK compiler missing in $NDKBIN (set NDK)" >&2; exit 1; }
