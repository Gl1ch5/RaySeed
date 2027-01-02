// RaySeed Deferred Composite (NRD SIGMA_SHADOW + REBLUR_DIFFUSE_OCCLUSION + REBLUR_SPECULAR + RTXGI-DDGI)
// Formula: Direct * Shadow + DDGI * RTAO * diffFactor + SpecRefl * specFactor + Emissive

#define NRD_HLSL 1
#include "NRD.hlsli"
#include "ProbeCommon.hlsl"
#include "Irradiance.hlsl"

struct CompositeCB {
    float3 cameraPos;
    float  giIntensity;
    float3 sunDir;
    float  sunIntensity;
    float3 sunColor;
    float  maxRayDistance;
    uint2  viewportSize;
    float2 pad;
};

ConstantBuffer<CompositeCB>               gCB          : register(b0);
StructuredBuffer<DDGIVolumeDescGPUPacked> gVolumes     : register(t0);
Texture2D<float4>                         gAlbedoMetal : register(t1);
Texture2D<float4>                         gNormalRough : register(t2);
Texture2D<float>                          gViewZ       : register(t3);
Texture2D<float4>                         gWorldPos    : register(t4);
Texture2D<float4>                         gEmissive    : register(t5);
Texture2D<float4>                         gNrdShadow   : register(t6); // OUT_SHADOW_TRANSLUCENCY
Texture2D<float>                          gNrdAo       : register(t7); // OUT_DIFF_HITDIST
Texture2D<float4>                         gNrdSpec     : register(t8); // OUT_SPEC_RADIANCE_HITDIST
Texture2DArray<float4>                    gProbeIrr    : register(t9);
Texture2DArray<float4>                    gProbeDist   : register(t10);
Texture2DArray<float4>                    gProbeData   : register(t11);
SamplerState                              gLinearClamp : register(s0);

RWTexture2D<float4>                       gOutHdr      : register(u0);

static const float kPi = 3.14159265359;

[numthreads(8, 8, 1)]
void CS_DeferredComposite(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gCB.viewportSize.x || tid.y >= gCB.viewportSize.y) return;

    float viewZ = gViewZ[tid.xy];
    if (viewZ >= gCB.maxRayDistance || viewZ <= 0.0) {
        return; // Preserve procedural sky rendered by Donut.
    }

    float4 albMet = gAlbedoMetal[tid.xy];
    float3 albedo = albMet.rgb;
    float  metallic = saturate(albMet.w);

    float4 nrmRgh = NRD_FrontEnd_UnpackNormalAndRoughness(gNormalRough[tid.xy]);
    float3 N = normalize(nrmRgh.xyz);
    float  roughness = saturate(nrmRgh.w);

    float3 P = gWorldPos[tid.xy].xyz;
    float3 V = normalize(gCB.cameraPos - P);

    float3 diffAlbedo = albedo * (1.0 - metallic);
    float3 rf0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);
    float3 diffFactor, specFactor;
    NRD_MaterialFactors(N, V, diffAlbedo, rf0, roughness, diffFactor, specFactor);

    // Unpack denoised NRD outputs
    float  sunVis   = SIGMA_BackEnd_UnpackShadow(gNrdShadow[tid.xy]).x;
    float  rtao     = saturate(gNrdAo[tid.xy]);
    float3 specRefl = REBLUR_BackEnd_UnpackRadiance(gNrdSpec[tid.xy]).rgb;

    // 1. Direct Sun (sharp penumbra via SIGMA_SHADOW)
    float ndl = max(dot(N, gCB.sunDir), 0.0);
    float3 direct = diffAlbedo * gCB.sunColor * (gCB.sunIntensity * ndl * sunVis / kPi);

    // 2. Smooth multi-bounce DDGI (NOT denoised by NRD) * crisp RTAO
    DDGIVolumeDescGPU volume = UnpackDDGIVolumeDescGPU(gVolumes[0]);
    float3 bias = DDGIGetSurfaceBias(N, V, volume);
    DDGIVolumeResources ddgiRes;
    ddgiRes.probeIrradiance = gProbeIrr;
    ddgiRes.probeDistance   = gProbeDist;
    ddgiRes.probeData       = gProbeData;
    ddgiRes.bilinearSampler = gLinearClamp;
    float3 ddgiIrr = DDGIGetVolumeIrradiance(P, bias, N, volume, ddgiRes);
    float3 diffuseGi = diffFactor * ddgiIrr * rtao * gCB.giIntensity;

    // 3. Remodulated RT Reflections
    float3 specular = specFactor * specRefl;

    // 4. Primary emission (decoupled so fine emissive details stay razor-sharp)
    float3 emissive = gEmissive[tid.xy].rgb;

    gOutHdr[tid.xy] = float4(max(direct + diffuseGi + specular + emissive, 0.0), 1.0);
}
