// Official NVIDIA RTXGI-DDGI Probe Ray Tracing Compute Shader (RayQuery -> ProbeRayData)
// Feeds directly into official ProbeBlendingCS / ProbeRelocationCS / ProbeClassificationCS.
// Uses official DDGIGetVolumeIrradiance() at the hit point for infinite multi-bounce GI.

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

ConstantBuffer<FrameCB>           gFrame        : register(b0);
StructuredBuffer<DDGIVolumeDescGPUPacked> gVolumes : register(t0);
RaytracingAccelerationStructure   gSceneTLAS    : register(t1);
Texture2DArray<float4>            gProbeIrrPrev : register(t2);
Texture2DArray<float2>            gProbeDistPrev: register(t3);
Texture2DArray<float4>            gProbeData    : register(t4);
SamplerState                      gLinearClamp  : register(s0);

RWTexture2DArray<float4>          gOutRayData   : register(u0);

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

[numthreads(32, 1, 1)]
void CS_ProbeTrace(uint3 dispatchID : SV_DispatchThreadID) {
    DDGIVolumeDescGPU volume = UnpackDDGIVolumeDescGPU(gVolumes[0]);
    const int rayIndex   = int(dispatchID.x);
    const int probeIndex = int(dispatchID.y);
    if (rayIndex >= volume.probeNumRays || probeIndex >= DDGIGetProbesCount(volume)) {
        return;
    }

    int3 probeCoords = DDGIGetProbeCoords(probeIndex, volume);
    uint3 texelCoords = DDGIGetRayDataTexelCoords(rayIndex, probeIndex, volume);

    // Skip rays for probes classified as INACTIVE by official ProbeClassificationCS.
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
        // Sky hit: store sky radiance + large positive distance.
        float3 sky = gFrame.skyColor * (0.5 + 0.5 * saturate(rayDir.y));
        gOutRayData[texelCoords] = float4(sky, 1e27);
        return;
    }

    float hitT = q.CommittedRayT();
    bool backface = !q.CommittedTriangleFrontFace();
    if (backface) {
        // Official RTXGI convention: store negative hit distance for backfaces so relocation pushes probes out.
        gOutRayData[texelCoords] = float4(0.0, 0.0, 0.0, -hitT * 0.2);
        return;
    }

    float3 hitPos = ray.Origin + ray.Direction * hitT;
    // Placeholder geometric normal derived from ray direction; Donut scene attribute buffer supplies exact normal/albedo.
    float3 N = normalize(-rayDir);
    float3 albedo = gFrame.groundAlbedo;

    float ndl = max(dot(N, gFrame.sunDir), 0.0);
    float sunVis = (ndl > 0.001) ? TraceShadowRay(hitPos + N * 0.02, gFrame.sunDir, gFrame.maxRayDistance) : 0.0;
    float3 direct = albedo * gFrame.sunColor * (gFrame.sunIntensity * ndl * sunVis / 3.14159265);

    // Feedback from previous-frame official RTXGI irradiance volume = infinite multi-bounce GI.
    float3 surfaceBias = DDGIGetSurfaceBias(N, -rayDir, volume);
    float3 prevIrr = DDGIGetVolumeIrradiance(
        hitPos, surfaceBias, N, volume, gProbeIrrPrev, gProbeDistPrev, gProbeData, gLinearClamp);
    float3 indirect = albedo * prevIrr * gFrame.giIntensity;

    gOutRayData[texelCoords] = float4(direct + indirect, hitT);
}
