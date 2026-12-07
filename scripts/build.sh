#!/bin/sh
# Build Physical Drummer with the vendored VIBE FM SDK, then add licences and
# the cheat sheet.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
if [ ! -f "$ROOT/firmware/physical-drummer/icon.png" ]; then
  python "$ROOT/tools/make_icon.py"
fi
cd "$ROOT/sdk"
sh tools/build.sh ../firmware/physical-drummer
cd "$ROOT"
python scripts/package.py
