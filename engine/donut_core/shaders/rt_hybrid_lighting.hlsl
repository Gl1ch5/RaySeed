// RaySeed Hybrid RT Secondary Passes (0% Path Tracing, 0% custom denoiser)
// Strictly follows NVIDIA NRD 4.x front-end packing & sampling rules:
//   CS_RTShadows     -> IN_PENUMBRA (R16F)              -> NRD SIGMA_SHADOW
//   CS_RTAO          -> IN_DIFF_HITDIST (R16F)          -> NRD REBLUR_DIFFUSE_OCCLUSION
//   CS_RTReflections -> IN_SPEC_RADIANCE_HITDIST (RGBA) -> NRD REBLUR_SPECULAR

#define NRD_HLSL 1
#include "NRD.hlsli"
#include "ProbeCommon.hlsl"
#include "Irradiance.hlsl"

struct HybridCB {
    float3 cameraPos;
    float  aoRadius;
    float3 sunDir;
    float  sunAngularTan;
    float3 sunColor;
    float  sunIntensity;
    float3 skyColor;
    float  maxRayDistance;
    float  reflRoughnessCutoff;
    uint   frameIndex;
    uint2  viewportSize;
    float  giIntensity;
    float3 pad0;
};

struct GpuSurfaceMat {
    float4 albedoMetallic;
    float4 emissiveRoughness;
};

struct GpuTriVertex {
    float4 posU;
    float4 normV;
};

ConstantBuffer<HybridCB>                  gCB            : register(b0);
StructuredBuffer<DDGIVolumeDescGPUPacked> gVolumes       : register(t0);
RaytracingAccelerationStructure           gSceneTLAS     : register(t1);
Texture2D<float4>                         gAlbedoMetal   : register(t2);
Texture2D<float4>                         gNormalRough   : register(t3); // NRD_FrontEnd_PackNormalAndRoughness (RGB10A2)
Texture2D<float>                          gViewZ         : register(t4);
Texture2D<float4>                         gWorldPos      : register(t5);
Texture2DArray<float4>                    gProbeIrr      : register(t6);
Texture2DArray<float2>                    gProbeDist     : register(t7);
Texture2DArray<float4>                    gProbeData     : register(t8);
StructuredBuffer<GpuSurfaceMat>           gMaterials     : register(t9);
StructuredBuffer<GpuTriVertex>            gVertices      : register(t10);
StructuredBuffer<uint>                    gIndices       : register(t11);
SamplerState                              gLinearClamp   : register(s0);

RWTexture2D<float>                        gOutPenumbra   : register(u0);
RWTexture2D<float>                        gOutAoHitDist  : register(u1);
RWTexture2D<float4>                       gOutSpecRadHit : register(u2);

static const float kPi = 3.14159265359;

float IGN(float2 p, uint frame) {
    float2 pf = p + 5.588238 * float(frame & 255u);
    return frac(52.9829189 * frac(0.06711056 * pf.x + 0.00583715 * pf.y));
}

void BuildBasis(float3 N, out float3 T, out float3 B) {
    float s = (N.z >= 0.0) ? 1.0 : -1.0;
    float a = -1.0 / (s + N.z);
    float b = N.x * N.y * a;
    T = float3(1.0 + s * N.x * N.x * a, s * b, -s * N.x);
    B = float3(b, s + N.y * N.y * a, -N.y);
}

float3 SampleGGXVNDF(float3 N, float3 V, float roughness, float u1, float u2) {
    float a = max(roughness * roughness, 0.002);
    float3 T, B;
    BuildBasis(N, T, B);
    float3 Ve = float3(dot(V, T), dot(V, B), max(dot(V, N), 0.001));
    float3 Vh = normalize(float3(a * Ve.x, a * Ve.y, Ve.z));
    float lensq = dot(Vh.xy, Vh.xy);
    float3 T1 = lensq > 0.0 ? float3(-Vh.y, Vh.x, 0.0) * rsqrt(lensq) : float3(1.0, 0.0, 0.0);
    float3 T2 = cross(Vh, T1);
    float r = sqrt(saturate(u1));
    float phi = 2.0 * kPi * u2;
    float t1 = r * cos(phi);
    float t2 = r * sin(phi);
    float s = 0.5 * (1.0 + Vh.z);
    t2 = lerp(sqrt(max(0.0, 1.0 - t1 * t1)), t2, s);
    float3 Nh = t1 * T1 + t2 * T2 + sqrt(max(0.0, 1.0 - t1 * t1 - t2 * t2)) * Vh;
    float3 Ne = normalize(float3(a * Nh.x, a * Nh.y, max(0.0, Nh.z)));
    return normalize(T * Ne.x + B * Ne.y + N * Ne.z);
}

float3 SampleCosineHemisphere(float3 N, float u1, float u2) {
    float r = sqrt(saturate(u1));
    float phi = 2.0 * kPi * u2;
    float3 T, B;
    BuildBasis(N, T, B);
    return normalize(T * (r * cos(phi)) + B * (r * sin(phi)) + N * sqrt(max(0.0, 1.0 - u1)));
}

float TraceSunVisibility(float3 origin, float3 sunDir, float maxT) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = sunDir;
    ray.TMin = 0.01;
    ray.TMax = maxT;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> q;
    q.TraceRayInline(gSceneTLAS, RAY_FLAG_NONE, 0xFF, ray);
    q.Proceed();
    return (q.CommittedStatus() == COMMITTED_NOTHING) ? 1.0 : 0.0;
}

float3 InterpolateHitNormal(uint primIdx, float2 bary, float3x4 objToWorld, float3 fallbackDir) {
    uint i0 = gIndices[primIdx * 3 + 0];
    uint i1 = gIndices[primIdx * 3 + 1];
    uint i2 = gIndices[primIdx * 3 + 2];
    float3 n0 = gVertices[i0].normV.xyz;
    float3 n1 = gVertices[i1].normV.xyz;
    float3 n2 = gVertices[i2].normV.xyz;
    float3 nObj = n0 * (1.0 - bary.x - bary.y) + n1 * bary.x + n2 * bary.y;
    float3 nWorld = mul((float3x3)objToWorld, nObj);
    float len2 = dot(nWorld, nWorld);
    return (len2 > 1e-6) ? (nWorld * rsqrt(len2)) : normalize(-fallbackDir);
}

// 1. RT Soft Sun Shadows -> NRD SIGMA_SHADOW
[numthreads(8, 8, 1)]
void CS_RTShadows(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gCB.viewportSize.x || tid.y >= gCB.viewportSize.y) return;
    float viewZ = gViewZ[tid.xy];
    if (viewZ >= gCB.maxRayDistance || viewZ <= 0.0) {
        gOutPenumbra[tid.xy] = 65504.0;
        return;
    }

    float4 nrmRgh = NRD_FrontEnd_UnpackNormalAndRoughness(gNormalRough[tid.xy]);
    float3 N = normalize(nrmRgh.xyz);
    if (dot(N, gCB.sunDir) <= 0.001) {
        gOutPenumbra[tid.xy] = 0.0;
        return;
    }

    float u1 = IGN(float2(tid.xy), gCB.frameIndex);
    float u2 = IGN(float2(tid.xy) + float2(37.0, 17.0), gCB.frameIndex);
    float r = sqrt(u1) * gCB.sunAngularTan;
    float phi = 2.0 * kPi * u2;
    float3 T, B;
    BuildBasis(gCB.sunDir, T, B);
    float3 dir = normalize(gCB.sunDir + T * (r * cos(phi)) + B * (r * sin(phi)));

    RayDesc ray;
    ray.Origin = gWorldPos[tid.xy].xyz + N * 0.02;
    ray.Direction = dir;
    ray.TMin = 0.01;
    ray.TMax = gCB.maxRayDistance;

    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> q;
    q.TraceRayInline(gSceneTLAS, RAY_FLAG_NONE, 0xFF, ray);
    q.Proceed();

    float hitDist = (q.CommittedStatus() == COMMITTED_NOTHING) ? NRD_FP16_MAX : q.CommittedRayT();
    gOutPenumbra[tid.xy] = SIGMA_FrontEnd_PackPenumbra(hitDist, gCB.sunAngularTan);
}

// 2. Short-range RT Ambient Occlusion -> NRD REBLUR_DIFFUSE_OCCLUSION
[numthreads(8, 8, 1)]
void CS_RTAO(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gCB.viewportSize.x || tid.y >= gCB.viewportSize.y) return;
    float viewZ = gViewZ[tid.xy];
    if (viewZ >= gCB.maxRayDistance || viewZ <= 0.0) {
        gOutAoHitDist[tid.xy] = 1.0;
        return;
    }

    float4 nrmRgh = NRD_FrontEnd_UnpackNormalAndRoughness(gNormalRough[tid.xy]);
    float3 N = normalize(nrmRgh.xyz);
    float u1 = IGN(float2(tid.xy) + float2(11.0, 53.0), gCB.frameIndex);
    float u2 = IGN(float2(tid.xy) + float2(71.0, 29.0), gCB.frameIndex);
    float3 dir = SampleCosineHemisphere(N, u1, u2);

    RayDesc ray;
    ray.Origin = gWorldPos[tid.xy].xyz + N * 0.015;
    ray.Direction = dir;
    ray.TMin = 0.01;
    ray.TMax = gCB.aoRadius;

    RayQuery<RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> q;
    q.TraceRayInline(gSceneTLAS, RAY_FLAG_NONE, 0xFF, ray);
    q.Proceed();

    float hitT = (q.CommittedStatus() == COMMITTED_NOTHING) ? gCB.aoRadius : q.CommittedRayT();
    gOutAoHitDist[tid.xy] = REBLUR_FrontEnd_GetNormHitDist(hitT, viewZ, float3(3.0, 0.1, 20.0), 1.0, true);
}

// 3. 1-bounce RT Reflections (direct + shadow + official RTXGI-DDGI at hit) -> NRD REBLUR_SPECULAR
[numthreads(8, 8, 1)]
void CS_RTReflections(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gCB.viewportSize.x || tid.y >= gCB.viewportSize.y) return;
    float viewZ = gViewZ[tid.xy];
    if (viewZ >= gCB.maxRayDistance || viewZ <= 0.0) {
        gOutSpecRadHit[tid.xy] = float4(0.0, 0.0, 0.0, 0.0);
        return;
    }

    float4 nrmRgh = NRD_FrontEnd_UnpackNormalAndRoughness(gNormalRough[tid.xy]);
    float3 N = normalize(nrmRgh.xyz);
    float roughness = saturate(nrmRgh.w);
    float3 P = gWorldPos[tid.xy].xyz;
    float3 V = normalize(gCB.cameraPos - P);

    DDGIVolumeDescGPU volume = UnpackDDGIVolumeDescGPU(gVolumes[0]);
    DDGIVolumeResources ddgiRes;
    ddgiRes.probeIrradiance = gProbeIrr;
    ddgiRes.probeDistance   = gProbeDist;
    ddgiRes.probeData       = gProbeData;
    ddgiRes.bilinearSampler = gLinearClamp;

    if (roughness >= gCB.reflRoughnessCutoff) {
        float3 R = reflect(-V, N);
        float3 bias = DDGIGetSurfaceBias(N, V, volume);
        float3 gi = DDGIGetVolumeIrradiance(P, bias, R, volume, ddgiRes);
        float normHit = REBLUR_FrontEnd_GetNormHitDist(0.0, viewZ, float3(3.0, 0.1, 20.0), roughness, false);
        gOutSpecRadHit[tid.xy] = REBLUR_FrontEnd_PackRadianceAndNormHitDist(gi * gCB.giIntensity, normHit, true);
        return;
    }

    float u1 = IGN(float2(tid.xy) + float2(19.0, 7.0), gCB.frameIndex);
    float u2 = IGN(float2(tid.xy) + float2(43.0, 89.0), gCB.frameIndex);
    float3 H = (roughness < 0.04) ? N : SampleGGXVNDF(N, V, roughness, u1, u2);
    float3 R = reflect(-V, H);
    if (dot(R, N) <= 0.0) {
        gOutSpecRadHit[tid.xy] = REBLUR_FrontEnd_PackRadianceAndNormHitDist(float3(0.0, 0.0, 0.0), 0.0, true);
        return;
    }

    RayDesc ray;
    ray.Origin = P + N * 0.02;
    ray.Direction = R;
    ray.TMin = 0.01;
    ray.TMax = gCB.maxRayDistance;

    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(gSceneTLAS, RAY_FLAG_NONE, 0xFF, ray);
    q.Proceed();

    float3 radiance;
    float hitT;
    if (q.CommittedStatus() == COMMITTED_NOTHING) {
        radiance = gCB.skyColor * (0.5 + 0.5 * saturate(R.y));
        hitT = gCB.maxRayDistance;
    } else {
        hitT = q.CommittedRayT();
        float3 hitPos = P + R * hitT;
        float3 hitN = InterpolateHitNormal(
            q.CommittedPrimitiveIndex(),
            q.CommittedTriangleBarycentrics(),
            q.CommittedObjectToWorld3x4(),
            R);
        if (dot(hitN, R) > 0.0) hitN = -hitN;

        GpuSurfaceMat mat = gMaterials[q.CommittedInstanceID()];
        float3 hitAlbedo = mat.albedoMetallic.rgb * (1.0 - saturate(mat.albedoMetallic.w));
        float3 hitEmissive = mat.emissiveRoughness.rgb;

        float ndl = max(dot(hitN, gCB.sunDir), 0.0);
        float sunVis = (ndl > 0.001) ? TraceSunVisibility(hitPos + hitN * 0.02, gCB.sunDir, gCB.maxRayDistance) : 0.0;
        float3 hitDirect = hitAlbedo * gCB.sunColor * (gCB.sunIntensity * ndl * sunVis / kPi);

        float3 bias = DDGIGetSurfaceBias(hitN, -R, volume);
        float3 hitGi = DDGIGetVolumeIrradiance(hitPos, bias, hitN, volume, ddgiRes);
        radiance = hitDirect + hitAlbedo * hitGi * gCB.giIntensity + hitEmissive;
    }

    float normHit = REBLUR_FrontEnd_GetNormHitDist(hitT, viewZ, float3(3.0, 0.1, 20.0), roughness, false);
    gOutSpecRadHit[tid.xy] = REBLUR_FrontEnd_PackRadianceAndNormHitDist(radiance, normHit, true);
}
