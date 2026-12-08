#!/usr/bin/env bash
# Prints the labels a new issue should get, one per line, from its text: TITLE, LABELS (the labels it has now, one per
# line) and BODY_FILE (a file holding the body; BODY instead, for tests) in the environment. The words matched are
# below. A person still picks the priority (P1: high, P2: medium, P3: low or backlog).
set -euo pipefail
title=$(tr '[:upper:]' '[:lower:]' <<<"${TITLE:-}")
body=${BODY:-}
[ -z "${BODY_FILE:-}" ] || body=$(<"$BODY_FILE")
text=$(printf '%s\n%s' "${TITLE:-}" "$body" | tr '[:upper:]' '[:lower:]')
have=${LABELS:-}

# match REGEX TEXT [-x]: 0 when it matches, 1 when not; grep's own failure (2) ends the script with it, so a broken
# pattern fails the workflow instead of reading as "no match"
match() {
  local r=0
  grep -qiE ${3:-} -- "$1" <<<"$2" || r=$?
  [ "$r" -le 1 ] || exit "$r"
  return "$r"
}
inTitle() { match "$1" "$title"; }
haveAny() { match "$1" "$have" -x; }

# Not yet triaged, unless someone already gave it a priority
haveAny 'P[123]: (high|medium|low)|backlog' || echo "needs-triage"

# Type, from the title only (bodies mention both)
if ! haveAny 'bug|enhancement|question'; then
  if inTitle 'crash|close[sd]?\b|error|does nothing|not supported|not returning|not work|n.t work|isn.t|fails?\b|failed|broken|bug|freez|stuck|black screen|no sound|wrong|missing|not (show|load|play)'; then
    echo "bug"
  elif inTitle 'feature|request|suggest|idea|please add|add (a|an|the|support)|would be|option to|allow|support for|improve'; then
    echo "enhancement"
  elif inTitle '\?$|how (do|can|to)'; then
    echo "question"
  fi
fi

# Area and platform: from the title when it names one; else from the body, where long reports mention everything, so
# the body gives an area only when it names one area, and a platform only when it names one platform.
area() {
  if match 'subtit|\bsubs?\b|\bsrt\b|opensubtitles|caption' "$1"; then echo "area: subtitles"; fi
  if match 'playback|player|seek|buffer|stutter|freez|audio|\bdts\b|truehd|atmos|\bhdr\b|dolby vision|remux|resume|keeps? loading|stream|screensaver' "$1"; then echo "area: playback"; fi
  if match 'add-?ons?\b' "$1"; then echo "area: addons"; fi
  if match '\btmdb\b|trakt|metadata|artwork|poster|banner|\blogo\b|synops' "$1"; then echo "area: metadata"; fi
  if match 'navigation|scroll|animation|layout|\bui\b|interface|home (screen|page|tab)|\brow\b|button' "$1"; then echo "area: ui"; fi
}
platform() {
  if match 'webos|\blg\b|\boled [a-z][0-9]' "$1"; then echo "webOS"; fi
  if match 'tizen|samsung' "$1"; then echo "Tizen"; fi
  if match 'android|google ?tv|fire ?tv|fire ?stick|mi (tv|box)|shield|chromecast|\bonn\b' "$1"; then echo "Android TV"; fi
  if match 'windows [0-9]|on windows|\[windows\]|^windows\b|\bwindows (pc|app|version)' "$1"; then echo "Windows"; fi
  if match '\bmac\b|macos|macbook' "$1"; then echo "macOS"; fi
}
for f in area platform; do
  got=$($f "$title")
  if [ -z "$got" ]; then
    got=$($f "$text")
    mapfile -t found <<<"$got"
    if [ "${#found[@]}" -gt 1 ]; then got=""; fi
  fi
  if [ -n "$got" ]; then echo "$got"; fi
done
exit 0
