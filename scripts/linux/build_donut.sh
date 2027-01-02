#!/usr/bin/env bash
set -euo pipefail

# Fast incremental cached build for RaySeedDonut (Linux + Ninja + ccache)
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SDK_DIR="${RAYSEED_SDK_CACHE_DIR:-$HOME/.cache/rayseed-sdks}"
BUILD_DIR="${RAYSEED_BUILD_DIR:-$ROOT_DIR/build-donut}"
JOBS="${JOBS:-$(nproc)}"

export RAYSEED_NO_TELEMETRY=1

if [ ! -d "$SDK_DIR/Donut" ] || [ ! -d "$SDK_DIR/RTXGI-DDGI" ] || [ ! -f "$SDK_DIR/_NRD_SDK/Include/NRD.h" ]; then
  "$ROOT_DIR/scripts/linux/setup_donut_sdks.sh"
fi

DXC_BIN="${DXC_PATH:-$SDK_DIR/dxc/bin/dxc}"
[ -x "$DXC_BIN" ] || DXC_BIN="$(command -v dxc || true)"

cmake -S "$ROOT_DIR/engine/donut_core" -B "$BUILD_DIR" -G Ninja \
  -DCMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE:-Release}" \
  -DRAYSEED_SDK_CACHE_DIR="$SDK_DIR" \
  -DDXC_PATH="$DXC_BIN" \
  -DRAYSEED_WITH_STREAMLINE="${RAYSEED_WITH_STREAMLINE:-OFF}"

cmake --build "$BUILD_DIR" -j "$JOBS"
echo "[RaySeed Donut] Built: $BUILD_DIR/RaySeedDonut"
