#!/bin/bash
# What a release's commit messages may hold: nothing that names Claude, and a "Co-authored-by:" line only for AUTHOR or a
# contributor in ALLOWED (GitHub adds one to a PR's squash when Better Stremio pushed a fix or a merge to its branch).
#   git log RANGE --format=%B | tools/check-messages.sh AUTHOR "$(cat .github/contributors)"
# Fails closed: a co-author line that isn't exactly "Co-authored-by: Name <email>" is a failure. Exit 0 only when all pass.
set -u
[ $# -eq 2 ] || { echo "usage: check-messages.sh AUTHOR ALLOWED < messages"; exit 2; }
allowed="$(printf '%s\n%s\n' "$1" "$2" | tr -d '\r')"
re='^co-authored-by: (.+)$'
shopt -s nocasematch
while IFS= read -r line || [ -n "$line" ]; do
  line="${line%$'\r'}"
  [[ "$line" == *claude* ]] && { echo "a commit message names Claude: $line"; exit 1; }
  [[ "$line" == *co-authored* ]] || continue
  [[ "$line" =~ $re ]] || { echo "not a 'Co-authored-by: Name <email>' line: $line"; exit 1; }
  who="${BASH_REMATCH[1]}"
  ok=0
  while IFS= read -r a; do [ -n "$a" ] && [ "$who" == "$a" ] && ok=1; done <<< "$allowed"
  [ "$ok" = 1 ] || { echo "a commit is co-authored by $who: neither the author nor in .github/contributors"; exit 1; }
done
echo "commit messages: none names Claude, every co-author allowed"
