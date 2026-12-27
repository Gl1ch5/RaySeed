#ifndef RAYSEED_DDGI_COMMON_GLSL
#define RAYSEED_DDGI_COMMON_GLSL

// RaySeed Mobile Ray-Traced DDGI v2 (Dynamic Diffuse Global Illumination)
// Features: Probe Relocation, Probe Classification, Chebyshev Visibility, FP16 mediump math.
// Designed for Adreno 840 / Vulkan 1.2 VK_KHR_ray_query + SW-BVH fallback.

const ivec3 DDGI_GRID_DIMS      = ivec3(8, 4, 8);
const int   DDGI_NUM_PROBES     = 256; // 8 * 4 * 8
const int   DDGI_RAYS_PER_PROBE = 32;
const int   DDGI_STATE_OFFSET   = DDGI_NUM_PROBES * DDGI_RAYS_PER_PROBE; // 8192..8447 hold vec4(relocOffset.xyz, activeFlag)

const vec3  DDGI_ORIGIN       = vec3(-12.5, 0.55, -12.5);
const vec3  DDGI_SPACING      = vec3(3.57, 2.25, 3.57);
const float DDGI_MAX_RAY_DIST = 30.0;

// Octahedral atlas dimensions:
// Irradiance: 8x8 interior + 1px border = 10x10 per probe -> 8 cols x 32 rows = 80 x 320
const int DDGI_IRR_RES   = 8;
const int DDGI_IRR_TILE  = 10;
// Depth/Visibility: 16x16 interior + 1px border = 18x18 per probe -> 8 cols x 32 rows = 144 x 576
const int DDGI_DEP_RES   = 16;
const int DDGI_DEP_TILE  = 18;

layout(std430, binding = 52) buffer DdgiRayBuffer {
    vec4 ddgiRays[]; // [0..8191]: xyz=radiance, w=hitDist (<0 backface); [8192..8447]: xyz=relocOffset, w=activeFlag
};
layout(rgba16f, binding = 53) readonly  uniform image2D ddgiIrrIn;
layout(rgba16f, binding = 54) writeonly uniform image2D ddgiIrrOut;
layout(rgba16f, binding = 55) readonly  uniform image2D ddgiDepIn;
layout(rgba16f, binding = 56) writeonly uniform image2D ddgiDepOut;

mediump vec2 signNotZero(mediump vec2 v) {
    return vec2(v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0);
}

mediump vec2 octEncode(mediump vec3 v) {
    mediump float l1 = abs(v.x) + abs(v.y) + abs(v.z);
    mediump vec2 p = v.xy * (1.0 / max(l1, 1e-5));
    if (v.z <= 0.0) {
        p = (1.0 - abs(p.yx)) * signNotZero(p);
    }
    return p;
}

mediump vec3 octDecode(mediump vec2 e) {
    mediump vec3 v = vec3(e.xy, 1.0 - abs(e.x) - abs(e.y));
    if (v.z < 0.0) {
        v.xy = (1.0 - abs(v.yx)) * signNotZero(v.xy);
    }
    return normalize(v);
}

ivec3 ddgiProbeIdxToGrid(int idx) {
    int x = idx % DDGI_GRID_DIMS.x;
    int y = (idx / DDGI_GRID_DIMS.x) % DDGI_GRID_DIMS.y;
    int z = idx / (DDGI_GRID_DIMS.x * DDGI_GRID_DIMS.y);
    return ivec3(x, y, z);
}

int ddgiGridToProbeIdx(ivec3 g) {
    return g.x + g.y * DDGI_GRID_DIMS.x + g.z * (DDGI_GRID_DIMS.x * DDGI_GRID_DIMS.y);
}

vec3 ddgiProbeBaseWorldPos(ivec3 g) {
    return DDGI_ORIGIN + vec3(g) * DDGI_SPACING;
}

vec3 ddgiProbeWorldPos(ivec3 g) {
    int pidx = ddgiGridToProbeIdx(g);
    vec3 off = ddgiRays[DDGI_STATE_OFFSET + pidx].xyz;
    // Guard against NaN/uninitialized offset on frame 0
    if (any(isnan(off)) || any(isinf(off))) off = vec3(0.0);
    off = clamp(off, -DDGI_SPACING * 0.45, DDGI_SPACING * 0.45);
    return DDGI_ORIGIN + vec3(g) * DDGI_SPACING + off;
}

ivec2 ddgiProbeTileOrigin(int probeIdx, int tileSize) {
    int col = probeIdx % DDGI_GRID_DIMS.x;
    int row = probeIdx / DDGI_GRID_DIMS.x;
    return ivec2(col * tileSize, row * tileSize);
}

vec3 ddgiSphericalFibonacci(int i, int n) {
    const float PHI = 1.61803398875;
    float cosTheta = 1.0 - (2.0 * float(i) + 1.0) / float(n);
    float sinTheta = sqrt(max(0.0, 1.0 - cosTheta * cosTheta));
    float phi = 2.0 * PI * fract(float(i) / PHI);
    return vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
}

mat3 ddgiFrameRotation(uint frame) {
    uint s = hashU32(frame * 1664525u + 1013904223u);
    float u1 = rand01(s);
    float u2 = rand01(s);
    float u3 = rand01(s);
    float sq1 = sqrt(1.0 - u1);
    float sq2 = sqrt(u1);
    float t1 = 2.0 * PI * u2;
    float t2 = 2.0 * PI * u3;
    vec4 q = vec4(sin(t1) * sq1, cos(t1) * sq1, sin(t2) * sq2, cos(t2) * sq2);
    float x = q.x, y = q.y, z = q.z, w = q.w;
    return mat3(
        1.0 - 2.0*(y*y + z*z), 2.0*(x*y - w*z),       2.0*(x*z + w*y),
        2.0*(x*y + w*z),       1.0 - 2.0*(x*x + z*z), 2.0*(y*z - w*x),
        2.0*(x*z - w*y),       2.0*(y*z + w*x),       1.0 - 2.0*(x*x + y*y)
    );
}

mediump vec3 ddgiSampleOctIrradiance(int probeIdx, mediump vec3 dir) {
    mediump vec2 octUv = octEncode(normalize(dir)) * 0.5 + 0.5;
    mediump vec2 fCoord = octUv * float(DDGI_IRR_RES) - 0.5;
    ivec2 c0 = ivec2(floor(fCoord));
    mediump vec2 f = fract(fCoord);
    ivec2 base = ddgiProbeTileOrigin(probeIdx, DDGI_IRR_TILE) + ivec2(1);

    ivec2 p00 = base + clamp(c0 + ivec2(0, 0), ivec2(0), ivec2(DDGI_IRR_RES - 1));
    ivec2 p10 = base + clamp(c0 + ivec2(1, 0), ivec2(0), ivec2(DDGI_IRR_RES - 1));
    ivec2 p01 = base + clamp(c0 + ivec2(0, 1), ivec2(0), ivec2(DDGI_IRR_RES - 1));
    ivec2 p11 = base + clamp(c0 + ivec2(1, 1), ivec2(0), ivec2(DDGI_IRR_RES - 1));

    mediump vec3 i00 = imageLoad(ddgiIrrIn, p00).rgb;
    mediump vec3 i10 = imageLoad(ddgiIrrIn, p10).rgb;
    mediump vec3 i01 = imageLoad(ddgiIrrIn, p01).rgb;
    mediump vec3 i11 = imageLoad(ddgiIrrIn, p11).rgb;
    return mix(mix(i00, i10, f.x), mix(i01, i11, f.x), f.y);
}

mediump vec2 ddgiSampleOctDepth(int probeIdx, mediump vec3 dir) {
    mediump vec2 octUv = octEncode(normalize(dir)) * 0.5 + 0.5;
    mediump vec2 fCoord = octUv * float(DDGI_DEP_RES) - 0.5;
    ivec2 c0 = ivec2(floor(fCoord));
    mediump vec2 f = fract(fCoord);
    ivec2 base = ddgiProbeTileOrigin(probeIdx, DDGI_DEP_TILE) + ivec2(1);

    ivec2 p00 = base + clamp(c0 + ivec2(0, 0), ivec2(0), ivec2(DDGI_DEP_RES - 1));
    ivec2 p10 = base + clamp(c0 + ivec2(1, 0), ivec2(0), ivec2(DDGI_DEP_RES - 1));
    ivec2 p01 = base + clamp(c0 + ivec2(0, 1), ivec2(0), ivec2(DDGI_DEP_RES - 1));
    ivec2 p11 = base + clamp(c0 + ivec2(1, 1), ivec2(0), ivec2(DDGI_DEP_RES - 1));

    mediump vec2 d00 = imageLoad(ddgiDepIn, p00).rg;
    mediump vec2 d10 = imageLoad(ddgiDepIn, p10).rg;
    mediump vec2 d01 = imageLoad(ddgiDepIn, p01).rg;
    mediump vec2 d11 = imageLoad(ddgiDepIn, p11).rg;
    return mix(mix(d00, d10, f.x), mix(d01, d11, f.x), f.y);
}

// Evaluate trilinearly interpolated DDGI irradiance with Probe Relocation, Classification & Chebyshev Visibility
mediump vec3 sampleDdgiIrradiance(vec3 P, mediump vec3 N, mediump vec3 V) {
    vec3 biasPos = P + (vec3(N) * 0.22 + vec3(V) * 0.08);
    vec3 rel = (biasPos - DDGI_ORIGIN) / DDGI_SPACING;
    ivec3 baseGrid = clamp(ivec3(floor(rel)), ivec3(0), DDGI_GRID_DIMS - ivec3(2));
    mediump vec3 alpha = clamp(rel - vec3(baseGrid), vec3(0.0), vec3(1.0));

    mediump vec3 sumIrr = vec3(0.0);
    mediump float sumWeight = 0.0;

    for (int i = 0; i < 8; ++i) {
        ivec3 offset = ivec3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
        ivec3 g = baseGrid + offset;
        int probeIdx = ddgiGridToProbeIdx(g);
        vec4 state = ddgiRays[DDGI_STATE_OFFSET + probeIdx];
        // Skip probes classified as inactive (stuck inside solid geometry)
        if (state.w < -0.5) continue;

        vec3 probePos = ddgiProbeWorldPos(g);
        mediump vec3 trilinear = mix(vec3(1.0) - alpha, alpha, vec3(offset));
        mediump float weight = trilinear.x * trilinear.y * trilinear.z;

        vec3 toProbe = probePos - P;
        float distToProbe = length(toProbe);
        mediump vec3 dirToProbe = vec3(toProbe / max(distToProbe, 1e-4));

        // Smooth backface wrap weight
        mediump float backfaceW = max(0.001, (dot(dirToProbe, N) + 1.0) * 0.5);
        weight *= (backfaceW * backfaceW) + 0.12;

        // Chebyshev visibility test (tightened to block light leaking through house walls)
        vec3 probeToBias = biasPos - probePos;
        float distBias = length(probeToBias);
        mediump vec3 dirFromProbe = vec3(probeToBias / max(distBias, 1e-4));
        mediump vec2 moments = ddgiSampleOctDepth(probeIdx, dirFromProbe);
        mediump float mean = moments.x;
        mediump float meanSq = moments.y;
        if (distBias > mean) {
            mediump float variance = max(abs(meanSq - mean * mean), 0.0012);
            mediump float d = float(distBias) - mean;
            mediump float cheb = variance / (variance + d * d);
            cheb = max(cheb * cheb * cheb, 0.02);
            weight *= cheb;
        }

        weight = max(weight, 1e-5);
        mediump vec3 probeIrr = ddgiSampleOctIrradiance(probeIdx, N);
        sumIrr += probeIrr * weight;
        sumWeight += weight;
    }

    if (sumWeight > 1e-4) {
        return sumIrr / sumWeight;
    }
    return sampleHdri(vec3(N)) * 0.45;
}

#endif // RAYSEED_DDGI_COMMON_GLSL
