#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
BIN="$ROOT_DIR/engine/bin/RaySeed"
if [[ ! -x "$BIN" ]]; then
    echo "[RaySeed] Binary not found at $BIN — run scripts/linux/build.sh first." >&2
    exit 1
fi
OUT="${1:-$ROOT_DIR/headless_shot.bmp}"
shift || true
cd "$ROOT_DIR"
exec "$BIN" --headless --sw --width 320 --height 180 --frames 3 --out "$OUT" "$@"
