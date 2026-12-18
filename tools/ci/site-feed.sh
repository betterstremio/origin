#!/bin/bash
# tools/ci/site-feed.sh X.Y.Z SITE: the website's webOS listing, update files and download links for published release
# vX.Y.Z, committed and pushed from SITE (a checkout of betterstremio.github.io that can push). The apps read these
# before GitHub's release list. Run by the release workflow's publish job right after it publishes, and by
# publish.yml for a draft published by hand. Needs GH_TOKEN, GITHUB_REPOSITORY and RUNNER_TEMP, as on a runner.
set -euo pipefail
V="${1#v}"; SITE="$2"
[[ "$V" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "::error::version must be X.Y.Z"; exit 1; }
rel="$(gh api "repos/$GITHUB_REPOSITORY/releases/tags/v$V")" || { echo "::error::no published release v$V"; exit 1; }
[ "$(jq -r '"\(.draft) \(.prerelease)"' <<<"$rel")" = "false false" ] || { echo "::error::v$V is a draft or a prerelease, not published"; exit 1; }
# never an older release over a newer one (a late retry)
cur="$(jq -r .version "$SITE/webos/api/apps/io.github.betterstremio.origin/manifest.json" 2>/dev/null || echo 0.0.0)"
[ "$(printf '%s\n%s\n' "$cur" "$V" | sort -V | tail -1)" = "$V" ] || { echo "::error::the website lists $cur, newer than $V"; exit 1; }
jq -r .body <<<"$rel" > "$RUNNER_TEMP/notes.md"   # (the notes as published, with any edits made in the draft)
bash "$(dirname "$0")/../webos-feed.sh" "$V" "$RUNNER_TEMP/notes.md" "$SITE"
# the download page's version, file names and sizes; staged only when it worked, so the feeds always go out
if ! { jq .assets <<<"$rel" > "$RUNNER_TEMP/assets.json" && pages="$(node "$(dirname "$0")/../site-downloads.js" "$V" "$SITE" "$RUNNER_TEMP/assets.json")" &&
       git -C "$SITE" add -- $pages; }; then   # (page paths, no spaces)
  echo "::warning::the download page still shows the old version: run node tools/site-downloads.js $V <site> <assets.json> and push it"
fi
cd "$SITE"
git add webos updates
if git diff --cached --quiet; then echo "the website already lists $V"; exit 0; fi
git -c user.name="Better Stremio" -c user.email="better-stremio@users.noreply.github.com" commit -q -m "webOS listing, update files and download links $V"
git push -q origin HEAD:main
echo "site: webOS listing, update files and download links $V pushed" | tee -a "${GITHUB_STEP_SUMMARY:-/dev/null}"
