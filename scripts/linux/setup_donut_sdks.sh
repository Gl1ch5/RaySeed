#!/usr/bin/env bash
set -euo pipefail

# One-time cached installer for RaySeed Donut/NVRHI + RTXGI-DDGI + NRD/NRI + DXC (Linux)
# All SDKs live in ${RAYSEED_SDK_CACHE_DIR:-$HOME/.cache/rayseed-sdks} so rebuilds are instant.

SDK_DIR="${RAYSEED_SDK_CACHE_DIR:-$HOME/.cache/rayseed-sdks}"
mkdir -p "$SDK_DIR"

JOBS="${JOBS:-$(nproc)}"
CCACHE_ARGS=()
if command -v ccache >/dev/null 2>&1; then
  CCACHE_ARGS=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi

clone_or_keep() {
  local url="$1"
  local dest="$2"
  local ref="${3:-}"
  if [ -d "$dest/.git" ]; then
    echo "[Cache HIT] $dest"
    return 0
  fi
  echo "[Clone] $url -> $dest"
  if [ -n "$ref" ]; then
    git clone --depth 1 --recurse-submodules --shallow-submodules --branch "$ref" "$url" "$dest"
  else
    git clone --depth 1 --recurse-submodules --shallow-submodules "$url" "$dest"
  fi
}

# 1. DXC (Linux SPIR-V enabled)
if [ ! -x "$SDK_DIR/dxc/bin/dxc" ] && ! command -v dxc >/dev/null 2>&1; then
  echo "[Install] DirectXShaderCompiler (DXC Linux)"
  DXC_URL="$(curl -sL https://api.github.com/repos/microsoft/DirectXShaderCompiler/releases/latest \
    | python3 -c 'import sys,json; r=json.load(sys.stdin); print(next(a["browser_download_url"] for a in r["assets"] if "linux_dxc" in a["name"] and a["name"].endswith(".tar.gz")))')"
  mkdir -p "$SDK_DIR/dxc"
  curl -sL "$DXC_URL" | tar -xz -C "$SDK_DIR/dxc" --strip-components=1
else
  echo "[Cache HIT] DXC"
fi
DXC_BIN="${DXC_PATH:-$SDK_DIR/dxc/bin/dxc}"
if [ ! -x "$DXC_BIN" ]; then
  DXC_BIN="$(command -v dxc)"
fi

# 2. NVIDIA-RTX/Donut (brings NVRHI as submodule)
clone_or_keep "https://github.com/NVIDIA-RTX/Donut.git" "$SDK_DIR/Donut"

# 3. NVIDIAGameWorks/RTXGI-DDGI (official Vulkan compute library)
clone_or_keep "https://github.com/NVIDIAGameWorks/RTXGI-DDGI.git" "$SDK_DIR/RTXGI-DDGI"

# 4. NVIDIA-RTX/NRD + NRI (built once into _NRD_SDK & _NRI_SDK with embedded SPIR-V)
if [ ! -f "$SDK_DIR/_NRD_SDK/Include/NRD.h" ] || [ ! -f "$SDK_DIR/_NRD_SDK/Lib/Release/libNRD.so" ]; then
  clone_or_keep "https://github.com/NVIDIA-RTX/NRD.git" "$SDK_DIR/NRD"
  echo "[Build] NRD + NRI (NRD_EMBEDS_SPIRV_SHADERS=ON, NRD_NRI=ON)"
  cmake -S "$SDK_DIR/NRD" -B "$SDK_DIR/NRD/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DNRD_NRI=ON \
    -DNRD_EMBEDS_SPIRV_SHADERS=ON \
    -DNRD_EMBEDS_DXBC_SHADERS=OFF \
    -DNRD_EMBEDS_DXIL_SHADERS=OFF \
    -DSHADERMAKE_DXC_VK_PATH="$DXC_BIN" \
    "${CCACHE_ARGS[@]}"
  cmake --build "$SDK_DIR/NRD/build" -j "$JOBS"
  (cd "$SDK_DIR/NRD" && bash Scripts/Linux/3-PrepareSDK.sh || true)
  if [ -d "$SDK_DIR/NRD/_NRD_SDK" ]; then
    rm -rf "$SDK_DIR/_NRD_SDK" "$SDK_DIR/_NRI_SDK"
    cp -a "$SDK_DIR/NRD/_NRD_SDK" "$SDK_DIR/_NRD_SDK"
    [ -d "$SDK_DIR/NRD/_NRI_SDK" ] && cp -a "$SDK_DIR/NRD/_NRI_SDK" "$SDK_DIR/_NRI_SDK"
  fi
else
  echo "[Cache HIT] _NRD_SDK / _NRI_SDK"
fi

echo "[Done] All RaySeed Donut SDKs cached at: $SDK_DIR"
