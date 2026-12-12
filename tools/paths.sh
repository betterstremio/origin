# Where things are, for every build and packaging script. Sourced, not run. Each one can be set from outside.
#   ROOT          this checkout
#   ORIGIN_BUILD  private folder outside the repo: toolchains, SDK, keys, the official IPK's unpacked files
#   KEYS          the private keys file (see tools/sbkeys.py)
#   AB            what every Android build shares: dependencies, P2P engine, Gradle, test media
#   WB            the same for the Windows build
#   MB            the same for the macOS build, one per MAC_ARCH (arm64, or x86_64 for Intel Macs)
#   IB            the same for the iOS and tvOS builds (tools/apple/build-deps.sh), one folder per slice
#   BUILD_ROOT    objects and outputs of this checkout. A checkout on a Windows drive (WSL) builds on the Linux side, one
#                 folder per checkout, so two worktrees never link each other's objects
ROOT="${ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
ORIGIN_BUILD="${ORIGIN_BUILD:-$HOME/origin-build}"
KEYS="${KEYS:-$ORIGIN_BUILD/keys.env}"
AB="${AB:-$HOME/abuild}"
WB="${WB:-$HOME/wbuild}"   # the Windows build's dependencies (tools/windows/build-deps.sh)
MAC_ARCH="${MAC_ARCH:-arm64}"; MSUF=""; [ "$MAC_ARCH" = arm64 ] || MSUF="-$MAC_ARCH"   # the Mac's CPU: arm64, or x86_64 for Intel Macs (their own folders)
MB="${MB:-$HOME/mbuild$MSUF}"   # the macOS build's dependencies (tools/macos/build-deps.sh)
IB="${IB:-$HOME/ibuild}"   # the iOS and tvOS builds' dependencies (tools/apple/build-deps.sh)
case "$ROOT" in /mnt/*) BUILD_ROOT="${BUILD_ROOT:-$HOME/obuild/$(basename "$ROOT")}";; *) BUILD_ROOT="${BUILD_ROOT:-$ROOT/build}";; esac
APPID="${APPID:-io.github.betterstremio.origin}"   # 3.0.0 on; 2.1.12 was the last tv.stremioorigin.app (Stremio Origin's id)
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN)}"
TP="$ROOT/third_party"
