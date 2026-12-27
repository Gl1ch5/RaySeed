#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// RaySeed Low-Spec Hybrid — Hardware Rasterized G-Buffer Fragment Shader (7 MRTs)
// Outputs identical G-Buffer layout to gbuffer.comp + baked Lightmap UV2 & object ID
// so hybrid_shade.comp reads per-texel Path-Traced GI & per-object PT Reflections in O(1)!
layout(location = 0) in vec3 vWorldPos;
layout(location = 1) in vec3 vWorldNormal;
layout(location = 2) flat in int vMatId;
layout(location = 3) flat in int vObjId;
layout(location = 4) in vec3 vLmUvFlag;

layout(location = 0) out vec4 outAlbedoMetal;   // gAlbedoMetal   (R16G16B16A16_SFLOAT)
layout(location = 1) out vec4 outNormalRough;   // gNormalRough   (R16G16B16A16_SFLOAT)
layout(location = 2) out vec4 outWorldPosDepth; // gWorldPosDepth (R32G32B32A32_SFLOAT)
layout(location = 3) out vec4 outEmissiveCoat;  // gEmissiveCoat  (R16G16B16A16_SFLOAT)
layout(location = 4) out float outDepth;        // gDepth         (R32_SFLOAT)
layout(location = 5) out vec2 outMotionVec;     // gMotionVec     (R16G16_SFLOAT)
layout(location = 6) out vec4 outLightmapUv;    // gLightmapUv    (R16G16B16A16_SFLOAT: xy=lmUV, z=hasLm, w=objId)

vec2 computeUnjitteredMotionVec(vec3 worldPos, int objId) {
    vec4 currClip = ubo.currViewProj * vec4(worldPos, 1.0);
    vec3 prevWorldPos = worldPos;
    if (objId >= 0) {
        prevWorldPos = (objPrevFromCurr[objId] * vec4(worldPos, 1.0)).xyz;
    }
    vec4 prevClip = ubo.prevViewProj * vec4(prevWorldPos, 1.0);
    if (currClip.w <= 0.001 || prevClip.w <= 0.001) return vec2(0.0);
    vec2 currNdc = currClip.xy / currClip.w;
    vec2 prevNdc = prevClip.xy / prevClip.w;
    vec2 currUv = vec2(currNdc.x * 0.5 + 0.5, 0.5 - currNdc.y * 0.5);
    vec2 prevUv = vec2(prevNdc.x * 0.5 + 0.5, 0.5 - prevNdc.y * 0.5);
    return prevUv - currUv;
}

float nonLinearDepth(float linearZ) {
    const float zN = 0.1;
    const float zF = 600.0;
    return clamp((zF * (linearZ - zN)) / max(linearZ * (zF - zN), 1e-4), 0.0, 1.0);
}

void main() {
    vec3 p = vWorldPos;
    vec3 toCam = ubo.camPos_fov.xyz - p;
    float rayDist = length(toCam);
    vec3 V = (rayDist > 1e-5) ? (toCam / rayDist) : vec3(0.0, 1.0, 0.0);

    vec3 n = normalize(vWorldNormal);
    if (dot(n, V) < 0.0) n = -n;

    vec3 albedo;
    float rough = 0.78;
    float metallic = 0.0;
    float clearcoat = 0.0;
    vec3 emissive = vec3(0.0);

    if (vMatId == -2) {
        evalInfiniteGround(p, n, rayDist, albedo, rough, metallic);
    } else {
        GpuMaterial hitMat = materials[safeMatId(vMatId)];
        albedo = hitMat.albedo_metallic.rgb;
        metallic = clamp(hitMat.albedo_metallic.w, 0.0, 1.0);
        rough = clamp(hitMat.pbr_params.x, 0.02, 0.98);
        clearcoat = clamp(hitMat.pbr_params.y, 0.0, 1.0);
        int detailId = int(hitMat.pbr_params.w + 0.5);
        if (detailId > 0) {
            evaluateMaterialDetailEx(detailId, p, n, rayDist, albedo, rough, metallic);
        }
        emissive = hitMat.emissive_strength.rgb * hitMat.emissive_strength.w;
    }

    float coatEnc = (clearcoat > 0.02) ? (2.0 + clearcoat) : 0.0;
    float viewZ = max(dot(p - ubo.camPos_fov.xyz, ubo.camForward_frame.xyz), 0.1);

    outAlbedoMetal   = vec4(albedo, metallic);
    outNormalRough   = vec4(n, rough);
    outWorldPosDepth = vec4(p, rayDist);
    outEmissiveCoat  = vec4(emissive, coatEnc);
    outDepth         = nonLinearDepth(viewZ);
    outMotionVec     = computeUnjitteredMotionVec(p, vObjId);
    outLightmapUv    = vec4(vLmUvFlag.x, vLmUvFlag.y, vLmUvFlag.z, float(vObjId));
}
