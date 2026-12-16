#!/usr/bin/env bash
# Prepare the release source in the workflow's detached checkout of main.
set -euo pipefail

stop() { echo "::error::$*" >&2; exit 1; }
valid_version() { [[ "$1" =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]]; }

base=$(git rev-parse HEAD)
current=$(cat VERSION)
valid_version "$current" || stop "VERSION on main is not X.Y.Z"
previous=$(gh api "repos/$GITHUB_REPOSITORY/releases/latest" --jq .tag_name)
valid_version "${previous#v}" && [[ "$previous" == v* ]] || stop "The latest stable release has no X.Y.Z tag"
baseline=$(git rev-parse --verify "$previous^{commit}")

# An automatic release tag points to a version-only commit just off main.
# Use its parent to check the new commits, without rechecking an old release.
if ! git merge-base --is-ancestor "$baseline" "$base"; then
  read -r child parent extra <<< "$(git rev-list --parents -n 1 "$baseline")"
  [[ -n "$parent" && -z "$extra" && "$child" == "$baseline" ]] || stop "$previous has no single source parent"
  [[ $(git diff --name-only "$parent" "$baseline") == VERSION &&
     $(git show "$baseline:VERSION") == "${previous#v}" ]] || stop "$previous does not point to a version-only release commit"
  git merge-base --is-ancestor "$parent" "$base" || stop "$previous was not released from this main history"
  baseline=$parent
fi

version=${REQUESTED_VERSION:-}
if [[ -n "$version" ]]; then
  valid_version "$version" && [[ "$version" == "$current" ]] || stop "An explicit version must match VERSION on main"
else
  latest=${previous#v}
  [[ $(printf '%s\n' "$current" "$latest" | sort -V | tail -1) == "$latest" ]] ||
    stop "VERSION on main is already ahead of $previous. Enter $current to release it."
  IFS=. read -r major minor patch <<< "$latest"
  case "$BUMP" in
    patch) version="$major.$minor.$((patch + 1))" ;;
    minor) version="$major.$((minor + 1)).0" ;;
    major) version="$((major + 1)).0.0" ;;
    *) stop "Version bump must be patch, minor or major" ;;
  esac
fi

printf 'base=%s\nbaseline=%s\nprevious=%s\nversion=%s\n' "$base" "$baseline" "$previous" "$version" >> "$GITHUB_OUTPUT"
