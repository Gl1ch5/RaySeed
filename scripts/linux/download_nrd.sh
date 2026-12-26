#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
if [[ "${1:-}" == "--help" || "${1:-}" == "-h" ]]; then
    echo "Usage: download_nrd.sh"
    echo "Downloads and builds NVIDIA NRD 4.18.1 SDK on Linux (delegates to engine/tools/setup_nrd.sh)."
    exit 0
fi
exec "$ROOT_DIR/engine/tools/setup_nrd.sh" "$@"
