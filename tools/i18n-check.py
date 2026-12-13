#!/usr/bin/env python3
"""tools/i18n-check.py : checks the translation files in assets/i18n.

Fails (exit 1) on:
  - a file that is not a JSON object with string values (or that repeats a key inside itself);
  - a string that two files of one language translate differently (the app merges the files of a language, and the
    one read last wins: which one that was depended on the file system before the files were read in name order);
  - a translation whose placeholders ({name}, %s, %d ...) differ from those of its English text.
pt-BR is read on top of pt (src/core/i18n.c), so a pt-BR file may override a pt string.

--missing lists the literals of T("...") and T1("...") in src/ that a language has no translation for (informational:
only the calls that name their string directly are found, not the ones from a table read later).
"""
import argparse, collections, glob, json, os, re, shutil, sys
from pathlib import Path

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIR = os.path.join(ROOT, "assets", "i18n")
PH = re.compile(r"\{[A-Za-z_]+\}|%[-+ 0#]*\d*(?:\.\d+)?(?:ll|l|h)?[a-zA-Z%]")


def files_of(lang):
    base = os.path.join(DIR, lang + ".json")
    mods = sorted(glob.glob(os.path.join(DIR, lang + ".*.json")))
    return ([base] if os.path.exists(base) else []) + mods


def languages():
    return sorted({os.path.basename(f).split(".")[0] for f in glob.glob(os.path.join(DIR, "*.json"))})


def load(path, errors):
    def pairs(p):
        c = collections.Counter(k for k, _ in p)
        for k, n in c.items():
            if n > 1:
                errors.append("%s: %r is there %d times" % (os.path.relpath(path, ROOT), k, n))
        return dict(p)

    try:
        with open(path, encoding="utf-8") as f:
            d = json.load(f, object_pairs_hook=pairs)
    except (OSError, ValueError) as e:
        errors.append("%s: %s" % (os.path.relpath(path, ROOT), e))
        return {}
    if not isinstance(d, dict):
        errors.append("%s: not a JSON object" % os.path.relpath(path, ROOT))
        return {}
    for k, v in d.items():
        if not isinstance(v, str):
            errors.append("%s: the value of %r is not a string" % (os.path.relpath(path, ROOT), k))
    return {k: v for k, v in d.items() if isinstance(v, str)}


PLURAL = re.compile(r"^(.*)#([a-z]+)$")


def plural_of(key):
    """('{n} years ago', 'few') for '{n} years ago#few'; (key, '') for a plain string; cat '?' for an unknown one"""
    m = PLURAL.match(key)
    if not m:
        return key, ""
    return m.group(1), m.group(2) if m.group(2) in ("zero", "one", "two", "few", "many") else "?"


def check(errors):
    dicts = {}
    for lang in languages():
        seen = {}
        merged = {}
        for path in files_of(lang):
            for k, v in load(path, errors).items():
                if k == "__name":
                    merged[k] = v
                    continue
                if k in seen and seen[k][1] != v:
                    errors.append("%s: %r is %r here and %r in %s" % (
                        os.path.relpath(path, ROOT), k, v, seen[k][1], os.path.relpath(seen[k][0], ROOT)))
                seen.setdefault(k, (path, v))
                merged[k] = v
        dicts[lang] = merged
        for k, v in merged.items():
            base, cat = plural_of(k)
            if cat == "?":
                errors.append("%s: %r has no known plural category (#zero #one #two #few #many)" % (lang, k))
            if v and cat in ("zero", "one", "two"):
                # a form for exactly 0, 1 or 2 may say the number in words: it keeps only what the English text asks
                if not set(PH.findall(v)) <= set(PH.findall(base)):
                    errors.append("%s: %r has other placeholders in %r" % (lang, k, v))
            elif v and sorted(PH.findall(base)) != sorted(PH.findall(v)):
                errors.append("%s: %r has other placeholders in %r" % (lang, k, v))
    return dicts


def literals():
    pat = re.compile(r'\bT[1n]?\(\s*((?:"(?:[^"\\]|\\.)*"\s*)+)')
    out = collections.defaultdict(set)
    for p in glob.glob(os.path.join(ROOT, "src", "**", "*.[chm]"), recursive=True):
        if "jpeg62" in p:
            continue
        with open(p, encoding="utf-8", errors="replace") as f:
            t = f.read()
        for m in pat.finditer(t):
            s = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1)))
            try:
                s = json.loads('"' + s + '"')
            except ValueError:
                continue
            out[s].add(os.path.relpath(p, ROOT))
    return out


def stage(dicts, dest, assets):
    # A previous build's feature files would override the new dictionaries at runtime.
    if dest.exists() and any(dest.iterdir()):
        raise SystemExit("Expected an empty staging directory: %s" % dest)
    if assets:
        source = os.path.join(ROOT, "assets")
        shutil.copytree(source, dest, dirs_exist_ok=True,
                        ignore=lambda path, names: ["i18n"] if path == source else [])
        dest = dest / "i18n"
    dest.mkdir(parents=True, exist_ok=True)
    for lang, strings in dicts.items():
        # The marker tells the app (src/core/i18n.c) to read no <lang>.*.json beside it: an older copy's files left
        # there (a portable zip unpacked over the last one) would override the new strings.
        data = json.dumps(dict(strings, __packed=True), ensure_ascii=False, separators=(",", ":"))
        (dest / (lang + ".json")).write_text(data, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--missing", action="store_true")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--stage-assets", type=Path, help="copy assets with one dictionary per language")
    group.add_argument("--pack", type=Path, help="write only the merged dictionaries")
    args = parser.parse_args()
    errors = []
    dicts = check(errors)
    for e in errors:
        print("i18n: " + e)
    if args.missing:
        lit = literals()
        for lang, d in sorted(dicts.items()):
            miss = sorted(s for s in lit if s not in d and (lang != "pt-BR" or s not in dicts.get("pt", {})))
            print("%s: %d of %d strings of src/ have no translation" % (lang, len(miss), len(lit)))
            for s in miss:
                print("    %r  (%s)" % (s, sorted(lit[s])[0]))
    if errors:
        print("i18n: %d problem(s)" % len(errors))
        return 1
    if args.stage_assets or args.pack:
        stage(dicts, args.stage_assets or args.pack, bool(args.stage_assets))
    print("i18n: %d languages, no conflict between files, placeholders agree" % len(dicts))
    return 0


if __name__ == "__main__":
    sys.exit(main())
