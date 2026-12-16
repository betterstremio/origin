#!/bin/bash
# Build the Windows setup from packaging/windows with stand-in files: what pack.sh stages (the exe, its DLLs, assets,
# licenses...) replaced by small placeholders, so installer.nsi and manifest.sh are checked by makensis on every change
# without the app, its libraries or the P2P engine. The setup made here installs nothing real and is thrown away.
# Needs makensis (apt install nsis) and python3. MAKENSIS can name another makensis.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
W=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/origin-win-setup.XXXXXXXX")
trap 'rm -rf "$W"' EXIT
S="$W/Origin"
mkdir -p "$S/fallback" "$S/assets/i18n" "$S/licenses"
# the root files pack.sh puts there, by the same names (manifest.sh records them; the uninstaller removes them)
for f in Origin.exe libEGL.dll libGLESv2.dll libmpv-2.dll libsbengine.dll appinfo.json PRIVACY.md; do
  printf 'placeholder %s\n' "$f" > "$S/$f"
done
printf 'placeholder\n' > "$S/fallback/vulkan-1.dll"
printf '{}\n' > "$S/assets/i18n/en.json"
cp LICENSE "$S/licenses/Origin-GPL-3.0.txt"
# a 16x16 icon (one 32-bit BMP image): the setup's own and its uninstaller's
python3 -I - "$W/origin.ico" <<'PY'
import struct, sys
w = h = 16
pixels = bytes([0x40, 0x80, 0xff, 0xff]) * (w * h)
mask = bytes(4 * h)  # 1-bit AND mask, rows padded to 32 bits
bmp = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, len(pixels) + len(mask), 0, 0, 0, 0) + pixels + mask
ico = struct.pack("<HHH", 0, 1, 1) + struct.pack("<BBBBHHII", w, h, 0, 0, 1, 32, len(bmp), 22) + bmp
open(sys.argv[1], "wb").write(ico)
PY
bash packaging/windows/manifest.sh "$S" "$W/installed-root.txt" "$W/installed-root.nsh"
V="$(tr -d '[:space:]' < VERSION)"
"${MAKENSIS:-makensis}" -V2 -DVERSION="$V" -DSRC="$S" -DMANIFEST="$W/installed-root.txt" \
  -DROOT_FILES="$W/installed-root.nsh" -DICON="$W/origin.ico" -DOUT="$W/setup.exe" packaging/windows/installer.nsi
[ -s "$W/setup.exe" ] || { echo "makensis made no setup"; exit 1; }
echo "installer.nsi builds: $(wc -c < "$W/setup.exe" | tr -d " ") bytes with placeholder files"
