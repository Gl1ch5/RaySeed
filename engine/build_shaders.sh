#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$SCRIPT_DIR"

GLSL=""
if command -v glslangValidator >/dev/null 2>&1; then
    GLSL="$(command -v glslangValidator)"
elif command -v glslang >/dev/null 2>&1; then
    GLSL="$(command -v glslang)"
else
    echo "[RaySeed] ERROR: Neither glslangValidator nor glslang found in PATH." >&2
    echo "[RaySeed] Install glslang-tools (Debian/Ubuntu: sudo apt install glslang-tools spirv-tools)." >&2
    exit 1
fi

SPIRV_VAL=""
if command -v spirv-val >/dev/null 2>&1; then
    SPIRV_VAL="$(command -v spirv-val)"
fi

if command -v python3 >/dev/null 2>&1; then
    python3 "$SCRIPT_DIR/tools/scan_addons.py" --root "$ROOT_DIR" --glslang "$GLSL" ${SPIRV_VAL:+--spirv-val "$SPIRV_VAL"}
else
    mkdir -p "$SCRIPT_DIR/build/hooks"
    [ -f "$SCRIPT_DIR/build/hooks/hook_post.glsl" ] || printf "// No postprocess addon hooks\n" > "$SCRIPT_DIR/build/hooks/hook_post.glsl"
    [ -f "$SCRIPT_DIR/build/hooks/hook_sky.glsl" ]  || printf "// No sky addon hooks\n" > "$SCRIPT_DIR/build/hooks/hook_sky.glsl"
fi

NRD_FLAGS=()
if [ -f "$SCRIPT_DIR/external/nrd/Shaders/Include/NRD.hlsli" ]; then
    NRD_FLAGS+=("-DRAYSEED_USE_NRD_HLSLI" "-Iexternal/nrd/Shaders/Include")
    echo "[RaySeed] NRD.hlsli detected — compiling shaders with NRD_GLSL packing."
fi

mkdir -p "$SCRIPT_DIR/shaders/rt"
SHADERS=(
    gbuffer.comp
    pathtrace.comp
    pt_denoise.comp
    nrd_composite.comp
    auto_exposure.comp
    postprocess.comp
)

echo "[RaySeed] Compiling SW-BVH + HW-RT Vulkan 1.2 SPIR-V shaders ($GLSL)..."
for s in "${SHADERS[@]}"; do
    "$GLSL" -V --target-env vulkan1.2 -Ishaders -Ibuild/hooks "${NRD_FLAGS[@]}" "shaders/$s" -o "shaders/$s.spv"
    "$GLSL" -V --target-env vulkan1.2 -DAETHER_USE_HW_RT -Ishaders -Ibuild/hooks "${NRD_FLAGS[@]}" "shaders/$s" -o "shaders/rt/$s.spv"
    if [ -n "$SPIRV_VAL" ]; then
        "$SPIRV_VAL" --target-env vulkan1.2 "shaders/$s.spv"
        "$SPIRV_VAL" --target-env vulkan1.2 "shaders/rt/$s.spv"
    fi
done

if [ -n "$SPIRV_VAL" ]; then
    echo "[RaySeed] All shaders compiled and validated with spirv-val."
else
    echo "[RaySeed] All shaders compiled OK (spirv-val not installed, validation skipped)."
fi
