#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
NRD_DIR="$ROOT_DIR/engine/external/nrd"
NRD_SRC_DIR="$ROOT_DIR/engine/external/nrd_src"

echo "[RaySeed NRD] Setting up NVIDIA Real-Time Denoisers (NRD) for Linux..."

if ! command -v git >/dev/null 2>&1; then
    echo "[RaySeed NRD] ERROR: git not found in PATH." >&2
    exit 1
fi
if ! command -v cmake >/dev/null 2>&1; then
    echo "[RaySeed NRD] ERROR: cmake not found in PATH. Install cmake (3.20+)." >&2
    exit 1
fi
if ! command -v dxc >/dev/null 2>&1; then
    echo "[RaySeed NRD] ERROR: DirectX Shader Compiler (dxc) not found in PATH." >&2
    echo "[RaySeed NRD] NRD requires dxc to compile embedded SPIR-V shaders (-DNRD_EMBEDS_SPIRV_SHADERS=ON -DNRD_SUPPORTS_QUAD_INTRINSICS=OFF)." >&2
    echo "[RaySeed NRD] Install Vulkan SDK (includes dxc) or DirectXShaderCompiler, then re-run this script." >&2
    exit 1
fi

# Pinned to NVIDIA NRD 4.18.1 commit (latest tag on upstream is v4.18.0)
NRD_COMMIT="8f54396289a53da32c52e979c9d87ea596d25503"
mkdir -p "$ROOT_DIR/engine/external"
if [ ! -d "$NRD_SRC_DIR/.git" ]; then
    echo "[RaySeed NRD] Cloning https://github.com/NVIDIA-RTX/NRD (4.18.1 @ ${NRD_COMMIT:0:10}) -> $NRD_SRC_DIR ..."
    rm -rf "$NRD_SRC_DIR"
    mkdir -p "$NRD_SRC_DIR"
    git -C "$NRD_SRC_DIR" init -q
    git -C "$NRD_SRC_DIR" remote add origin https://github.com/NVIDIA-RTX/NRD.git
    git -C "$NRD_SRC_DIR" fetch --depth 1 origin "$NRD_COMMIT"
    git -C "$NRD_SRC_DIR" checkout -q FETCH_HEAD
    git -C "$NRD_SRC_DIR" submodule update --init --recursive --depth 1
else
    echo "[RaySeed NRD] Existing checkout found at $NRD_SRC_DIR"
fi

BUILD_DIR="$NRD_SRC_DIR/build"
cmake -S "$NRD_SRC_DIR" -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DNRD_EMBEDS_SPIRV_SHADERS=ON -DNRD_SUPPORTS_QUAD_INTRINSICS=OFF \
    -DNRD_EMBEDS_DXIL_SHADERS=OFF \
    -DNRD_EMBEDS_DXBC_SHADERS=OFF \
    -DNRD_STATIC_LIBRARY=OFF

JOBS="$(nproc 2>/dev/null || echo 4)"
cmake --build "$BUILD_DIR" --config Release -j "$JOBS"

mkdir -p "$NRD_DIR/_Bin"
LIB_SRC=""
for cand in "$NRD_SRC_DIR/_Bin/Release/libNRD.so" "$NRD_SRC_DIR/_Bin/libNRD.so" "$BUILD_DIR/libNRD.so"; do
    if [ -f "$cand" ]; then
        LIB_SRC="$cand"
        break
    fi
done
if [ -n "$LIB_SRC" ]; then
    cp -f "$LIB_SRC" "$NRD_DIR/_Bin/libNRD.so"
    echo "[RaySeed NRD] Installed $NRD_DIR/_Bin/libNRD.so"
else
    echo "[RaySeed NRD] ERROR: Built libNRD.so not found in $NRD_SRC_DIR" >&2
    exit 1
fi

echo "[RaySeed NRD] Build complete! Next steps:"
echo "  1. Recompile RaySeed shaders with NRD.hlsli: ./engine/build_shaders.sh"
echo "  2. Rebuild RaySeed with NRD linked:          ./build.sh --nrd"
