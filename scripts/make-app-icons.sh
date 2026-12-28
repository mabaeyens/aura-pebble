#!/usr/bin/env bash
# Regenerate the Aura Essential icons (LECO "A" over the Aura sky gradient).
# The drawing lives in aura-essential/tools/make_icons.py. Requires uv.
set -euo pipefail
cd "$(git rev-parse --show-toplevel)/aura-essential"
uv run --with pillow tools/make_icons.py
