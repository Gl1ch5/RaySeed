#ifndef RAYSEED_GI_PROBE_GLSL
#define RAYSEED_GI_PROBE_GLSL

// RaySeed Low-Spec Hybrid — Baked Path-Traced L1 Spherical Harmonics Probe Volume
// Each probe is 64 bytes (4 x vec4) stored in binding 19:
//   shR = (c0, c1x, c1y, c1z)  // Red L1 SH radiance coefficients
//   shG = (c0, c1x, c1y, c1z)  // Green L1 SH radiance coefficients
//   shB = (c0, c1x, c1y, c1z)  // Blue L1 SH radiance coefficients
//   vis = (meanDist, meanDistSq, skyVis, sampleCountOrInvalid)  // sampleCount < 0 => inside geometry

struct GpuGiProbe {
    vec4 shR;
    vec4 shG;
    vec4 shB;
    vec4 vis;
};

layout(std430, binding = 19) buffer GiProbeBuffer {
    GpuGiProbe giProbes[];
};

// Project a directional radiance sample into L1 SH basis (unnormalized directional basis)
// Using standard orthonormal SH basis:
//   Y0  = 0.28209479 (1 / (2 * sqrt(pi)))
//   Y1x = 0.48860251 * d.x
//   Y1y = 0.48860251 * d.y
//   Y1z = 0.48860251 * d.z
vec4 shBasisL1(vec3 d) {
    return vec4(0.28209479, 0.48860251 * d.x, 0.48860251 * d.y, 0.48860251 * d.z);
}

// Evaluate cosine-convolved diffuse irradiance E(N) / PI (ready to multiply by albedo * kD)
// Ramamoorthi & Hanrahan L1 irradiance convolution: A0 = pi, A1 = 2*pi/3
// Divided by pi for Lambertian BRDF: A0/pi = 1.0, A1/pi = 2/3.
// With Y0 = 0.282095 and Y1 = 0.488603, evaluation vector is:
//   eval = vec4(0.28209479, 0.32573501 * N.x, 0.32573501 * N.y, 0.32573501 * N.z)
// Uses Zh-style non-negative clamping (Sloan / Geomerics) to prevent negative ringing.
float evalShChannelDiffuse(vec4 sh, vec3 N) {
    float c0 = sh.x * 0.28209479;
    vec3  c1 = sh.yzw * 0.32573501;
    float linearVal = c0 + dot(c1, N);
    // Geomerics non-linear zonal harmonics clamp avoids dark ringing on high-contrast bounce light
    float rLen = length(sh.yzw);
    if (c0 > 1e-5 && rLen > 1e-5) {
        float r0 = c0;
        float ratio = clamp(rLen / max(sh.x * 1.7320508, 1e-5), 0.0, 1.0);
        vec3 domDir = sh.yzw / rLen;
        float q = 0.5 * (1.0 + dot(domDir, N));
        float p = 1.0 + 2.0 * ratio;
        float a = (1.0 - ratio) / (1.0 + ratio);
        float nonLin = r0 * (ratio + (1.0 - ratio) * (p + 1.0) * pow(clamp(q, 0.0, 1.0), p));
        return max(mix(linearVal, nonLin, 0.5), 0.0);
    }
    return max(linearVal, 0.0);
}

vec3 evalProbeDiffuse(GpuGiProbe pr, vec3 N) {
    return vec3(
        evalShChannelDiffuse(pr.shR, N),
        evalShChannelDiffuse(pr.shG, N),
        evalShChannelDiffuse(pr.shB, N)
    );
}

// Evaluate directional glossy radiance in reflection direction R (higher L1 weight for directionality)
vec3 evalProbeDirectional(GpuGiProbe pr, vec3 R) {
    vec4 b = shBasisL1(R);
    return max(vec3(dot(pr.shR, b), dot(pr.shG, b), dot(pr.shB, b)), vec3(0.0));
}

int giProbeIndex(ivec3 c, ivec3 dims) {
    return (c.y * dims.z + c.z) * dims.x + c.x;
}

vec3 giProbeWorldPos(ivec3 c, vec3 gridMin, vec3 cellStep) {
    return gridMin + vec3(c) * cellStep;
}

// Trilinear Baked Path-Traced GI Lookup with Normal/View Bias + Smooth Backface + Chebyshev Visibility
void sampleBakedGiVolume(vec3 worldPos, vec3 N, vec3 V,
                         out vec3 outDiffuseGI, out vec3 outGlossyGI, out float outSkyVis) {
    ivec3 dims = ivec3(ubo.giGridDims_flags.xyz + 0.5);
    vec3 gridMin = ubo.giGridMin_bakePass.xyz;
    vec3 cellStep = max(ubo.giGridStep_raysPerProbe.xyz, vec3(0.05));

    // Surface bias prevents self-occlusion & thin-wall light leaking
    float minStep = min(cellStep.x, min(cellStep.y, cellStep.z));
    vec3 biasedPos = worldPos + (N * 0.22 + V * 0.12) * minStep;

    vec3 gridCoord = (biasedPos - gridMin) / cellStep;
    vec3 clampedCoord = clamp(gridCoord, vec3(0.0), vec3(dims - 1));
    ivec3 baseCell = clamp(ivec3(floor(clampedCoord)), ivec3(0), max(dims - 2, ivec3(0)));
    vec3 alpha = clamp(clampedCoord - vec3(baseCell), vec3(0.0), vec3(1.0));

    vec3 R = reflect(-V, N);
    vec3 sumDiff = vec3(0.0);
    vec3 sumSpec = vec3(0.0);
    float sumSky = 0.0;
    float sumW = 0.0;

    for (int i = 0; i < 8; ++i) {
        ivec3 off = ivec3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
        ivec3 c = min(baseCell + off, dims - 1);
        int idx = giProbeIndex(c, dims);
        GpuGiProbe pr = giProbes[idx];

        // Skip probes flagged as inside solid geometry or unbaked
        if (pr.vis.w <= 0.0) continue;

        vec3 trilinear = mix(1.0 - alpha, alpha, vec3(off));
        float wTri = trilinear.x * trilinear.y * trilinear.z;

        vec3 probePos = giProbeWorldPos(c, gridMin, cellStep);
        vec3 toProbe = probePos - worldPos;
        float dist = length(toProbe);
        vec3 dirToProbe = (dist > 1e-4) ? (toProbe / dist) : N;

        // Smooth backface weight (Majercik et al. DDGI)
        float wrap = (dot(dirToProbe, N) + 1.0) * 0.5;
        float wBack = wrap * wrap + 0.08;

        // Chebyshev upper bound visibility test (anti-light-leaking through walls)
        float meanD = pr.vis.x;
        float meanD2 = pr.vis.y;
        float wCheb = 1.0;
        if (dist > meanD && meanD > 0.01) {
            float variance = max(meanD2 - meanD * meanD, 0.04);
            float diffD = dist - meanD;
            wCheb = variance / (variance + diffD * diffD);
            // Crush weak tail weights to keep shadow edges crisp
            wCheb = max(wCheb * wCheb * wCheb, 0.02);
        }

        float w = max(wTri * wBack * wCheb, 1e-5);
        sumDiff += evalProbeDiffuse(pr, N) * w;
        sumSpec += evalProbeDirectional(pr, R) * w;
        sumSky  += clamp(pr.vis.z, 0.0, 1.0) * w;
        sumW    += w;
    }

    if (sumW > 1e-5) {
        float invW = 1.0 / sumW;
        outDiffuseGI = sumDiff * invW;
        outGlossyGI  = sumSpec * invW;
        outSkyVis    = clamp(sumSky * invW, 0.0, 1.0);
    } else {
        // Fallback outside probe grid or before first bake pass completes
        vec3 skyUp = min(sampleHdri(N), vec3(6.0)) * INV_PI;
        outDiffuseGI = skyUp * 0.75;
        outGlossyGI  = min(sampleHdri(R), vec3(8.0)) * 0.75;
        outSkyVis    = 0.85;
    }
}

#endif
