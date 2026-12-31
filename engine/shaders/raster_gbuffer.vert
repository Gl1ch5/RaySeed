#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// RaySeed Hybrid RTX — Hardware Raster G-Buffer Vertex Shader
// Matches gbuffer.comp exact camera projection & subpixel TAA/DLSS jitter.

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in int  inObjId;
layout(location = 4) in int  inMatId;

layout(location = 0) out vec3 vWorldPos;
layout(location = 1) out vec3 vWorldNormal;
layout(location = 2) out vec2 vUv;
layout(location = 3) flat out int vObjId;
layout(location = 4) flat out int vMatId;

void main() {
    vWorldPos    = inPos;
    vWorldNormal = inNormal;
    vUv          = inUv;
    vObjId       = inObjId;
    vMatId       = inMatId;

    vec4 clip = ubo.currViewProj * vec4(inPos, 1.0);
    // projMatrix produces +Y up; Vulkan viewport expects -Y up
    clip.y = -clip.y;
    // Match gbuffer.comp ray jitter: ray +jitter px shifts projected geometry by -jitter px
    vec2 jNdc = (ubo.jitterParams.xy * 2.0) / max(ubo.renderParams.xy, vec2(1.0));
    clip.x -= jNdc.x * clip.w;
    clip.y -= jNdc.y * clip.w;
    gl_Position = clip;
}
