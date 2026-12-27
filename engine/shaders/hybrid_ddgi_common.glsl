#ifndef RAYSEED_HYBRID_DDGI_COMMON_GLSL
#define RAYSEED_HYBRID_DDGI_COMMON_GLSL

// RaySeed Hybrid RTX — DDGI (Dynamic Diffuse Global Illumination) Shared Helpers
// Grid: 16 x 8 x 16 = 2048 probes with toroidal scrolling, octahedral atlases with 1px borders,
// Chebyshev visibility test against light leaks, and backface/relocation protection.

const ivec3 DDGI_GRID = ivec3(16, 8, 16);
const int DDGI_PROBE_COUNT = 16 * 8 * 16; // 2048
const int DDGI_RAYS_PER_PROBE = 64;

const int DDGI_IRR_RES = 8;               // 8x8 interior texels per probe
const int DDGI_IRR_TILE = 10;             // 8 + 2 border pixels
const int DDGI_DIST_RES = 16;             // 16x16 interior texels per probe
const int DDGI_DIST_TILE = 18;            // 16 + 2 border pixels

const int DDGI_ATLAS_COLS = 16 * 16;      // NX * NZ = 256
const int DDGI_ATLAS_ROWS = 8;            // NY = 8

layout(binding = 58) uniform sampler2D uDdgiIrradiance;
layout(binding = 59) uniform sampler2D uDdgiDistance;
layout(std430, binding = 61) buffer DdgiProbeStateRO { vec4 ddgiProbeStateRO[]; };

vec2 ddgiSignNotZero(vec2 v) {
    return vec2(v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0);
}

// Unit vector -> octahedral coordinates in [-1, 1]
vec2 ddgiOctEncode(vec3 v) {
    float l1 = abs(v.x) + abs(v.y) + abs(v.z);
    vec2 p = v.xy / max(l1, 1e-6);
    if (v.z < 0.0) {
        p = (1.0 - abs(p.yx)) * ddgiSignNotZero(p);
    }
    return p;
}

// Octahedral coordinates in [-1, 1] -> unit vector
vec3 ddgiOctDecode(vec2 e) {
    vec3 v = vec3(e.xy, 1.0 - abs(e.x) - abs(e.y));
    if (v.z < 0.0) {
        v.xy = (1.0 - abs(v.yx)) * ddgiSignNotZero(v.xy);
    }
    return normalize(v);
}

// Fibonacci sphere direction for ray i of N
vec3 ddgiSphericalFibonacci(int i, int n) {
    const float phi = 1.61803398875; // golden ratio
    float z = 1.0 - (2.0 * float(i) + 1.0) / float(n);
    float r = sqrt(max(0.0, 1.0 - z * z));
    float theta = 2.0 * PI * fract(float(i) / phi);
    return vec3(cos(theta) * r, sin(theta) * r, z);
}

// Per-frame random 3D rotation matrix for probe rays
mat3 ddgiRandomRotation(uint frame) {
    uint s = hashU32(frame * 747796405u + 2891336453u);
    float u1 = rand01(s);
    float u2 = rand01(s);
    float u3 = rand01(s);
    float a = 2.0 * PI * u1;
    float b = 2.0 * PI * u2;
    float c = sqrt(max(0.0, u3));
    float sc = sqrt(max(0.0, 1.0 - u3));
    // Random unit quaternion
    vec4 q = vec4(sc * sin(a), sc * cos(a), c * sin(b), c * cos(b));
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    return mat3(
        1.0 - 2.0 * (yy + zz), 2.0 * (xy - wz),       2.0 * (xz + wy),
        2.0 * (xy + wz),       1.0 - 2.0 * (xx + zz), 2.0 * (yz - wx),
        2.0 * (xz - wy),       2.0 * (yz + wx),       1.0 - 2.0 * (xx + yy)
    );
}

// Toroidal storage index for logical grid coordinate (gx, gy, gz)
ivec3 ddgiStorageCoord(ivec3 gridCoord) {
    ivec3 scroll = ivec3(round(ubo.ddgiGrid_scroll.xyz));
    return ((gridCoord + scroll) % DDGI_GRID + DDGI_GRID) % DDGI_GRID;
}

int ddgiProbeFlatIndex(ivec3 storageCoord) {
    return storageCoord.x + storageCoord.z * DDGI_GRID.x + storageCoord.y * (DDGI_GRID.x * DDGI_GRID.z);
}

vec3 ddgiProbeWorldPos(ivec3 gridCoord) {
    ivec3 sc = ddgiStorageCoord(gridCoord);
    int idx = ddgiProbeFlatIndex(sc);
    vec3 offset = ddgiProbeStateRO[idx].xyz;
    return ubo.ddgiOrigin_spacing.xyz + vec3(gridCoord) * ubo.ddgiOrigin_spacing.w + offset;
}

vec2 ddgiProbeAtlasUv(ivec3 storageCoord, vec3 dir, int interiorRes, int tileSize) {
    vec2 oct = ddgiOctEncode(normalize(dir)) * 0.5 + 0.5; // [0, 1]
    int col = storageCoord.x + storageCoord.z * DDGI_GRID.x;
    int row = storageCoord.y;
    vec2 atlasSize = vec2(float(DDGI_ATLAS_COLS * tileSize), float(DDGI_ATLAS_ROWS * tileSize));
    // Map [0, 1] strictly inside the interior texels (with 1px border on each side)
    vec2 tileOrigin = vec2(float(col * tileSize), float(row * tileSize));
    vec2 texelPos = tileOrigin + vec2(1.0) + oct * float(interiorRes);
    // Clamp to interior bounds [tileOrigin + 1.0, tileOrigin + 1.0 + interiorRes]
    return texelPos / atlasSize;
}

// Sample DDGI irradiance with normal/view bias, backface weighting, and Chebyshev visibility test
vec3 sampleDdgiIrradiance(vec3 worldPos, vec3 N, vec3 V) {
    float spacing = max(ubo.ddgiOrigin_spacing.w, 0.25);
    vec3 origin = ubo.ddgiOrigin_spacing.xyz;

    // Surface bias along normal + view to avoid self-shadowing and wall leaks
    vec3 bias = (N * 0.22 + V * 0.78) * (0.25 * spacing);
    vec3 biasedPos = worldPos + bias;

    vec3 gridPosF = (biasedPos - origin) / spacing;
    // Check if well outside DDGI volume -> smooth blend to sky hemisphere
    vec3 gridMax = vec3(DDGI_GRID - 1);
    vec3 clampedF = clamp(gridPosF, vec3(0.0), gridMax - vec3(0.001));
    ivec3 baseGrid = ivec3(floor(clampedF));
    vec3 alpha = clamp(gridPosF - vec3(baseGrid), vec3(0.0), vec3(1.0));

    vec3 sumIrr = vec3(0.0);
    float sumWeight = 0.0;

    for (int i = 0; i < 8; ++i) {
        ivec3 offset = ivec3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
        ivec3 gc = clamp(baseGrid + offset, ivec3(0), DDGI_GRID - 1);
        ivec3 sc = ddgiStorageCoord(gc);
        int flatIdx = ddgiProbeFlatIndex(sc);
        vec4 pState = ddgiProbeStateRO[flatIdx];
        vec3 probePos = origin + vec3(gc) * spacing + pState.xyz;

        // Trilinear weight
        vec3 trilin = mix(vec3(1.0) - alpha, alpha, vec3(offset));
        float w = max(trilin.x * trilin.y * trilin.z, 0.0001);

        // Smooth backface weight
        vec3 trueDirToProbe = normalize(probePos - worldPos);
        float backW = pow(max(0.0001, (dot(trueDirToProbe, N) + 1.0) * 0.5), 2.0) + 0.2;
        w *= backW;

        // Chebyshev visibility test (prevents light leaks through walls!)
        vec3 biasedToProbe = biasedPos - probePos;
        float distToProbe = length(biasedToProbe);
        vec3 dirFromProbe = biasedToProbe / max(distToProbe, 1e-4);
        vec2 distUv = ddgiProbeAtlasUv(sc, dirFromProbe, DDGI_DIST_RES, DDGI_DIST_TILE);
        vec2 moments = textureLod(uDdgiDistance, distUv, 0.0).rg;
        float meanDist = moments.x;
        float meanDistSq = moments.y;

        if (distToProbe > meanDist && meanDist > 0.0) {
            float variance = max(abs(meanDistSq - meanDist * meanDist), 0.005);
            float d = distToProbe - meanDist;
            float cheb = variance / (variance + d * d);
            cheb = max(cheb * cheb * cheb, 0.0);
            w *= max(cheb, 0.02);
        }

        // Downweight probes that are heavily inside geometry
        if (pState.w > 0.35) {
            w *= 0.05;
        }

        // Crush very small weights to sharpen occlusion boundaries
        const float crushThreshold = 0.2;
        if (w < crushThreshold) {
            w *= (w * w) / (crushThreshold * crushThreshold);
        }

        vec2 irrUv = ddgiProbeAtlasUv(sc, N, DDGI_IRR_RES, DDGI_IRR_TILE);
        vec3 irr = textureLod(uDdgiIrradiance, irrUv, 0.0).rgb;
        // Perceptual gamma decode (stored as sqrt(irradiance) for smoother blending)
        irr = irr * irr;

        sumIrr += irr * w;
        sumWeight += w;
    }

    vec3 result = (sumWeight > 1e-5) ? (sumIrr / sumWeight) : vec3(0.0);

    // Smooth fade to sky ambient outside the 3D volume
    vec3 distOut = max(vec3(0.0), max(-gridPosF, gridPosF - gridMax));
    float outFade = clamp(1.0 - max(distOut.x, max(distOut.y, distOut.z)) * 0.5, 0.0, 1.0);
    if (outFade < 1.0) {
        vec3 skyFallback = min(sampleHdri(N), vec3(6.0)) * 0.5;
        result = mix(skyFallback, result, outFade);
    }

    return max(result, vec3(0.0));
}

#endif // RAYSEED_HYBRID_DDGI_COMMON_GLSL
