#!/bin/bash
# Who may be in a release: every commit committed by AUTHOR (or GitHub, for a PR squash-merged there), and written by AUTHOR or by a contributor in ALLOWED (one
# "Name <email>" a line, from .github/contributors: a contributor's squashed PR keeps them as its author).
#   git log RANGE --format='%an <%ae>%x09%cn <%ce>' | tools/check-authors.sh AUTHOR "$(cat .github/contributors)"
# Plain string compares, no grep: any doubt (a bad line, a name not listed) is a failure. Exit 0 only when all pass.
set -u
[ $# -eq 2 ] || { echo "usage: check-authors.sh AUTHOR ALLOWED < log"; exit 2; }
author="$1"; allowed="$(printf '%s\n' "$2" | tr -d '\r')"
while IFS= read -r who; do   # the whole list first: a line that isn't "Name <email>" stops everything
  [ -z "$who" ] || [[ "$who" =~ ^[^\<\>]+\ \<[^\<\>@\ ]+@[^\<\>\ ]+\>$ ]] || { echo "not a 'Name <email>' line in the list: $who"; exit 1; }
done <<< "$allowed"
n=0
while IFS= read -r line || [ -n "$line" ]; do
  line="${line%$'\r'}"
  [ -n "$line" ] || continue
  case "$line" in *$'\t'*) ;; *) echo "not an 'author<TAB>committer' line: $line"; exit 1;; esac
  a="${line%%$'\t'*}"; c="${line#*$'\t'}"
  n=$((n + 1))
  # committed by AUTHOR, or by GitHub itself when a PR is squash-merged on github.com
  [ "$c" = "$author" ] || [ "$c" = "GitHub <noreply@github.com>" ] || { echo "a commit is committed by $c, not $author or GitHub"; exit 1; }
  [ "$a" = "$author" ] && continue
  ok=0
  while IFS= read -r who; do [ -n "$who" ] && [ "$a" = "$who" ] && ok=1; done <<< "$allowed"
  [ "$ok" = 1 ] || { echo "a commit is by $a: neither $author nor in .github/contributors"; exit 1; }
done
echo "$n commits: every author and committer allowed"
