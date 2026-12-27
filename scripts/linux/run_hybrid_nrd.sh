#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
cd "$ROOT_DIR"
exec "$ROOT_DIR/engine/bin/RaySeed" --headless --sw --pipeline hybrid --hybrid-gi psycho --hybrid-reflections on --hybrid-shadows on --hybrid-rtao on --reconstruct nrd_reblur "$@"
