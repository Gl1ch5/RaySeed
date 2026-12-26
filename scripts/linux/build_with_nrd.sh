#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
"$ROOT_DIR/engine/tools/setup_nrd.sh"
exec "$ROOT_DIR/build.sh" --with-nrd "$@"
