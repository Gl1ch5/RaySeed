#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OIDN_VER="2.5.1"
OIDN_DIR="$ROOT_DIR/engine/external/oidn"
OIDN_URL="https://github.com/RenderKit/oidn/releases/download/v${OIDN_VER}/oidn-${OIDN_VER}.x86_64.linux.tar.gz"

if [ -f "$OIDN_DIR/lib/libOpenImageDenoise.so" ] && [ -f "$OIDN_DIR/include/OpenImageDenoise/oidn.h" ]; then
    echo "[RaySeed OIDN] Already installed at $OIDN_DIR"
    exit 0
fi

echo "[RaySeed OIDN] Downloading Intel OpenImageDenoise v${OIDN_VER} (Linux x86_64)..."
mkdir -p "$OIDN_DIR"
curl -fSL "$OIDN_URL" | tar -xz -C "$OIDN_DIR" --strip-components=1
echo "[RaySeed OIDN] Installed to $OIDN_DIR"
