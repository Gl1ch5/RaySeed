#ifndef RAYSEED_COMMON_GLSL
#define RAYSEED_COMMON_GLSL
#ifdef AETHER_USE_HW_RT
#extension GL_EXT_ray_query : require
#endif

// RaySeed Engine — Minimal Pure Path Tracing Core Shader Library
// Supports Hardware RT (VK_KHR_ray_query) and Software Linear BVH fallback.

const float PI = 3.14159265359;
const float INV_PI = 0.31830988618;
const float MAX_DIST = 600.0;

struct GpuObject {
    vec4 pos_type;    // xyz = center, w = type (0=box, 1=sphere, 2=cylinder)
    vec4 size_param;  // xyz = halfExtents / radius, w = extra
    vec4 rot_matId;   // xyz = euler rad, w = matId
    vec4 anim_flags;  // x = animType, y = animSpeed, z = animAmp, w = solid
};

struct GpuMaterial {
    vec4 albedo_metallic;    // rgb = base albedo, w = metallic
    vec4 emissive_strength;  // rgb = emissive, w = emissiveIntensity
    vec4 pbr_params;         // x = roughness, y = clearcoat, z = transmission(glass), w = detailId
};

struct GpuLight {
    vec4 pos_radius;
    vec4 color_intensity;
    vec4 dir_type;
    vec4 extra;
};

layout(std140, binding = 0) uniform SceneUBO {
    vec4 camPos_fov;          // xyz = pos, w = tanHalfFov
    vec4 camRight_aspect;     // xyz = right (with roll), w = aspect
    vec4 camUp_time;          // xyz = up (with roll), w = time
    vec4 camForward_frame;    // xyz = forward, w = frameIndex
    mat4 prevViewProj;
    mat4 currViewProj;        // Unjittered current ViewProj for exact MotionVectors
    vec4 sunDir_intensity;    // xyz = sunDir, w = sunIntensity
    vec4 sunColor_fogDensity; // rgb = sunColor, w = fogDensity
    vec4 skyTop_giStrength;   // x = hdriYaw, y = jitterX, z = jitterY, w = giStrength
    vec4 skyHorizon_reflStr;  // x = displayW, y = displayH, z = flags (bit0=useDlss), w = reflStrength
    vec4 renderParams;        // x = renderW, y = renderH, z = objCount, w = lightCount
    vec4 flags;               // x = debugMode, y = ptSpp, z = aoStrength, w = exposure
    vec4 postParams;          // x = bloom, y = ptBounces, z = hdriExposure, w = temporalAlpha
    vec4 colorParams;         // x = toneMapMode, y = manualEV, z = autoExpEnabled, w = lutIntensity
    vec4 autoExpParams;       // x = adaptSpeedUp, y = adaptSpeedDown, z = minEV, w = maxEV
    vec4 extraParams;         // x = dt, y = targetLum, z = lutSize, w = infiniteGround (0/1)
    vec4 worldParams;         // x = maxTraceDist, y = groundProtoId (20..25), z = sunSpecScale, w = hazeDensity
    vec4 skyProcParams;       // x = skyMode (0=hdri,1=procedural), y = turbidity, z = sunElevRad, w = sunAzimRad
    vec4 jitterParams;        // xy = jitterCurr (px), zw = jitterPrev (px)
    mat4 latewarpReproj;      // delta reprojection matrix for Frame Warp / Latewarp
} ubo;

layout(std430, binding = 1) readonly buffer ObjectBuffer   { GpuObject   objects[];   };
layout(std430, binding = 2) readonly buffer MaterialBuffer { GpuMaterial materials[]; };
layout(std430, binding = 3) readonly buffer LightBuffer    { GpuLight    lights[];    };

layout(binding = 16) uniform sampler2D uHdriMap;
layout(binding = 25) uniform sampler2DArray uPbrAlbedo;
layout(binding = 26) uniform sampler2DArray uPbrNormal;
layout(binding = 27) uniform sampler2DArray uPbrRough;

struct GpuBvhNode {
    vec4 aabbMin_leftFirst;
    vec4 aabbMax_primCount;
};
layout(std430, binding = 28) readonly buffer BvhBuffer { GpuBvhNode bvhNodes[]; };

#ifdef AETHER_USE_HW_RT
layout(binding = 34) uniform accelerationStructureEXT topLevelAS;
layout(std430, binding = 35) readonly buffer RtNormalBuffer { vec4 rtTriNormals[]; };
#endif

layout(std430, binding = 36) buffer AutoExpBuffer {
    float adaptedExposure;
    float avgLuminance;
    float pad0;
    float pad1;
} autoExp;
layout(binding = 37) uniform sampler3D uLut3D;
layout(std430, binding = 38) readonly buffer MeshVertBuffer   { vec4 meshVerts[]; };
layout(std430, binding = 39) readonly buffer MeshNormalBuffer { vec4 meshNormals[]; };
layout(std430, binding = 40) readonly buffer MeshUvBuffer     { vec4 meshUvs[]; };
layout(std430, binding = 41) readonly buffer MeshIndexBuffer  { uint meshIndices[]; };
layout(std430, binding = 42) readonly buffer ObjMotionBuffer  { mat4 objPrevFromCurr[]; };

struct HitInfo {
    float t;
    vec3  normal;
    int   matId; // -1 = sky, -2 = infinite ground, >=0 = materials[matId]
    int   objId;
};

int safeMatId(int mid) {
    int maxIdx = max(int(materials.length()) - 1, 0);
    return clamp(mid, 0, maxIdx);
}

// ---------------- Fast Math / RNG / Noise ----------------
uint hashU32(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float rand01(inout uint seed) {
    seed = hashU32(seed);
    return float(seed & 0x00FFFFFFu) / 16777216.0;
}

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float valueNoise2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm2(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 4; ++i) {
        v += a * valueNoise2(p);
        p = rot * p * 2.03 + vec2(13.1, 7.7);
        a *= 0.5;
    }
    return v;
}

// ---------------- Procedural Physical Sky (Nishita-style) & HDRI Sky ----------------
vec3 sampleProceduralSky(vec3 d) {
    vec3 sunDir = normalize(ubo.sunDir_intensity.xyz);
    float turb = clamp(ubo.skyProcParams.y, 1.0, 10.0);
    float sunEl = clamp(sunDir.y, -0.15, 1.0);
    float viewY = max(d.y, 0.001);

    // Optical air mass (Kasten-Young approximation)
    float mView = 1.0 / (viewY + 0.15 * pow(max(viewY * 90.0 + 3.885, 0.5), -1.253));
    float mSun  = 1.0 / (max(sunEl, 0.02) + 0.15 * pow(max(max(sunEl, 0.02) * 90.0 + 3.885, 0.5), -1.253));

    // Rayleigh & Mie scattering coefficients
    vec3 betaR = vec3(5.8e-3, 1.35e-2, 3.31e-2);
    vec3 betaM = vec3(2.1e-3) * (0.45 + 0.55 * turb);

    float cosTheta = dot(d, sunDir);
    float phaseR = (3.0 / (16.0 * PI)) * (1.0 + cosTheta * cosTheta);
    float g = clamp(0.72 + 0.02 * turb, 0.65, 0.88);
    float g2 = g * g;
    float phaseM = (1.0 / (4.0 * PI)) * ((1.0 - g2) / pow(max(1.0 + g2 - 2.0 * g * cosTheta, 0.001), 1.5));

    vec3 tauView = exp(-(betaR * 12.0 + betaM * 4.0) * mView);
    vec3 tauSun  = exp(-(betaR * 6.0  + betaM * 2.5) * mSun);
    vec3 scatter = (betaR * 12.0 * phaseR + betaM * 4.0 * phaseM) / max(betaR * 12.0 + betaM * 4.0, vec3(1e-4));
    vec3 sky = scatter * (1.0 - tauView) * tauSun * 18.0;

    // Zenith tint & sunset/twilight warm horizon gradient
    float horizon = pow(1.0 - clamp(d.y, 0.0, 1.0), 4.0);
    vec3 zenithCol = mix(vec3(0.06, 0.14, 0.34), vec3(0.14, 0.34, 0.72), clamp(sunEl * 2.2 + 0.15, 0.0, 1.0));
    vec3 horizCol  = mix(vec3(0.85, 0.42, 0.22), vec3(0.55, 0.68, 0.86), clamp(sunEl * 2.5, 0.0, 1.0));
    sky += mix(zenithCol, horizCol, horizon) * (0.45 + 0.55 * clamp(sunEl * 2.0 + 0.2, 0.05, 1.0));

    // Soft solar disc + aureole
    float sunDisc = smoothstep(0.99945, 0.99985, cosTheta);
    float sunGlow = pow(max(cosTheta, 0.0), 64.0) * (0.25 + 0.08 * turb);
    vec3 sunCol = ubo.sunColor_fogDensity.rgb * tauSun;
    sky += sunCol * (sunGlow + sunDisc * 24.0) * clamp(sunEl * 5.0 + 0.2, 0.0, 1.0);

    // Lower hemisphere ground bounce
    if (d.y < 0.0) {
        vec3 groundAlb = vec3(0.16, 0.16, 0.17) * max(sunEl + 0.15, 0.05);
        sky = mix(horizCol * 0.35, groundAlb, clamp(-d.y * 4.0, 0.0, 1.0));
    }
    return max(sky, vec3(0.0)) * ubo.postParams.z;
}

vec3 sampleHdri(vec3 dir) {
    vec3 d = normalize(dir);
    vec3 skyCol;
    if (ubo.skyProcParams.x > 0.5) {
        skyCol = sampleProceduralSky(d);
    } else {
        float yaw = ubo.skyTop_giStrength.x;
        float cy = cos(yaw), sy = sin(yaw);
        vec3 rd = vec3(d.x * cy - d.z * sy, d.y, d.x * sy + d.z * cy);
        float u = atan(rd.x, -rd.z) * (0.5 * INV_PI) + 0.5;
        float v = acos(clamp(rd.y, -1.0, 1.0)) * INV_PI;
        vec3 hdr = textureLod(uHdriMap, vec2(u, v), 0.0).rgb;
        skyCol = max(hdr, vec3(0.0)) * ubo.postParams.z;
    }
    #include "hook_sky.glsl"
    return max(skyCol, vec3(0.0));
}

// ---------------- Orthonormal Basis & BRDF ----------------
void buildBasis(vec3 n, out vec3 t, out vec3 b) {
    vec3 up = abs(n.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    t = normalize(cross(up, n));
    b = cross(n, t);
}

vec3 fresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

float distributionGGX(vec3 N, vec3 H, float rough) {
    float a = max(rough * rough, 0.002);
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-6);
}

float geometrySchlickGGX(float NdotV, float rough) {
    float r = rough + 1.0;
    float k = (r * r) * 0.125;
    return NdotV / max(NdotV * (1.0 - k) + k, 1e-6);
}

float geometrySmith(vec3 N, vec3 V, vec3 L, float rough) {
    return geometrySchlickGGX(max(dot(N, V), 0.0), rough) * geometrySchlickGGX(max(dot(N, L), 0.0), rough);
}

mat3 eulerToMat3(vec3 r) {
    float cx = cos(r.x), sx = sin(r.x);
    float cy = cos(r.y), sy = sin(r.y);
    float cz = cos(r.z), sz = sin(r.z);
    // GLSL mat3 constructor takes columns; matches C++ Rz * Ry * Rx in scene.hpp & rt_accel.hpp
    mat3 rx = mat3(1.0, 0.0, 0.0,  0.0, cx, sx,   0.0, -sx, cx);
    mat3 ry = mat3(cy, 0.0, -sy,   0.0, 1.0, 0.0, sy, 0.0, cy);
    mat3 rz = mat3(cz, sz, 0.0,    -sz, cz, 0.0,  0.0, 0.0, 1.0);
    return rz * ry * rx;
}

// ---------------- Analytical Primitives & BVH ----------------
float intersectAabbFast(vec3 ro, vec3 invRd, vec3 bMin, vec3 bMax, float maxT) {
    vec3 t0 = (bMin - ro) * invRd;
    vec3 t1 = (bMax - ro) * invRd;
    vec3 tmin = min(t0, t1);
    vec3 tmax = max(t0, t1);
    float tNear = max(max(tmin.x, tmin.y), tmin.z);
    float tFar  = min(min(tmax.x, tmax.y), tmax.z);
    if (tFar < max(tNear, 0.0005) || tNear > maxT) return 1e30;
    return max(tNear, 0.0);
}

bool intersectAABB(vec3 ro, vec3 invRd, vec3 bMin, vec3 bMax, float tMax, out float tHit, out vec3 nHit) {
    vec3 t0 = (bMin - ro) * invRd;
    vec3 t1 = (bMax - ro) * invRd;
    vec3 tminV = min(t0, t1);
    vec3 tmaxV = max(t0, t1);
    float tNear = max(max(tminV.x, tminV.y), tminV.z);
    float tFar  = min(min(tmaxV.x, tmaxV.y), tmaxV.z);
    if (tFar < max(tNear, 0.0005) || tNear > tMax) return false;
    bool hitNear = (tNear > 0.0005);
    tHit = hitNear ? tNear : tFar;
    if (tHit > tMax) return false;
    if (hitNear) {
        vec3 s = step(tminV.yzx, tminV.xyz) * step(tminV.zxy, tminV.xyz);
        nHit = -sign(invRd) * s;
    } else {
        vec3 s = step(tmaxV.xyz, tmaxV.yzx) * step(tmaxV.xyz, tmaxV.zxy);
        nHit = sign(invRd) * s;
    }
    return true;
}

bool intersectSphere(vec3 ro, vec3 rd, vec3 center, float rad, float tMax, out float tHit, out vec3 nHit) {
    vec3 oc = ro - center;
    float b = dot(oc, rd);
    float c = dot(oc, oc) - rad * rad;
    float h = b * b - c;
    if (h < 0.0) return false;
    h = sqrt(h);
    float t = -b - h;
    if (t < 0.0005) t = -b + h;
    if (t < 0.0005 || t > tMax) return false;
    tHit = t;
    nHit = normalize((ro + rd * t) - center);
    return true;
}

bool intersectCylinderY(vec3 ro, vec3 rd, vec3 center, float rad, float halfH, float tMax, out float tHit, out vec3 nHit) {
    vec3 oc = ro - center;
    float a = rd.x * rd.x + rd.z * rd.z;
    float b = oc.x * rd.x + oc.z * rd.z;
    float c = oc.x * oc.x + oc.z * oc.z - rad * rad;
    float bestT = tMax;
    vec3 bestN = vec3(0.0, 1.0, 0.0);
    bool hit = false;
    if (a > 1e-6) {
        float disc = b * b - a * c;
        if (disc >= 0.0) {
            float s = sqrt(disc);
            float roots[2] = float[2]((-b - s) / a, (-b + s) / a);
            for (int ri = 0; ri < 2; ++ri) {
                float t = roots[ri];
                if (t > 0.0005 && t < bestT) {
                    float y = oc.y + rd.y * t;
                    if (abs(y) <= halfH) {
                        bestT = t;
                        vec3 p = oc + rd * t;
                        bestN = normalize(vec3(p.x, 0.0, p.z));
                        hit = true;
                        break;
                    }
                }
            }
        }
    }
    if (abs(rd.y) > 1e-6) {
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            float capY = float(sgn) * halfH;
            float t = (capY - oc.y) / rd.y;
            if (t > 0.0005 && t < bestT) {
                vec2 xz = oc.xz + rd.xz * t;
                if (dot(xz, xz) <= rad * rad) {
                    bestT = t;
                    bestN = vec3(0.0, float(sgn), 0.0);
                    hit = true;
                }
            }
        }
    }
    if (!hit) return false;
    tHit = bestT;
    nHit = bestN;
    return true;
}

bool intersectMeshLocal(vec3 lro, vec3 lrd, int triOff, int triCount, float tMax, out float tHit, out vec3 nHit, out int hitMatId) {
    bool hit = false;
    float bestT = tMax;
    vec3 bestN = vec3(0.0, 1.0, 0.0);
    int bestMat = -1;
    for (int t = 0; t < triCount; ++t) {
        int base = (triOff + t) * 3;
        uint i0 = meshIndices[base + 0];
        uint i1 = meshIndices[base + 1];
        uint i2 = meshIndices[base + 2];
        vec3 v0 = meshVerts[i0].xyz;
        vec3 v1 = meshVerts[i1].xyz;
        vec3 v2 = meshVerts[i2].xyz;
        vec3 e1 = v1 - v0;
        vec3 e2 = v2 - v0;
        vec3 pvec = cross(lrd, e2);
        float det = dot(e1, pvec);
        if (abs(det) < 1e-7) continue;
        float invDet = 1.0 / det;
        vec3 tvec = lro - v0;
        float u = dot(tvec, pvec) * invDet;
        if (u < 0.0 || u > 1.0) continue;
        vec3 qvec = cross(tvec, e1);
        float v = dot(lrd, qvec) * invDet;
        if (v < 0.0 || (u + v) > 1.0) continue;
        float dist = dot(e2, qvec) * invDet;
        if (dist > 0.0005 && dist < bestT) {
            bestT = dist;
            float w = 1.0 - u - v;
            vec3 n0 = meshNormals[i0].xyz;
            vec3 n1 = meshNormals[i1].xyz;
            vec3 n2 = meshNormals[i2].xyz;
            vec3 nn = n0 * w + n1 * u + n2 * v;
            float nl = length(nn);
            bestN = (nl > 1e-5) ? (nn / nl) : normalize(cross(e1, e2));
            bestMat = int(floor(meshNormals[i0].w + 0.5));
            hit = true;
        }
    }
    if (!hit) return false;
    tHit = bestT;
    nHit = bestN;
    hitMatId = bestMat;
    return true;
}

#ifdef AETHER_USE_HW_RT
HitInfo traceSceneEx(vec3 ro, vec3 rd, float maxT, bool skipGlass) {
    HitInfo best;
    best.t = maxT;
    best.normal = vec3(0.0, 1.0, 0.0);
    best.matId = -1;
    best.objId = -1;

    uint cullMask = skipGlass ? 0x01u : 0xFFu;
    rayQueryEXT rq;
    rayQueryInitializeEXT(rq, topLevelAS, gl_RayFlagsOpaqueEXT, cullMask, ro, 0.0008, rd, maxT);
    while (rayQueryProceedEXT(rq)) {}

    if (rayQueryGetIntersectionTypeEXT(rq, true) == gl_RayQueryCommittedIntersectionTriangleEXT) {
        best.t = rayQueryGetIntersectionTEXT(rq, true);
        uint customIdx = rayQueryGetIntersectionInstanceCustomIndexEXT(rq, true);
        bool isMesh = (customIdx & 0x800000u) != 0u;
        int objIdx = int(customIdx & 0x007FFFFFu);
        int primIdx = rayQueryGetIntersectionPrimitiveIndexEXT(rq, true);
        vec2 bary = rayQueryGetIntersectionBarycentricsEXT(rq, true);
        float b0 = 1.0 - bary.x - bary.y;

        GpuObject o = objects[objIdx];
        best.objId = objIdx;
        int instMat = int(floor(o.rot_matId.w + 0.5));
        best.matId = safeMatId(instMat);
        int pType = int(o.pos_type.w + 0.5);
        vec3 localN;
        if (isMesh || pType == 3) {
            int triOff = int(o.anim_flags.x + 0.5);
            int idxBase = (triOff + primIdx) * 3;
            uint i0 = meshIndices[idxBase + 0];
            uint i1 = meshIndices[idxBase + 1];
            uint i2 = meshIndices[idxBase + 2];
            vec3 n0 = meshNormals[i0].xyz;
            vec3 n1 = meshNormals[i1].xyz;
            vec3 n2 = meshNormals[i2].xyz;
            vec3 nn = n0 * b0 + n1 * bary.x + n2 * bary.y;
            float nl = length(nn);
            localN = (nl > 1e-5) ? (nn / nl) : vec3(0.0, 1.0, 0.0);
            if (instMat < 0) {
                int primMat = int(floor(meshNormals[i0].w + 0.5));
                if (primMat >= 0) best.matId = safeMatId(primMat);
            }
        } else {
            int triBase = (pType == 0) ? 0 : ((pType == 1) ? 12 : 972);
            int baseIdx = (triBase + primIdx) * 3;
            vec3 n0 = rtTriNormals[baseIdx + 0].xyz;
            vec3 n1 = rtTriNormals[baseIdx + 1].xyz;
            vec3 n2 = rtTriNormals[baseIdx + 2].xyz;
            localN = normalize(n0 * b0 + n1 * bary.x + n2 * bary.y);
        }

        mat4x3 w2o = rayQueryGetIntersectionWorldToObjectEXT(rq, true);
        vec3 worldN = vec3(
            w2o[0][0] * localN.x + w2o[0][1] * localN.y + w2o[0][2] * localN.z,
            w2o[1][0] * localN.x + w2o[1][1] * localN.y + w2o[1][2] * localN.z,
            w2o[2][0] * localN.x + w2o[2][1] * localN.y + w2o[2][2] * localN.z
        );
        best.normal = normalize(worldN);
    }

    if (ubo.extraParams.w > 0.5 && abs(rd.y) > 1e-6) {
        float tg = -ro.y / rd.y;
        if (tg > 0.001 && tg < best.t) {
            best.t = tg;
            best.normal = vec3(0.0, rd.y < 0.0 ? 1.0 : -1.0, 0.0);
            best.matId = -2;
            best.objId = -2;
        }
    }
    return best;
}

bool traceShadow(vec3 ro, vec3 rd, float maxT) {
    if (ubo.extraParams.w > 0.5 && rd.y < -1e-5 && ro.y > 0.002) {
        float tg = -ro.y / rd.y;
        if (tg > 0.001 && tg < maxT) return true;
    }
    rayQueryEXT rq;
    rayQueryInitializeEXT(rq, topLevelAS,
        gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT | gl_RayFlagsSkipClosestHitShaderEXT,
        0x01u, ro, 0.0012, rd, maxT);
    while (rayQueryProceedEXT(rq)) {}
    return rayQueryGetIntersectionTypeEXT(rq, true) != gl_RayQueryCommittedIntersectionNoneEXT;
}
#else
HitInfo traceSceneEx(vec3 ro, vec3 rd, float maxT, bool skipGlass) {
    HitInfo best;
    best.t = maxT;
    best.normal = vec3(0.0, 1.0, 0.0);
    best.matId = -1;
    best.objId = -1;

    int count = int(ubo.renderParams.z);
    if (count > 0) {
        vec3 safeRd = vec3(
            abs(rd.x) < 1e-6 ? 1e-6 : rd.x,
            abs(rd.y) < 1e-6 ? 1e-6 : rd.y,
            abs(rd.z) < 1e-6 ? 1e-6 : rd.z
        );
        vec3 invRd = 1.0 / safeRd;

        int stack[32];
        int sp = 0;
        if (intersectAabbFast(ro, invRd, bvhNodes[0].aabbMin_leftFirst.xyz, bvhNodes[0].aabbMax_primCount.xyz, best.t) < 1e29) {
            stack[sp++] = 0;
        }
        while (sp > 0) {
            int nodeIdx = stack[--sp];
            GpuBvhNode node = bvhNodes[nodeIdx];
            int primCount = int(node.aabbMax_primCount.w + 0.5);
            if (primCount > 0) {
                int firstPrim = int(node.aabbMin_leftFirst.w + 0.5);
                for (int k = 0; k < primCount; ++k) {
                    int i = firstPrim + k;
                    GpuObject o = objects[i];
                    int instMat = int(floor(o.rot_matId.w + 0.5));
                    int mid = safeMatId(instMat);
                    if (skipGlass && instMat >= 0 && materials[mid].pbr_params.z > 0.5) continue;

                    int pType = int(o.pos_type.w + 0.5);
                    vec3 pos = o.pos_type.xyz;
                    vec3 sz = o.size_param.xyz;
                    float tHit; vec3 nHit; bool ok = false;
                    if (pType == 0) {
                        vec3 rot = o.rot_matId.xyz;
                        if (dot(rot, rot) < 1e-6) {
                            ok = intersectAABB(ro, invRd, pos - sz, pos + sz, best.t, tHit, nHit);
                        } else {
                            mat3 m = eulerToMat3(rot);
                            mat3 invM = transpose(m);
                            vec3 lro = invM * (ro - pos);
                            vec3 lrd = invM * rd;
                            vec3 lSafe = vec3(abs(lrd.x) < 1e-6 ? 1e-6 : lrd.x,
                                              abs(lrd.y) < 1e-6 ? 1e-6 : lrd.y,
                                              abs(lrd.z) < 1e-6 ? 1e-6 : lrd.z);
                            ok = intersectAABB(lro, 1.0 / lSafe, -sz, sz, best.t, tHit, nHit);
                            if (ok) nHit = normalize(m * nHit);
                        }
                    } else if (pType == 1) {
                        ok = intersectSphere(ro, rd, pos, sz.x, best.t, tHit, nHit);
                    } else if (pType == 2) {
                        vec3 rot = o.rot_matId.xyz;
                        if (dot(rot, rot) < 1e-6) {
                            ok = intersectCylinderY(ro, rd, pos, sz.x, sz.y, best.t, tHit, nHit);
                        } else {
                            mat3 m = eulerToMat3(rot);
                            mat3 invM = transpose(m);
                            vec3 lro = invM * (ro - pos);
                            vec3 lrd = invM * rd;
                            ok = intersectCylinderY(lro, lrd, vec3(0.0), sz.x, sz.y, best.t, tHit, nHit);
                            if (ok) nHit = normalize(m * nHit);
                        }
                    } else if (pType == 3) {
                        int triOff = int(o.anim_flags.x + 0.5);
                        int triCnt = int(o.anim_flags.y + 0.5);
                        if (triCnt > 0) {
                            mat3 m = eulerToMat3(o.rot_matId.xyz);
                            mat3 invM = transpose(m);
                            vec3 invSc = 1.0 / max(abs(sz), vec3(1e-5));
                            vec3 lro = (invM * (ro - pos)) * invSc;
                            vec3 lrd = (invM * rd) * invSc;
                            int meshMatId = -1;
                            ok = intersectMeshLocal(lro, lrd, triOff, triCnt, best.t, tHit, nHit, meshMatId);
                            if (ok) {
                                nHit = normalize(m * (nHit * invSc));
                                if (instMat < 0 && meshMatId >= 0) mid = safeMatId(meshMatId);
                            }
                        }
                    }
                    if (ok && tHit < best.t) {
                        best.t = tHit;
                        best.normal = nHit;
                        best.matId = mid;
                        best.objId = i;
                    }
                }
            } else {
                int leftIdx = nodeIdx + 1;
                int rightIdx = int(node.aabbMin_leftFirst.w + 0.5);
                float tL = intersectAabbFast(ro, invRd, bvhNodes[leftIdx].aabbMin_leftFirst.xyz, bvhNodes[leftIdx].aabbMax_primCount.xyz, best.t);
                float tR = intersectAabbFast(ro, invRd, bvhNodes[rightIdx].aabbMin_leftFirst.xyz, bvhNodes[rightIdx].aabbMax_primCount.xyz, best.t);
                if (tL < 1e29 && tR < 1e29) {
                    if (tL < tR) { if (sp < 30) { stack[sp++] = rightIdx; stack[sp++] = leftIdx; } }
                    else         { if (sp < 30) { stack[sp++] = leftIdx;  stack[sp++] = rightIdx; } }
                } else if (tL < 1e29) { if (sp < 31) stack[sp++] = leftIdx; }
                  else if (tR < 1e29) { if (sp < 31) stack[sp++] = rightIdx; }
            }
        }
    }
    if (ubo.extraParams.w > 0.5 && abs(rd.y) > 1e-6) {
        float tg = -ro.y / rd.y;
        if (tg > 0.001 && tg < best.t) {
            best.t = tg;
            best.normal = vec3(0.0, rd.y < 0.0 ? 1.0 : -1.0, 0.0);
            best.matId = -2;
            best.objId = -2;
        }
    }
    return best;
}

bool traceShadow(vec3 ro, vec3 rd, float maxT) {
    if (ubo.extraParams.w > 0.5 && rd.y < -1e-5 && ro.y > 0.002) {
        float tg = -ro.y / rd.y;
        if (tg > 0.001 && tg < maxT) return true;
    }
    int count = int(ubo.renderParams.z);
    if (count <= 0) return false;
    vec3 safeRd = vec3(
        abs(rd.x) < 1e-6 ? 1e-6 : rd.x,
        abs(rd.y) < 1e-6 ? 1e-6 : rd.y,
        abs(rd.z) < 1e-6 ? 1e-6 : rd.z
    );
    vec3 invRd = 1.0 / safeRd;
    int stack[32];
    int sp = 0;
    if (intersectAabbFast(ro, invRd, bvhNodes[0].aabbMin_leftFirst.xyz, bvhNodes[0].aabbMax_primCount.xyz, maxT) < 1e29) {
        stack[sp++] = 0;
    }
    while (sp > 0) {
        int nodeIdx = stack[--sp];
        GpuBvhNode node = bvhNodes[nodeIdx];
        int primCount = int(node.aabbMax_primCount.w + 0.5);
        if (primCount > 0) {
            int firstPrim = int(node.aabbMin_leftFirst.w + 0.5);
            for (int k = 0; k < primCount; ++k) {
                GpuObject o = objects[firstPrim + k];
                int mid = safeMatId(int(o.rot_matId.w + 0.5));
                if (materials[mid].pbr_params.z > 0.5) continue;
                int pType = int(o.pos_type.w + 0.5);
                vec3 pos = o.pos_type.xyz;
                vec3 sz = o.size_param.xyz;
                float tHit; vec3 nHit; bool ok = false;
                if (pType == 0) {
                    vec3 rot = o.rot_matId.xyz;
                    if (dot(rot, rot) < 1e-6) {
                        ok = intersectAABB(ro, invRd, pos - sz, pos + sz, maxT, tHit, nHit);
                    } else {
                        mat3 m = eulerToMat3(rot);
                        mat3 invM = transpose(m);
                        vec3 lro = invM * (ro - pos);
                        vec3 lrd = invM * rd;
                        vec3 lSafe = vec3(abs(lrd.x) < 1e-6 ? 1e-6 : lrd.x,
                                          abs(lrd.y) < 1e-6 ? 1e-6 : lrd.y,
                                          abs(lrd.z) < 1e-6 ? 1e-6 : lrd.z);
                        ok = intersectAABB(lro, 1.0 / lSafe, -sz, sz, maxT, tHit, nHit);
                    }
                } else if (pType == 1) {
                    ok = intersectSphere(ro, rd, pos, sz.x, maxT, tHit, nHit);
                } else if (pType == 2) {
                    vec3 rot = o.rot_matId.xyz;
                    if (dot(rot, rot) < 1e-6) {
                        ok = intersectCylinderY(ro, rd, pos, sz.x, sz.y, maxT, tHit, nHit);
                    } else {
                        mat3 m = eulerToMat3(rot);
                        mat3 invM = transpose(m);
                        vec3 lro = invM * (ro - pos);
                        vec3 lrd = invM * rd;
                        ok = intersectCylinderY(lro, lrd, vec3(0.0), sz.x, sz.y, maxT, tHit, nHit);
                    }
                } else if (pType == 3) {
                    int triOff = int(o.anim_flags.x + 0.5);
                    int triCnt = int(o.anim_flags.y + 0.5);
                    if (triCnt > 0) {
                        mat3 m = eulerToMat3(o.rot_matId.xyz);
                        mat3 invM = transpose(m);
                        vec3 invSc = 1.0 / max(abs(sz), vec3(1e-5));
                        vec3 lro = (invM * (ro - pos)) * invSc;
                        vec3 lrd = (invM * rd) * invSc;
                        int dummyMat = -1;
                        ok = intersectMeshLocal(lro, lrd, triOff, triCnt, maxT, tHit, nHit, dummyMat);
                    }
                }
                if (ok) return true;
            }
        } else {
            int leftIdx = nodeIdx + 1;
            int rightIdx = int(node.aabbMin_leftFirst.w + 0.5);
            if (intersectAabbFast(ro, invRd, bvhNodes[leftIdx].aabbMin_leftFirst.xyz, bvhNodes[leftIdx].aabbMax_primCount.xyz, maxT) < 1e29 && sp < 31) stack[sp++] = leftIdx;
            if (intersectAabbFast(ro, invRd, bvhNodes[rightIdx].aabbMin_leftFirst.xyz, bvhNodes[rightIdx].aabbMax_primCount.xyz, maxT) < 1e29 && sp < 31) stack[sp++] = rightIdx;
        }
    }
    return false;
}
#endif

HitInfo traceScene(vec3 ro, vec3 rd, float maxT) {
    return traceSceneEx(ro, rd, maxT, false);
}

// =========================================================================
// Clean Unreal Engine 5-Style Prototype PBR Pack (detailId 20..25)
//   - Calm, smooth matte architectural base colors (zero busy clutter!)
//   - Razor-thin 1.0m metallic hairline grid lines (metallic=0.92, rough=0.16)
//     that softly catch crisp sun specular & HDR sky glints!
//   - Whisper-subtle 0.5m secondary grid + gentle chamfered seam normal
//   - Analytic pixel-footprint AA: zero moire from 1 cm to the horizon
// =========================================================================
void evalPrototypePbr(int variant, vec3 p, inout vec3 n, float dist,
                      out vec3 albedo, out float rough, out float metallic) {
    vec3 geomN = normalize(n);
    vec2 uv;
    vec3 T, B;
    if (abs(geomN.y) > 0.6) {
        uv = p.xz;
        T = vec3(1.0, 0.0, 0.0);
        B = vec3(0.0, 0.0, geomN.y > 0.0 ? 1.0 : -1.0);
    } else if (abs(geomN.x) > 0.6) {
        uv = p.zy;
        T = vec3(0.0, 0.0, geomN.x > 0.0 ? -1.0 : 1.0);
        B = vec3(0.0, 1.0, 0.0);
    } else {
        uv = p.xy;
        T = vec3(geomN.z > 0.0 ? 1.0 : -1.0, 0.0, 0.0);
        B = vec3(0.0, 1.0, 0.0);
    }

    // Exact linear-space UE5-inspired solid palettes
    vec3 baseCol, lineMaj, lineMin;
    float baseRough = 0.78;
    if (variant == 1) {
        // proto_dark (21) — UE5 Mid/Dark Architectural Grey (walls, ramps, cylinders)
        baseCol = vec3(0.115, 0.118, 0.124);
        lineMaj = vec3(0.46,  0.49,  0.54);
        lineMin = vec3(0.175, 0.180, 0.190);
        baseRough = 0.82;
    } else if (variant == 2) {
        // proto_blue (22) — Signature UE5 Interactive Prototype Blue
        baseCol = vec3(0.012, 0.155, 0.72);
        lineMaj = vec3(0.36,  0.64,  1.00);
        lineMin = vec3(0.030, 0.23,  0.80);
        baseRough = 0.74;
    } else if (variant == 3) {
        // proto_orange (23) — Clean Safety Orange
        baseCol = vec3(0.70,  0.145, 0.020);
        lineMaj = vec3(0.95,  0.64,  0.40);
        lineMin = vec3(0.56,  0.115, 0.016);
        baseRough = 0.76;
    } else if (variant == 4) {
        // proto_green (24) — Calm Level-Design Emerald Green
        baseCol = vec3(0.032, 0.34,  0.125);
        lineMaj = vec3(0.42,  0.82,  0.54);
        lineMin = vec3(0.022, 0.26,  0.095);
        baseRough = 0.76;
    } else if (variant == 5) {
        // proto_yellow (25) — Clean Prototype Amber/Yellow
        baseCol = vec3(0.78,  0.48,  0.022);
        lineMaj = vec3(1.00,  0.84,  0.34);
        lineMin = vec3(0.62,  0.36,  0.018);
        baseRough = 0.74;
    } else {
        // proto_light (20, default) — Classic UE5 Clean Light Grey Floor
        baseCol = vec3(0.55,  0.55,  0.54);
        lineMaj = vec3(0.30,  0.32,  0.36);
        lineMin = vec3(0.44,  0.44,  0.45);
        baseRough = 0.80;
    }

    // Analytic world-space pixel footprint for silky-smooth zero-moire AA
    float pxWorld = clamp(dist * ubo.camPos_fov.w / max(ubo.renderParams.y * 0.5, 1.0), 0.0008, 0.28);
    float aa = pxWorld * 1.10;

    // Tiny calm micro-variation so large matte surfaces still feel softly physical
    float micro = (valueNoise2(uv * 3.5) * 0.6 + valueNoise2(uv * 16.0) * 0.4) - 0.5;
    float microFade = 1.0 - smoothstep(10.0, 50.0, dist);

    // 1.0m major hairline metallic grid inlay
    vec2 f1 = fract(uv);
    float d1 = min(min(f1.x, 1.0 - f1.x), min(f1.y, 1.0 - f1.y));
    float majFade = 1.0 - smoothstep(0.14, 0.34, pxWorld);
    float lineWidth1 = max(0.0085, pxWorld * 0.70);
    float majorLine = (1.0 - smoothstep(lineWidth1 * 0.55, lineWidth1 + aa, d1)) * majFade;

    // 0.5m whisper-subtle secondary hairline
    vec2 f2 = abs(f1 - 0.5);
    float d2 = min(f2.x, f2.y);
    float minFade = 1.0 - smoothstep(0.032, 0.095, pxWorld);
    float minorLine = (1.0 - smoothstep(0.0032, 0.0068 + aa, d2)) * (1.0 - majorLine) * minFade;

    // Clean matte color + delicate metallic inlay contrast
    vec3 alb = baseCol * (1.0 + micro * 0.035 * microFade);
    alb = mix(alb, lineMin, minorLine * 0.52);
    alb = mix(alb, lineMaj, majorLine * 0.90);

    // Signature PBR contrast: calm smooth MATTE base vs glossy METALLIC hairline grid!
    float rgh = baseRough + micro * 0.05 * microFade;
    rgh = mix(rgh, 0.44, minorLine);
    rgh = mix(rgh, 0.14, majorLine);
    float met = clamp(max(majorLine * 0.94, minorLine * 0.32), 0.0, 1.0);

    albedo = alb;
    rough = clamp(rgh, 0.10, 0.94);
    metallic = met;

    // Subtle chamfered micro-groove normal right at the 1.0m inlay line (catches grazing sun!)
    if (dist < 32.0) {
        float nFade = 1.0 - smoothstep(10.0, 32.0, dist);
        float du = min(f1.x, 1.0 - f1.x);
        float dv = min(f1.y, 1.0 - f1.y);
        vec2 eSign = vec2(f1.x < 0.5 ? 1.0 : -1.0, f1.y < 0.5 ? 1.0 : -1.0);
        float slopeAmt = (smoothstep(0.003, 0.009, min(du, dv)) - smoothstep(0.009, 0.017, min(du, dv))) * 0.28 * nFade;
        vec2 bevel = (du < dv) ? vec2(-eSign.x * slopeAmt, 0.0) : vec2(0.0, -eSign.y * slopeAmt);
        n = normalize(geomN + T * bevel.x + B * bevel.y);
    }
}

// ---------------- Material Detail Evaluator ----------------
void evaluateMaterialDetailEx(int detailId, vec3 p, inout vec3 n, float dist,
                              inout vec3 albedo, inout float rough, inout float metallic) {
    // UE5-Style Prototype PBR Pack (20..25)
    if (detailId >= 20 && detailId <= 25) {
        evalPrototypePbr(detailId - 20, p, n, dist, albedo, rough, metallic);
        return;
    }

    // Poly Haven PBR Texture2DArrays (10..14: fabric, wood, brick, metal, leather)
    if (detailId >= 10 && detailId <= 14) {
        int layer = detailId - 10;
        vec3 geomN = normalize(n);
        vec2 uv; vec3 T, B;
        if (abs(geomN.y) > 0.6)      { uv = p.xz; T = vec3(1, 0, 0); B = vec3(0, 0, geomN.y > 0.0 ? 1.0 : -1.0); }
        else if (abs(geomN.x) > 0.6) { uv = p.zy; T = vec3(0, 0, geomN.x > 0.0 ? -1.0 : 1.0); B = vec3(0, 1, 0); }
        else                         { uv = p.xy; T = vec3(geomN.z > 0.0 ? 1.0 : -1.0, 0, 0); B = vec3(0, 1, 0); }
        uv *= 0.95;

        float mipLod = clamp(log2(max(dist * 0.14, 1.0)), 0.0, 5.5);
        float normalFade = clamp(1.0 - max(dist - 8.0, 0.0) * 0.025, 0.45, 1.0);

        vec3 texAlb  = textureLod(uPbrAlbedo, vec3(uv, float(layer)), mipLod).rgb;
        vec4 texArmh = textureLod(uPbrRough,  vec3(uv, float(layer)), mipLod);
        vec3 linAlb = pow(max(texAlb, vec3(0.002)), vec3(2.2));
        float cavity = clamp(texArmh.r * (0.78 + 0.26 * texArmh.a), 0.22, 1.05);
        albedo = linAlb * cavity;

        if (layer == 0)      { rough = clamp(texArmh.g * 0.92 + 0.06, 0.35, 0.94); metallic = 0.0; }
        else if (layer == 1) { rough = clamp(texArmh.g * 0.85, 0.22, 0.88); metallic = 0.0; }
        else if (layer == 2) { rough = clamp(texArmh.g * 0.95, 0.45, 0.96); metallic = 0.0; }
        else if (layer == 3) { rough = clamp(texArmh.g * 0.78, 0.12, 0.75); metallic = clamp(texArmh.b * 1.35 + 0.35, 0.25, 0.96); }
        else                 { rough = clamp(texArmh.g * 0.82, 0.18, 0.78); metallic = 0.0; }
        vec3 mapN = textureLod(uPbrNormal, vec3(uv, float(layer)), mipLod).xyz * 2.0 - 1.0;
        mapN.xy *= ((layer == 2) ? 1.85 : 1.55) * normalFade;
        n = normalize(T * mapN.x + B * mapN.y + geomN * max(mapN.z, 0.18));
        return;
    }

    vec2 uv = abs(n.y) > 0.6 ? p.xz : (abs(n.x) > 0.6 ? p.zy : p.xy);
    if (detailId == 1) {
        float micro = fbm2(uv * 2.4) - 0.5;
        vec2 panel = abs(fract(uv * 0.25 + 0.5) - 0.5);
        albedo *= mix(0.93, 1.0, smoothstep(0.004, 0.011, min(panel.x, panel.y))) * (1.0 + micro * 0.04);
        rough = clamp(rough + micro * 0.05, 0.58, 0.95);
    } else if (detailId == 2) {
        float n1 = fbm2(uv * 0.8);
        vec2 slab = abs(fract(uv * 0.333 + 0.5) - 0.5);
        albedo *= mix(0.82, 1.0, smoothstep(0.004, 0.010, min(slab.x, slab.y))) * (0.93 + n1 * 0.11);
        rough = clamp(rough + (n1 - 0.5) * 0.14, 0.38, 0.85);
    } else if (detailId == 3) {
        float grain = sin(uv.x * 55.0 + fbm2(vec2(uv.x * 6.0, uv.y * 1.2)) * 8.0) * 0.5 + 0.5;
        albedo *= (0.88 + grain * 0.16);
        rough = clamp(rough + (1.0 - grain) * 0.10, 0.36, 0.68);
    } else if (detailId == 4) {
        float brush = valueNoise2(vec2(uv.x * 28.0, uv.y * 2.5));
        albedo *= (0.92 + brush * 0.12);
        rough = clamp(rough + (brush - 0.5) * 0.08, 0.12, 0.32);
    } else if (detailId == 5) {
        float vein = 1.0 - smoothstep(0.0, 0.14, abs(sin((uv.x + uv.y * 0.65) * 2.2 + fbm2(uv * 1.15) * 5.2)));
        albedo = mix(albedo, albedo * vec3(0.72, 0.74, 0.78), vein * 0.60);
        rough = clamp(rough + vein * 0.04, 0.08, 0.24);
    } else if (detailId == 6) {
        float n1 = fbm2(uv * 2.4);
        albedo *= (0.86 + n1 * 0.24);
        rough = clamp(rough + (n1 - 0.5) * 0.12, 0.40, 0.80);
    } else if (detailId == 7) {
        // Pool mosaic ceramic tiles (0.25m tiles with crisp grout lines)
        vec2 tc = fract(uv * 4.0);
        vec2 edge = min(tc, 1.0 - tc);
        float grout = 1.0 - smoothstep(0.025, 0.06, min(edge.x, edge.y));
        vec2 tid = floor(uv * 4.0);
        float tileVar = fract(sin(dot(tid, vec2(127.1, 311.7))) * 43758.5453);
        albedo = mix(albedo * (0.90 + tileVar * 0.18), vec3(0.78, 0.86, 0.88), grout * 0.65);
        rough = mix(clamp(rough, 0.08, 0.22), 0.65, grout);
    } else if (detailId == 8) {
        float brush = valueNoise2(vec2(uv.x * 32.0, uv.y * 4.0));
        albedo *= (0.94 + brush * 0.10);
        rough = clamp(rough + (brush - 0.5) * 0.06, 0.08, 0.25);
    }
}

// --- Spatiotemporal Blue Noise (STBN: IGN + R2 Quasi-Random + Golden Ratio Temporal Rotation) ---
float stbn1D(ivec2 px, uint frame, uint dim) {
    float f = float((frame + dim * 17u) & 63u);
    vec2 p = vec2(px) + vec2(5.588238 * f, 5.588238 * f);
    float ign = fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
    return fract(ign + 0.61803398875 * float(dim));
}

vec2 stbn2D(ivec2 px, uint frame, uint dim) {
    float u0 = stbn1D(px, frame, dim * 2u);
    float u1 = stbn1D(px + ivec2(13, 29), frame, dim * 2u + 1u);
    return vec2(u0, u1);
}

// --- Heitz VNDF GGX Importance Sampling (exact visible microfacet distribution) ---
vec3 sampleGGXVNDF(vec3 Ve, float alpha, vec2 u) {
    vec3 Vh = normalize(vec3(alpha * Ve.x, alpha * Ve.y, Ve.z));
    float lensq = Vh.x * Vh.x + Vh.y * Vh.y;
    vec3 T1 = (lensq > 1e-6) ? vec3(-Vh.y, Vh.x, 0.0) * inversesqrt(lensq) : vec3(1.0, 0.0, 0.0);
    vec3 T2 = cross(Vh, T1);
    float r = sqrt(clamp(u.x, 0.0, 0.9999));
    float phi = 2.0 * PI * u.y;
    float t1 = r * cos(phi);
    float t2 = r * sin(phi);
    float s = 0.5 * (1.0 + Vh.z);
    t2 = (1.0 - s) * sqrt(max(0.0, 1.0 - t1 * t1)) + s * t2;
    vec3 Nh = t1 * T1 + t2 * T2 + sqrt(max(0.0, 1.0 - t1 * t1 - t2 * t2)) * Vh;
    return normalize(vec3(alpha * Nh.x, alpha * Nh.y, max(0.0, Nh.z)));
}

// --- Kulla-Conty / Turquin Multiscattering Energy Compensation ---
vec3 evalMultiscatterF(vec3 F0, float rough, float NdotV) {
    float r2 = rough * rough;
    float ess = clamp(1.0 - 0.28 * r2 * (1.0 - 0.5 * NdotV), 0.45, 1.0);
    vec3 Favg = F0 + (vec3(1.0) - F0) / 21.0;
    return vec3(1.0) + Favg * ((1.0 - ess) / max(ess, 0.2));
}

// --- Clear Coat IOR 1.5 Dielectric Lobe ---
float evalClearCoatSpec(vec3 N, vec3 V, vec3 L, float coatStrength, float coatRough) {
    if (coatStrength <= 0.01) return 0.0;
    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 0.001);
    if (NdotL <= 0.001) return 0.0;
    vec3 H = normalize(V + L);
    float D = distributionGGX(N, H, max(coatRough, 0.04));
    float G = geometrySmith(N, V, L, max(coatRough, 0.04));
    float VdotH = max(dot(V, H), 0.0);
    float F = 0.04 + 0.96 * pow(1.0 - VdotH, 5.0);
    return coatStrength * (D * G * F) / max(4.0 * NdotV * NdotL, 0.001) * NdotL;
}

// --- Anisotropic GGX Specular Lobe (for brushed metals) ---
float evalAnisoGGX(vec3 N, vec3 T, vec3 B, vec3 V, vec3 L, float rough, float aniso) {
    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 0.001);
    if (NdotL <= 0.001) return 0.0;
    vec3 H = normalize(V + L);
    float aspect = sqrt(max(0.1, 1.0 - 0.9 * aniso));
    float ax = max(0.03, (rough * rough) / aspect);
    float ay = max(0.03, (rough * rough) * aspect);
    float TdotH = dot(T, H);
    float BdotH = dot(B, H);
    float NdotH = max(dot(N, H), 0.0);
    float denom = (TdotH * TdotH) / (ax * ax) + (BdotH * BdotH) / (ay * ay) + NdotH * NdotH;
    float D = 1.0 / max(PI * ax * ay * denom * denom, 1e-5);
    float G = geometrySmith(N, V, L, rough);
    return (D * G) / max(4.0 * NdotV * NdotL, 0.001) * NdotL;
}

// --- Hillaire-inspired Analytic Atmospheric Aerial Perspective ---
vec3 applyAerialPerspective(vec3 col, vec3 rd, vec3 sunDir, float dist, float fogDensity) {
    float density = max(fogDensity, 0.0045);
    float ext = exp(-dist * density);
    float cosTheta = clamp(dot(rd, sunDir), -1.0, 1.0);
    // Rayleigh + Henyey-Greenstein Mie forward scattering
    float rayleigh = 0.75 * (1.0 + cosTheta * cosTheta);
    float g = 0.76;
    float mie = (1.0 - g * g) / (4.0 * PI * pow(max(1.0 + g * g - 2.0 * g * cosTheta, 0.02), 1.5));
    vec3 scatterCol = vec3(0.42, 0.62, 0.92) * rayleigh * 0.48
                    + ubo.sunColor_fogDensity.rgb * min(mie, 2.2) * 0.42;
    return mix(scatterCol, col, ext);
}

void evalInfiniteGround(vec3 p, inout vec3 n, float dist, out vec3 albedo, out float rough, out float metallic) {
    int variant = clamp(int(ubo.worldParams.y + 0.5) - 20, 0, 5);
    evalPrototypePbr(variant, p, n, dist, albedo, rough, metallic);
}

vec3 evalHitAlbedoFast(HitInfo h) {
    if (h.matId == -2) {
        vec3 n = h.normal; vec3 a; float r, m;
        evalInfiniteGround(vec3(0.0), n, 10.0, a, r, m);
        return a;
    }
    if (h.matId < 0) return vec3(0.5);
    return materials[safeMatId(h.matId)].albedo_metallic.rgb;
}

#endif
