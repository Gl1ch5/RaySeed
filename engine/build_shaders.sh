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
NRD_HLSLI_DIR=""
if [ -f "$SCRIPT_DIR/external/nrd/Shaders/NRD.hlsli" ]; then
    NRD_HLSLI_DIR="external/nrd/Shaders"
elif [ -f "$SCRIPT_DIR/external/nrd/Shaders/Include/NRD.hlsli" ]; then
    NRD_HLSLI_DIR="external/nrd/Shaders/Include"
fi
NRD_CFG_DIR=""
for cand in     "external/nrd/Shaders"     "external/nrd/build/Shaders"     "external/nrd/build"     "external/nrd/Shaders/Include"; do
    if [ -f "$SCRIPT_DIR/$cand/NRDConfig.hlsli" ]; then
        NRD_CFG_DIR="$cand"
        break
    fi
done
if [ -n "$NRD_HLSLI_DIR" ] && [ -n "$NRD_CFG_DIR" ]; then
    NRD_FLAGS+=("-DRAYSEED_USE_NRD_HLSLI" "-I$NRD_HLSLI_DIR")
    if [ "$NRD_CFG_DIR" != "$NRD_HLSLI_DIR" ]; then
        NRD_FLAGS+=("-I$NRD_CFG_DIR")
    fi
    echo "[RaySeed] NRD_GLSL: ENABLED (NRD.hlsli=$NRD_HLSLI_DIR, NRDConfig.hlsli=$NRD_CFG_DIR)"
else
    echo "[RaySeed] NRD_GLSL: DISABLED (using built-in GLSL fallback; build NRD SDK to enable official NRD.hlsli)"
fi

mkdir -p "$SCRIPT_DIR/shaders/rt"
SHADERS=(
    gbuffer.comp
    pathtrace.comp
    pt_denoise.comp
    nrd_composite.comp
    taa.comp
    auto_exposure.comp
    postprocess.comp
    latewarp.comp
    hybrid_gbuf_resolve.comp
    hybrid_ddgi_trace.comp
    hybrid_ddgi_update.comp
    hybrid_ddgi_border.comp
    hybrid_shadows.comp
    hybrid_rt_lighting.comp
    hybrid_denoise.comp
    hybrid_composite.comp
)
RASTER_SHADERS=(
    hybrid_gbuffer.vert
    hybrid_gbuffer.frag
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
for rs in "${RASTER_SHADERS[@]}"; do
    "$GLSL" -V --target-env vulkan1.2 -Ishaders -Ibuild/hooks "shaders/$rs" -o "shaders/$rs.spv"
    if [ -n "$SPIRV_VAL" ]; then
        "$SPIRV_VAL" --target-env vulkan1.2 "shaders/$rs.spv"
    fi
done

if [ -n "$SPIRV_VAL" ]; then
    echo "[RaySeed] All shaders compiled and validated with spirv-val."
else
    echo "[RaySeed] All shaders compiled OK (spirv-val not installed, validation skipped)."
fi
