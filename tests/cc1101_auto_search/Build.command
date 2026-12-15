#!/usr/bin/env bash
# Build the T-Embed image locally. This script never opens a serial port.
set -euo pipefail
cd "$(dirname "$0")/../.."
target=lilygo-t-embed-cc1101
for tool in git python3 gcc c++; do
    command -v "$tool" >/dev/null || { echo "Missing $tool. See the build notes."; exit 1; }
done
python3 tests/cc1101_auto_search/run.py
if [ "${1:-}" = --test ]; then exit 0; fi
if [ ! -e .git ]; then
    echo "Use a Git checkout so Bruce can resolve the pinned submodules. See the build notes."
    exit 1
fi
git submodule update --init --recursive --depth 1 --jobs 4
venv="$PWD/.pio/auto-search-python"
if [ ! -x "$venv/bin/python" ]; then python3 -m venv "$venv"; fi
source "$venv/bin/activate"
python -m pip install --disable-pip-version-check 'platformio==6.2.0' requests esptool intelhex
pio run -e "$target"
python - <<'PY'
from pathlib import Path
import hashlib
build = Path(".pio/build/lilygo-t-embed-cc1101")
image = Path("Bruce-lilygo-t-embed-cc1101.bin")
data = image.read_bytes()
for offset, name in [(0, "bootloader"), (0x8000, "partitions"), (0x10000, "firmware")]:
    part = (build / (name + ".bin")).read_bytes()
    if not part or part != data[offset:offset+len(part)]:
        raise SystemExit("Merged image mismatch for " + name)
if len(data) > 0x480000 or b"Auto Search" not in data:
    raise SystemExit("Image exceeds the factory partition or is missing Auto Search")
print("Full image", image.resolve())
print("SHA256", hashlib.sha256(data).hexdigest())
PY
