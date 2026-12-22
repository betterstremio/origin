#!/bin/bash
# tests/discord/run.sh : builds the Discord status tests and runs them; SB_ASAN=1 for a sanitizer build.
#   discord_test: core/discord_msg.c (the frames, the activity, its JSON) and core/discord_ipc.c against a stand-in Discord
#   presence_test: core/discord.c end to end, with a stand-in player and settings, and short waits instead of Discord's 15 s
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
FL=(-std=c11 -D_GNU_SOURCE -DSB_DISCORD=1 -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson")
LIB=("$ROOT/src/core/discord_msg.c" "$ROOT/src/core/discord_ipc.c" "$ROOT/third_party/cjson/cJSON.c" -lpthread -lm)
cc "${FL[@]}" "$ROOT/tests/discord/discord_test.c" "${LIB[@]}" -o "$OUT/discord_test"
cc "${FL[@]}" '-DSB_DISCORD_CLIENT_ID="42"' -DGAP_MS=1000 -DRETRY_MS=500 "$ROOT/tests/discord/presence_test.c" \
  "$ROOT/src/core/discord.c" "${LIB[@]}" -o "$OUT/discord_presence_test"
"$OUT/discord_test"
"$OUT/discord_presence_test"
