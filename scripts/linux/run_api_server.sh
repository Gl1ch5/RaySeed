#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
BIN="$ROOT_DIR/engine/bin/RaySeed"
if [[ ! -x "$BIN" ]]; then
    echo "[RaySeed] Binary not found at $BIN — run scripts/linux/build.sh first." >&2
    exit 1
fi
cd "$ROOT_DIR"
exec "$BIN" --headless --sw --frames 0 --paused "$@"
