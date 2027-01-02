// Official NVIDIA RTXGI-DDGI Probe Ray Tracing Compute Shader (RayQuery -> ProbeRayData)
// Reads per-instance material + vertex normal/albedo from scene attribute buffers (no -rayDir placeholder!).
// Feeds directly into official ProbeBlendingCS / ProbeRelocationCS / ProbeClassificationCS.

#include "ProbeCommon.hlsl"
#include "ProbeRayCommon.hlsl"
#include "Irradiance.hlsl"

struct FrameCB {
    float3 sunDir;
    float  sunIntensity;
    float3 sunColor;
    float  maxRayDistance;
    float3 skyColor;
    uint   frameIndex;
    float3 groundAlbedo;
    float  giIntensity;
};

struct GpuSurfaceMat {
    float4 albedoMetallic;
    float4 emissiveRoughness;
};

struct GpuTriVertex {
    float4 posU;
    float4 normV;
};

ConstantBuffer<FrameCB>                   gFrame         : register(b0);
StructuredBuffer<DDGIVolumeDescGPUPacked> gVolumes       : register(t0);
RaytracingAccelerationStructure           gSceneTLAS     : register(t1);
Texture2DArray<float4>                    gProbeIrrPrev  : register(t2);
Texture2DArray<float2>                    gProbeDistPrev : register(t3);
Texture2DArray<float4>                    gProbeData     : register(t4);
StructuredBuffer<GpuSurfaceMat>           gMaterials     : register(t5);
StructuredBuffer<GpuTriVertex>            gVertices      : register(t6);
StructuredBuffer<uint>                    gIndices       : register(t7);
SamplerState                              gLinearClamp   : register(s0);

RWTexture2DArray<float4>                  gOutRayData    : register(u0);

float TraceShadowRay(float3 origin, float3 dir, float maxT) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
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

[numthreads(32, 1, 1)]
void CS_ProbeTrace(uint3 dispatchID : SV_DispatchThreadID) {
    DDGIVolumeDescGPU volume = UnpackDDGIVolumeDescGPU(gVolumes[0]);
    const int rayIndex   = int(dispatchID.x);
    const int probeIndex = int(dispatchID.y);
    if (rayIndex >= volume.probeNumRays || probeIndex >= uint(volume.probeCounts.x * volume.probeCounts.y * volume.probeCounts.z)) {
        return;
    }

    int3 probeCoords = DDGIGetProbeCoords(probeIndex, volume);
    uint3 texelCoords = DDGIGetRayDataTexelCoords(rayIndex, probeIndex, volume);

    if (volume.probeClassificationEnabled && rayIndex >= RTXGI_DDGI_NUM_FIXED_RAYS) {
        if (DDGILoadProbeState(probeIndex, gProbeData, volume) == RTXGI_DDGI_PROBE_STATE_INACTIVE) {
            return;
        }
    }

    float3 probePos = DDGIGetProbeWorldPosition(probeCoords, volume, gProbeData);
    float3 rayDir   = DDGIGetProbeRayDirection(rayIndex, volume);

    RayDesc ray;
    ray.Origin = probePos;
    ray.Direction = rayDir;
    ray.TMin = 0.0;
    ray.TMax = gFrame.maxRayDistance;

    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(gSceneTLAS, RAY_FLAG_NONE, 0xFF, ray);
    q.Proceed();

    if (q.CommittedStatus() == COMMITTED_NOTHING) {
        float3 sky = gFrame.skyColor * (0.5 + 0.5 * saturate(rayDir.y));
        gOutRayData[texelCoords] = float4(sky, 1e27);
        return;
    }

    float hitT = q.CommittedRayT();
    if (!q.CommittedTriangleFrontFace()) {
        // Official RTXGI convention: negative hit distance for backfaces -> ProbeRelocationCS pushes probe out.
        gOutRayData[texelCoords] = float4(0.0, 0.0, 0.0, -hitT * 0.2);
        return;
    }

    float3 hitPos = ray.Origin + ray.Direction * hitT;
    float3 N = InterpolateHitNormal(
        q.CommittedPrimitiveIndex(),
        q.CommittedTriangleBarycentrics(),
        q.CommittedObjectToWorld3x4(),
        rayDir);
    if (dot(N, rayDir) > 0.0) N = -N;

    uint matId = q.CommittedInstanceID();
    GpuSurfaceMat mat = gMaterials[matId];
    float3 albedo = mat.albedoMetallic.rgb * (1.0 - saturate(mat.albedoMetallic.w));
    float3 emissive = mat.emissiveRoughness.rgb;

    float ndl = max(dot(N, gFrame.sunDir), 0.0);
    float sunVis = (ndl > 0.001) ? TraceShadowRay(hitPos + N * 0.02, gFrame.sunDir, gFrame.maxRayDistance) : 0.0;
    float3 direct = albedo * gFrame.sunColor * (gFrame.sunIntensity * ndl * sunVis / 3.14159265);

    // Multi-bounce feedback from previous-frame official RTXGI irradiance volume.
    float3 surfaceBias = DDGIGetSurfaceBias(N, -rayDir, volume);
    DDGIVolumeResources ddgiRes;
    ddgiRes.probeIrradiance = gProbeIrrPrev;
    ddgiRes.probeDistance   = gProbeDistPrev;
    ddgiRes.probeData       = gProbeData;
    ddgiRes.bilinearSampler = gLinearClamp;
    float3 prevIrr = DDGIGetVolumeIrradiance(hitPos, surfaceBias, N, volume, ddgiRes);
    float3 indirect = albedo * prevIrr * gFrame.giIntensity;

    gOutRayData[texelCoords] = float4(direct + indirect + emissive, hitT);
}
