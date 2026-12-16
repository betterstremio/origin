"""Write the build-path changes a release reviewer sees before approval."""

import os
import re
import subprocess
import sys
from urllib.parse import urlsplit

PATHS = (".github", "tools", "packaging", "third_party", "CMakeLists.txt")
HTTPS = re.compile(r"""https://[^\s<>"'`]+""", re.IGNORECASE)


def git(*args, allowed=(0,), stdin=None):
    result = subprocess.run(
        ["git", *args], input=stdin, capture_output=True, text=True, errors="replace"
    )
    if result.returncode not in allowed:
        raise SystemExit(result.stderr or f"git {args[0]} failed")
    return result.stdout


def hosts(revision):
    lines = git("grep", "-I", "-h", "-i", "-e", "https://", revision, "--", *PATHS, allowed=(0, 1))
    found = set()
    for url in HTTPS.findall(lines):
        try:
            host = urlsplit(url).hostname
        except ValueError:
            continue
        if host and re.fullmatch(r"[a-z0-9_.:-]+", host):
            found.add(host.rstrip("."))
    return found


previous = os.environ.get("RELEASE_PREVIOUS_TAG") or next(
    (
        tag
        for tag in git(
            "for-each-ref", "--merged=HEAD", "--sort=-version:refname", "--format=%(refname:short)", "refs/tags"
        ).splitlines()
        if re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", tag) and tag not in sys.argv[1:]
    ),
    None,
)
base = previous or git("hash-object", "-t", "tree", "--stdin", stdin="").strip()
head = git("rev-parse", "HEAD").strip()
stat = git("diff", "--stat", "--no-ext-diff", f"{base}..{head}", "--", *PATHS)
added = sorted(hosts(head) - hosts(base)) if previous else sorted(hosts(head))

with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as summary:
    print("### Build path review", file=summary)
    print(f"\nBaseline: `{previous or 'empty tree'}`. Run commit: `{head}`.\n", file=summary)
    for line in (stat or "No build path changes.").splitlines():
        print(f"    {line}", file=summary)
    print("\n#### New HTTPS hosts\n", file=summary)
    for host in added or ["None found."]:
        print(f"    {host}", file=summary)
