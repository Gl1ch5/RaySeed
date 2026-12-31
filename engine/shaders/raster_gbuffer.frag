#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// RaySeed Hybrid RTX — Hardware Raster G-Buffer Fragment Shader
// Full parity with gbuffer.comp: 64-slot bindless textures, detail materials, infinite ground, unjittered motion vectors.

layout(binding = 58) uniform sampler2D uBindlessTextures[64];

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

vec2 triplanarUv(vec3 p, vec3 n) {
    vec3 an = abs(n);
    if (an.y >= an.x && an.y >= an.z) return p.xz * 0.5;
    if (an.x >= an.z) return p.zy * 0.5;
    return p.xy * 0.5;
}

vec3 sampleBindlessTex(int idx, vec2 uv) {
    switch (clamp(idx, 0, 63)) {
        case 0:  return texture(uBindlessTextures[0],  uv).rgb; case 1:  return texture(uBindlessTextures[1],  uv).rgb;
        case 2:  return texture(uBindlessTextures[2],  uv).rgb; case 3:  return texture(uBindlessTextures[3],  uv).rgb;
        case 4:  return texture(uBindlessTextures[4],  uv).rgb; case 5:  return texture(uBindlessTextures[5],  uv).rgb;
        case 6:  return texture(uBindlessTextures[6],  uv).rgb; case 7:  return texture(uBindlessTextures[7],  uv).rgb;
        case 8:  return texture(uBindlessTextures[8],  uv).rgb; case 9:  return texture(uBindlessTextures[9],  uv).rgb;
        case 10: return texture(uBindlessTextures[10], uv).rgb; case 11: return texture(uBindlessTextures[11], uv).rgb;
        case 12: return texture(uBindlessTextures[12], uv).rgb; case 13: return texture(uBindlessTextures[13], uv).rgb;
        case 14: return texture(uBindlessTextures[14], uv).rgb; case 15: return texture(uBindlessTextures[15], uv).rgb;
        case 16: return texture(uBindlessTextures[16], uv).rgb; case 17: return texture(uBindlessTextures[17], uv).rgb;
        case 18: return texture(uBindlessTextures[18], uv).rgb; case 19: return texture(uBindlessTextures[19], uv).rgb;
        case 20: return texture(uBindlessTextures[20], uv).rgb; case 21: return texture(uBindlessTextures[21], uv).rgb;
        case 22: return texture(uBindlessTextures[22], uv).rgb; case 23: return texture(uBindlessTextures[23], uv).rgb;
        case 24: return texture(uBindlessTextures[24], uv).rgb; case 25: return texture(uBindlessTextures[25], uv).rgb;
        case 26: return texture(uBindlessTextures[26], uv).rgb; case 27: return texture(uBindlessTextures[27], uv).rgb;
        case 28: return texture(uBindlessTextures[28], uv).rgb; case 29: return texture(uBindlessTextures[29], uv).rgb;
        case 30: return texture(uBindlessTextures[30], uv).rgb; case 31: return texture(uBindlessTextures[31], uv).rgb;
        case 32: return texture(uBindlessTextures[32], uv).rgb; case 33: return texture(uBindlessTextures[33], uv).rgb;
        case 34: return texture(uBindlessTextures[34], uv).rgb; case 35: return texture(uBindlessTextures[35], uv).rgb;
        case 36: return texture(uBindlessTextures[36], uv).rgb; case 37: return texture(uBindlessTextures[37], uv).rgb;
        case 38: return texture(uBindlessTextures[38], uv).rgb; case 39: return texture(uBindlessTextures[39], uv).rgb;
        case 40: return texture(uBindlessTextures[40], uv).rgb; case 41: return texture(uBindlessTextures[41], uv).rgb;
        case 42: return texture(uBindlessTextures[42], uv).rgb; case 43: return texture(uBindlessTextures[43], uv).rgb;
        case 44: return texture(uBindlessTextures[44], uv).rgb; case 45: return texture(uBindlessTextures[45], uv).rgb;
        case 46: return texture(uBindlessTextures[46], uv).rgb; case 47: return texture(uBindlessTextures[47], uv).rgb;
        case 48: return texture(uBindlessTextures[48], uv).rgb; case 49: return texture(uBindlessTextures[49], uv).rgb;
        case 50: return texture(uBindlessTextures[50], uv).rgb; case 51: return texture(uBindlessTextures[51], uv).rgb;
        case 52: return texture(uBindlessTextures[52], uv).rgb; case 53: return texture(uBindlessTextures[53], uv).rgb;
        case 54: return texture(uBindlessTextures[54], uv).rgb; case 55: return texture(uBindlessTextures[55], uv).rgb;
        case 56: return texture(uBindlessTextures[56], uv).rgb; case 57: return texture(uBindlessTextures[57], uv).rgb;
        case 58: return texture(uBindlessTextures[58], uv).rgb; case 59: return texture(uBindlessTextures[59], uv).rgb;
        case 60: return texture(uBindlessTextures[60], uv).rgb; case 61: return texture(uBindlessTextures[61], uv).rgb;
        case 62: return texture(uBindlessTextures[62], uv).rgb; default: return texture(uBindlessTextures[63], uv).rgb;
    }
}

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
        // Skip transparent architectural glass in opaque raster pass so skylights/windows stay clear
        if (hitMat.pbr_params.z > 0.5) discard;
        albedo = hitMat.albedo_metallic.rgb;
        metallic = clamp(hitMat.albedo_metallic.w, 0.0, 1.0);
        rough = clamp(hitMat.pbr_params.x, 0.02, 0.98);
        clearcoat = clamp(hitMat.pbr_params.y, 0.0, 1.0);
        int packedDetail = int(hitMat.pbr_params.w + 0.5);
        int detailId = packedDetail & 255;
        int texIdx = (packedDetail >> 8) - 1;
        if (texIdx >= 0) albedo *= sampleBindlessTex(texIdx, triplanarUv(p, n));
        if (detailId > 0) {
            evaluateMaterialDetailEx(detailId, p, n, hitT, albedo, rough, metallic);
        }
        emissive = hitMat.emissive_strength.rgb * hitMat.emissive_strength.w;
    }

    float coatEncoded = (clearcoat > 0.01) ? (2.0 + clearcoat) : 0.0;
    outAlbedoMetal   = vec4(albedo, metallic);
    outNormalRough   = vec4(n, rough);
    outWorldPosDepth = vec4(p, hitT);
    outEmissiveCoat  = vec4(emissive, coatEncoded);
    outMotionVec     = computeUnjitteredMotionVec(p, vObjId);
}
