// Official Khronos PBR Neutral Tone Mapper (Apache 2.0, KhronosGroup/ToneMapping)
// Preserves accurate PBR material albedo without hue shifts or washed-out midtones.

struct ToneMapCB {
    float  exposure;
    uint   useAgX;
    uint2  viewportSize;
};

ConstantBuffer<ToneMapCB> gCB    : register(b0);
Texture2D<float4>         gInHdr : register(t0);
RWTexture2D<float4>       gOutLdr: register(u0);

float3 PBRNeutralToneMapping(float3 color) {
    const float startCompression = 0.8 - 0.04;
    const float desaturation = 0.15;

    float x = min(color.r, min(color.g, color.b));
    float offset = (x < 0.08) ? (x - 6.25 * x * x) : 0.04;
    color -= offset;

    float peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression) return color;

    const float d = 1.0 - startCompression;
    float newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;

    float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return lerp(color, float3(newPeak, newPeak, newPeak), g);
}

float3 LinearToSRGB(float3 c) {
    c = saturate(c);
    return lerp(c * 12.92, 1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055, step(0.0031308, c));
}

[numthreads(8, 8, 1)]
void CS_ToneMap(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gCB.viewportSize.x || tid.y >= gCB.viewportSize.y) return;
    float3 hdr = max(gInHdr[tid.xy].rgb * gCB.exposure, 0.0);
    float3 mapped = PBRNeutralToneMapping(hdr);
    gOutLdr[tid.xy] = float4(LinearToSRGB(mapped), 1.0);
}
