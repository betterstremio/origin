#!/bin/bash
# Keep the packaging and desktop build commands compatible.
set -euo pipefail
exec bash "$(dirname "$0")/build-ffmpeg.sh" "${1:?target}" seekpreview "${2:?output directory}"
