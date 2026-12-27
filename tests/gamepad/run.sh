#!/bin/bash
# tests/gamepad/run.sh : which key each button of a game controller is, on a page, in the player and where text is typed.
set -e
cd "$(dirname "$0")/../.."; B="${OUT:-build}"; mkdir -p "$B"
${CC:-cc} -std=gnu11 -Wall -Wextra ${SB_ASAN:+-fsanitize=address,undefined} -Isrc -Ithird_party/cjson -o "$B/gamepad_test" tests/gamepad/gamepad_test.c
"$B/gamepad_test"
