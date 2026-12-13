#!/bin/bash
# Keep the root files of the staged installer separate from its portable zip.
set -euo pipefail
python3 - "${1:?usage: manifest.sh STAGED_FOLDER OUTPUT INCLUDE}" "${2:?missing output path}" "${3:?missing include path}" <<'PY'
from pathlib import Path
import re
import sys

stage = Path(sys.argv[1])
output = Path(sys.argv[2])
include = Path(sys.argv[3])
names = sorted(file.name for file in stage.iterdir() if file.is_file())
for name in names:
    if (
        not re.fullmatch(r"[a-zA-Z0-9._-]{1,255}", name)
        or name.endswith(".")
        or name.lower() in {"uninstall.exe", "installed-root.txt", "installed-root.next"}
    ):
        raise SystemExit(f"cannot record installed file {name!r}")
output.write_bytes("".join(f"{name}\r\n" for name in names).encode("ascii"))
include.write_text(
    "!macro SkipCurrentRootFile NAME TARGET\n"
    + "".join(f'  StrCmp ${{NAME}} "{name}" ${{TARGET}}\n' for name in names)
    + "!macroend\n",
    encoding="ascii",
)
PY
