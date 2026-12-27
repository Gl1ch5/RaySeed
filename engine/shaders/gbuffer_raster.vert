#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// RaySeed Low-Spec Hybrid — Hardware Rasterized G-Buffer Vertex Shader
// Eliminates primary SW-BVH ray traversal on weak GPUs (Intel HD/UHD, Vega iGPU, GT 710/1030).
layout(location = 0) in vec4 inPosMat; // xyz = worldPos, w = matId (-2 = infinite ground)
layout(location = 1) in vec4 inNrmObj; // xyz = worldNormal, w = objId
layout(location = 2) in vec4 inUvFlags; // xy = baked lightmap UV2, z = hasLightmap (0/1)

layout(location = 0) out vec3 vWorldPos;
layout(location = 1) out vec3 vWorldNormal;
layout(location = 2) flat out int vMatId;
layout(location = 3) flat out int vObjId;
layout(location = 4) out vec3 vLmUvFlag;

void main() {
    vec3 wp = inPosMat.xyz;
    vec4 clip = ubo.currViewProj * vec4(wp, 1.0);
    // Flip Y from OpenGL-style currViewProj (+Y up) to Vulkan framebuffer (+Y down)
    clip.y = -clip.y;
    // Match gbuffer.comp Halton subpixel jitter for exact TAA alignment
    vec2 dims = max(ubo.renderParams.xy, vec2(1.0));
    vec2 jitterNdc = (-2.0 * ubo.jitterParams.xy) / dims;
    clip.xy += jitterNdc * clip.w;

    gl_Position = clip;
    vWorldPos = wp;
    vWorldNormal = inNrmObj.xyz;
    vMatId = int(round(inPosMat.w));
    vObjId = int(round(inNrmObj.w));
    vLmUvFlag = inUvFlags.xyz;
}
