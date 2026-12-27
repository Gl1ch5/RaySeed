#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// RaySeed Hybrid RTX — Hardware Raster G-Buffer Fragment Shader
// Outputs exact AOV parity with gbuffer.comp: albedo, normals, roughness/metallic/emissive, worldPos/dist, motion vectors.

layout(location = 0) in vec3 vWorldPos;
layout(location = 1) in vec3 vWorldNormal;
layout(location = 2) in vec2 vUv;
layout(location = 3) flat in int vObjId;
layout(location = 4) flat in int vMatId;

layout(location = 0) out vec4 outAlbedoMetal;
layout(location = 1) out vec4 outNormalRough;
layout(location = 2) out vec4 outWorldPosDepth;
layout(location = 3) out vec4 outEmissiveCoat;
layout(location = 4) out vec2 outMotionVec;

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

void main() {
    vec3 p = vWorldPos;
    vec3 toHit = p - ubo.camPos_fov.xyz;
    float hitT = length(toHit);
    vec3 rd = toHit / max(hitT, 1e-5);

    vec3 n = normalize(vWorldNormal);
    if (dot(n, rd) > 0.0) n = -n;

    vec3 albedo;
    float rough;
    float metallic;
    float clearcoat = 0.0;
    vec3 emissive = vec3(0.0);

    if (vMatId == -2) {
        evalInfiniteGround(p, n, hitT, albedo, rough, metallic);
    } else {
        GpuMaterial hitMat = materials[safeMatId(vMatId)];
        albedo = hitMat.albedo_metallic.rgb;
        metallic = clamp(hitMat.albedo_metallic.w, 0.0, 1.0);
        rough = clamp(hitMat.pbr_params.x, 0.02, 0.98);
        clearcoat = clamp(hitMat.pbr_params.y, 0.0, 1.0);
        int detailId = int(hitMat.pbr_params.w + 0.5);
        if (detailId > 0) {
            evaluateMaterialDetailEx(detailId, p, n, hitT, albedo, rough, metallic);
        }
        emissive = hitMat.emissive_strength.rgb * hitMat.emissive_strength.w;
    }

    float coatEnc = (clearcoat > 0.02) ? (2.0 + clearcoat) : 0.0;
    vec2 mv = computeUnjitteredMotionVec(p, vObjId);

    outAlbedoMetal   = vec4(albedo, metallic);
    outNormalRough   = vec4(n, rough);
    outWorldPosDepth = vec4(p, hitT);
    outEmissiveCoat  = vec4(emissive, coatEnc);
    outMotionVec     = mv;
}
