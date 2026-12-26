#!/bin/bash
# packaging/windows/pack.sh [--clean]: Origin for Windows compiled, then in OUT (default dist/):
#   <appid>_<version>_windows_setup.exe (+ .sha256)   the installer the app's updater looks for (SB_PKG_KIND)
#   <appid>_<version>_windows_portable.zip            the same files to unpack anywhere (settings still in %LOCALAPPDATA%)
# Needs tools/windows/build-deps.sh, tools/build-engine.sh windows and makensis (apt install nsis). Use --clean for a release.
# A signed build (the release workflow): with TO_SIGN=<folder> it also leaves Origin.exe and Uninstall.exe there, and
# pack.sh --repack <folder with the two signed> then makes the setup and the zip again around them, compiling nothing
# (same BUILD_ROOT, OUT and TO_SIGN).
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/../../tools/paths.sh"
SIGNED=""; if [ "${1:-}" = --repack ]; then SIGNED="${2:?usage: pack.sh --repack SIGNED_FOLDER}"; else bash "$ROOT/tools/build.sh" windows "$@"; fi
V="$(tr -d '[:space:]' < "$ROOT/VERSION")"; O="$BUILD_ROOT/windows/out"; P="$BUILD_ROOT/windows/pkg"; S="$P/Origin"; OUT="${OUT:-$ROOT/dist}"; NSIS=()
if [ -n "$SIGNED" ]; then
  [ -s "$SIGNED/Origin.exe" ] && [ -s "$SIGNED/Uninstall.exe" ] || { echo "no signed Origin.exe and Uninstall.exe in $SIGNED"; exit 1; }
  rm -f "$OUT/COMMIT"   # (no longer what release.sh build made: release.sh publish on a PC refuses it)
  cp "$SIGNED/Origin.exe" "$S/"
  NSIS=(-DUNINST_REF="${TO_SIGN:?}/Uninstall.exe" -DUNINST_SIGNED="$SIGNED/Uninstall.exe")
else
  [ -f "$WB/engine/libsbengine.dll" ] || { echo "no P2P engine: tools/build-engine.sh windows"; exit 1; }
  bash "$ROOT/tools/build-seek-preview.sh" windows "$O"
  rm -rf "$P"; mkdir -p "$S" "$OUT"
  cp "$O/Origin.exe" "$O/libEGL.dll" "$O/libGLESv2.dll" "$O/libmpv-2.dll" "$O/libseekpreview.dll" "$WB/engine/libsbengine.dll" "$S/"
  mkdir -p "$S/fallback"; cp "$O/fallback/vulkan-1.dll" "$S/fallback/"   # (used only on a PC without a Vulkan loader of its own)
  python3 "$ROOT/tools/i18n-check.py" --stage-assets "$S/assets"
  cp -r "$ROOT/third_party/licenses" "$S/licenses"; rm -rf "$S/licenses/dovi"; cp "$WB/deps/bin/LICENSES.chromium.html.gz" "$S/licenses/"
  cp "$ROOT/LICENSE" "$S/licenses/Origin-GPL-3.0.txt"
  cp "$ROOT/docs/privacy.md" "$S/PRIVACY.md"   # what the setup's Privacy page sums up, in full
  printf '{\n  "id": "%s",\n  "version": "%s",\n  "title": "Origin"\n}\n' "$APPID" "$V" > "$S/appinfo.json"
  if [ -n "${TO_SIGN:-}" ]; then mkdir -p "$TO_SIGN"; cp "$S/Origin.exe" "$TO_SIGN/"; NSIS=(-DUNINST_OUT="$TO_SIGN/Uninstall.exe"); fi
fi
SETUP="$OUT/${APPID}_${V}_windows_setup.exe"; ZIP="$OUT/${APPID}_${V}_windows_portable.zip"
bash "$ROOT/packaging/windows/manifest.sh" "$S" "$P/installed-root.txt" "$P/installed-root.nsh"
makensis -V2 -DVERSION="$V" -DSRC="$S" -DMANIFEST="$P/installed-root.txt" -DROOT_FILES="$P/installed-root.nsh" -DICON="$BUILD_ROOT/windows/build/origin.ico" -DOUT="$SETUP" "${NSIS[@]}" "$ROOT/packaging/windows/installer.nsi"
(cd "$OUT" && sha256sum "$(basename "$SETUP")" > "$(basename "$SETUP").sha256")
rm -f "$ZIP"; python3 -I -c 'import sys, os, zipfile
src, out = sys.argv[1], sys.argv[2]; base = os.path.dirname(src)
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for d, _, fs in os.walk(src):
        for f in sorted(fs): p = os.path.join(d, f); z.write(p, os.path.relpath(p, base))' "$S" "$ZIP"
ls -l "$SETUP" "$ZIP" | awk '{printf "  %-62s %6.1f MB\n", $NF, $5/1048576}'
