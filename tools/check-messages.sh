#!/bin/bash
# Release messages cannot name Claude. Co-author trailers may credit AUTHOR, a contributor in ALLOWED, or GitHub Copilot.
# The Copilot exception applies only to trailers. Primary authors and committers are checked separately.
#   git log RANGE --format=%B | tools/check-messages.sh AUTHOR "$(cat .github/contributors)"
# Fails closed: a co-author line that isn't exactly "Co-authored-by: Name <email>" is a failure. Exit 0 only when all pass.
set -u
[ $# -eq 2 ] || { echo "usage: check-messages.sh AUTHOR ALLOWED < messages"; exit 2; }
allowed="$(printf '%s\n%s\n' "$1" "$2" | tr -d '\r')"
copilot='Copilot <223556219+Copilot@users.noreply.github.com>'
re='^co-authored-by: (.+)$'
shopt -s nocasematch
while IFS= read -r line || [ -n "$line" ]; do
  line="${line%$'\r'}"
  [[ "$line" == *claude* ]] && { echo "a commit message names Claude: $line"; exit 1; }
  [[ "$line" == *co-authored* ]] || continue
  [[ "$line" =~ $re ]] || { echo "not a 'Co-authored-by: Name <email>' line: $line"; exit 1; }
  who="${BASH_REMATCH[1]}"
  [ "$who" = "$copilot" ] && continue
  ok=0
  while IFS= read -r a; do [ -n "$a" ] && [ "$who" == "$a" ] && ok=1; done <<< "$allowed"
  [ "$ok" = 1 ] || { echo "a commit is co-authored by $who: neither the author nor in .github/contributors"; exit 1; }
done
echo "commit messages: none names Claude, every co-author allowed"
