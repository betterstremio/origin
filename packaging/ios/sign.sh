#!/bin/bash
# packaging/ios/sign.sh APP_OR_IPA [--install DEVICE]: signs Origin for one's own iPhone or iPad, with one's own Apple
# development certificate and a provisioning profile that lists the device, and optionally installs it.
#   IOS_IDENTITY  the certificate: its name or SHA-1 (security find-identity -v -p codesigning). Required.
#   IOS_PROFILE   the .mobileprovision file: a wildcard profile or one for this app's id (APPID, tools/paths.sh), that
#                 lists the device. Required. (Xcode keeps its profiles in ~/Library/Developer/Xcode/UserData/
#                 Provisioning Profiles.)
#   OUT           where the signed IPA goes (default dist/)
# Nothing of the signer's goes into the repository: the certificate stays in the keychain and the profile where it is.
# A free Apple ID's profile lasts 7 days (a paid account's, a year); then this is run again.
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/../../tools/paths.sh"
IN="${1:?usage: sign.sh Origin.app|Origin.ipa [--install DEVICE]}"; shift || true
DEVICE=""; [ "${1:-}" = --install ] && DEVICE="${2:?--install needs a device (xcrun devicectl list devices)}"
: "${IOS_IDENTITY:?set IOS_IDENTITY (security find-identity -v -p codesigning)}"
: "${IOS_PROFILE:?set IOS_PROFILE (a .mobileprovision file that lists the device)}"
OUT="${OUT:-$ROOT/dist}"; W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
case "$IN" in
  *.ipa) unzip -q "$IN" -d "$W/x"; A="$W/x/Payload/Origin.app";;
  *.app) mkdir -p "$W/x/Payload"; cp -R "$IN" "$W/x/Payload/Origin.app"; A="$W/x/Payload/Origin.app";;
  *) echo "give an Origin.app or an .ipa"; exit 1;;
esac
security cms -D -i "$IOS_PROFILE" > "$W/profile.plist"
/usr/libexec/PlistBuddy -x -c 'Print :Entitlements' "$W/profile.plist" > "$W/ent.plist"
PREFIX="$(/usr/libexec/PlistBuddy -c 'Print :ApplicationIdentifierPrefix:0' "$W/profile.plist")"
IDS="$(/usr/libexec/PlistBuddy -c 'Print :Entitlements:application-identifier' "$W/profile.plist")"
case "$IDS" in "$PREFIX.*") ;; "$PREFIX.$APPID") ;; *) echo "STOPPED: the profile is for $IDS, not for $APPID"; exit 1;; esac
/usr/libexec/PlistBuddy -c "Set :application-identifier $PREFIX.$APPID" "$W/ent.plist"   # (a wildcard profile allows this id; the app must claim the id itself)
cp "$IOS_PROFILE" "$A/embedded.mobileprovision"
rm -rf "$A/_CodeSignature"
for f in "$A"/Frameworks/*.dylib; do [ -f "$f" ] && codesign --force --sign "$IOS_IDENTITY" --timestamp=none "$f"; done
codesign --force --sign "$IOS_IDENTITY" --entitlements "$W/ent.plist" --timestamp=none "$A"
codesign --verify --strict --deep "$A"
mkdir -p "$OUT"; IPA="$OUT/${APPID}_signed.ipa"; rm -f "$IPA"
(cd "$W/x" && zip -qry "$IPA" Payload)
echo "signed: $IPA ($(du -h "$IPA" | cut -f1))"
[ -z "$DEVICE" ] || xcrun devicectl device install app --device "$DEVICE" "$A"
