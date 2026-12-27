#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// RaySeed Hybrid RTX — Hardware Raster G-Buffer Vertex Shader
// 100% mathematical parity with gbuffer.comp camera basis, Halton jitter, and Vulkan NDC [0, 1] depth.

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
    vec3 worldPos;
    vec3 worldN;
    int matId = inMatId;

    if (inObjId == -2) {
        // Infinite analytical ground plane centered on camera XZ
        worldPos = vec3(ubo.camPos_fov.x + inPos.x * 580.0, 0.0, ubo.camPos_fov.z + inPos.z * 580.0);
        worldN = vec3(0.0, 1.0, 0.0);
        matId = -2;
    } else {
        GpuObject o = objects[inObjId];
        int pType = int(o.pos_type.w + 0.5);
        vec3 scale;
        if (pType == 1) {
            scale = vec3(o.size_param.x);
        } else if (pType == 2) {
            scale = vec3(o.size_param.x, o.size_param.y, o.size_param.x);
        } else {
            scale = o.size_param.xyz;
        }
        mat3 rot = eulerToMat3(o.rot_matId.xyz);
        worldPos = o.pos_type.xyz + rot * (inPos * scale);
        vec3 safeScale = max(abs(scale), vec3(1e-5));
        worldN = normalize(rot * (inNormal / safeScale));
        int instMat = int(floor(o.rot_matId.w + 0.5));
        if (instMat >= 0) {
            matId = instMat;
        }
    }

    vWorldPos = worldPos;
    vWorldNormal = worldN;
    vUv = inUv;
    vObjId = inObjId;
    vMatId = matId;

    // Project using exact gbuffer.comp camera basis + Halton(2,3) jitter + Vulkan NDC [0, 1]
    vec3 rel = worldPos - ubo.camPos_fov.xyz;
    float vx = dot(rel, ubo.camRight_aspect.xyz);
    float vy = dot(rel, ubo.camUp_time.xyz);
    float vz = dot(rel, ubo.camForward_frame.xyz);

    float tanHalfFov = ubo.camPos_fov.w;
    float aspect = ubo.camRight_aspect.w;
    vec2 dims = max(ubo.renderParams.xy, vec2(1.0));
    vec2 jitter = ubo.jitterParams.xy;

    float cx = vx / (aspect * tanHalfFov) - (2.0 * jitter.x / dims.x) * vz;
    float cy = -vy / tanHalfFov - (2.0 * jitter.y / dims.y) * vz;

    const float zN = 0.1;
    const float zF = 600.0;
    float cz = (zF * (vz - zN)) / (zF - zN);

    gl_Position = vec4(cx, cy, cz, vz);
}
