#!/bin/bash
# tests/tizen-load/run.sh : the Tizen library loader (src/platform/tizen/elfload.c) is given small 32-bit ARM libraries built
# in memory, whole and then damaged one field of its dynamic metadata at a time. It must lay out the whole one and refuse
# every damaged one without reading outside the image, and it must delete a thread-local key only when it made one.
# Nothing is run from the libraries: they are data only. Needs elf.h (Linux; elsewhere ELF_INC names a folder holding one).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
inc=()
if [ ! -e /usr/include/elf.h ]; then
  if [ -z "${ELF_INC:-}" ]; then echo "tizen-load: skipped (no elf.h: set ELF_INC to a folder with one)"; exit 0; fi
  inc=(-I"$ROOT/tests/tizen-load/compat" -I"$ELF_INC")
fi
cc -std=gnu11 -D_GNU_SOURCE -DSB_TPK=1 -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  ${inc[@]+"${inc[@]}"} "$ROOT/tests/tizen-load/load_test.c" -o "$ROOT/build/tizen_load_test" -lpthread -ldl
"$ROOT/build/tizen_load_test"
