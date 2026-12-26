#!/bin/bash
# tools/arabic-fonts.sh : makes assets/fonts/Cairo-Bold.ttf and Amiri-Bold.ttf (the Arabic subtitle fonts) again from
# the google/fonts repository: one weight, and only the letters of Arabic, Persian, Urdu and Kurdish with the Latin of
# western and central Europe, so both together are a quarter of a megabyte instead of one. Neither font reserves its
# name, so a subset may keep it (SIL Open Font License, paragraph 3). Needs Python's fonttools; PYTHON picks the Python.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; PYTHON="${PYTHON:-python3}"
SRC=https://raw.githubusercontent.com/google/fonts/d50d12f162efc7bde4ce60f64b03949c56c9f317/ofl
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
curl -fsSLg "$SRC/cairo/Cairo%5Bslnt,wght%5D.ttf" -o "$W/cairo.ttf"
curl -fsSLg "$SRC/amiri/Amiri-Bold.ttf" -o "$W/amiri.ttf"
"$PYTHON" -I -m fontTools.varLib.instancer "$W/cairo.ttf" wght=700 slnt=0 --update-name-table -o "$W/cairo-bold.ttf"
LATIN=U+0020-007E,U+00A0-017F,U+2010-2015,U+2018-201E,U+2020-2022,U+2026,U+2030,U+2032,U+2033,U+2039,U+203A,U+20AC,U+2122
MARKS=U+200C-200F,U+202A-202E,U+2066-2069,U+25CC
ARABIC=U+060C,U+061B,U+061F-0655,U+0660-0670,U+0679,U+067E,U+0686,U+0688,U+0691,U+0695,U+0698,U+06A4,U+06A9,U+06AF
ARABIC=$ARABIC,U+06B5,U+06BA,U+06BE,U+06C0-06C3,U+06C6,U+06CC,U+06CE,U+06D2-06D5,U+06F0-06F9
sub() {
  "$PYTHON" -I -m fontTools.subset "$1" --output-file="$2" --unicodes="$LATIN,$MARKS,$ARABIC" --no-hinting \
    --layout-features=ccmp,locl,isol,fina,fin2,fin3,medi,med2,init,rlig,calt,liga,rclt,curs,kern,mark,mkmk \
    --name-IDs=0,1,2,3,4,5,6,13,14,16,17 --drop-tables+=DSIG,meta
}
sub "$W/cairo-bold.ttf" "$ROOT/assets/fonts/Cairo-Bold.ttf"
sub "$W/amiri.ttf" "$ROOT/assets/fonts/Amiri-Bold.ttf"
curl -fsSL "$SRC/cairo/OFL.txt" -o "$ROOT/assets/fonts/CAIRO-LICENSE.txt"
curl -fsSL "$SRC/amiri/OFL.txt" -o "$ROOT/assets/fonts/AMIRI-LICENSE.txt"
ls -l "$ROOT/assets/fonts"
