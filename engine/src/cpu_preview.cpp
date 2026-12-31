// Fast parallel CPU Path Tracer for RaySeed scenes + Intel OpenImageDenoise (OIDN) v2.5.1
// Purpose: fast (~7-10 s) clean visual previews on headless Linux servers without a GPU.
// Reuses RaySeed's scene.hpp (includes, prefabs, proc_mesh, glTF, materials, lights, Linear BVH, HDRI).

#include "scene.hpp"
#include "hdr_loader.hpp"

#include <OpenImageDenoise/oidn.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

using namespace aether;

namespace {

struct Vec2 { float x = 0.0f, y = 0.0f; };

constexpr float kPi = 3.14159265358979323846f;
constexpr float kInf = 1e30f;

inline float clampf(float x, float a, float b) { return std::max(a, std::min(b, x)); }
inline Vec3 mul3(const Vec3& a, const Vec3& b) { return Vec3(a.x * b.x, a.y * b.y, a.z * b.z); }
inline Vec3 lerp3(const Vec3& a, const Vec3& b, float t) { return a * (1.0f - t) + b * t; }
inline Vec3 clampVec(const Vec3& v, float m) { return Vec3(clampf(v.x, 0.0f, m), clampf(v.y, 0.0f, m), clampf(v.z, 0.0f, m)); }
inline Vec3 exp3(const Vec3& v) { return Vec3(std::exp(v.x), std::exp(v.y), std::exp(v.z)); }
inline float max3(const Vec3& v) { return std::max(v.x, std::max(v.y, v.z)); }

struct Rng {
    uint32_t state;
    explicit Rng(uint32_t s) : state(s) {}
    uint32_t nextU32() {
        uint32_t old = state;
        state = old * 747796405u + 2891336453u;
        uint32_t word = ((old >> ((old >> 28u) + 4u)) ^ old) * 277803737u;
        return (word >> 22u) ^ word;
    }
    float nextF() { return float(nextU32() >> 8) * (1.0f / 16777216.0f); }
};

struct Ray { Vec3 o, d; };

struct Hit {
    float t = kInf;
    Vec3 pos;
    Vec3 normal;
    Vec2 uv{0.0f, 0.0f};
    int matId = -1;
    bool hit = false;
    bool frontFace = true;
    bool isGround = false;
};

inline Vec3 rotateXYZ(const Vec3& v, const Vec3& r) {
    Vec3 p = v;
    if (r.x != 0.0f) { float c = std::cos(r.x), s = std::sin(r.x); p = Vec3(p.x, c * p.y - s * p.z, s * p.y + c * p.z); }
    if (r.y != 0.0f) { float c = std::cos(r.y), s = std::sin(r.y); p = Vec3(c * p.x + s * p.z, p.y, -s * p.x + c * p.z); }
    if (r.z != 0.0f) { float c = std::cos(r.z), s = std::sin(r.z); p = Vec3(c * p.x - s * p.y, s * p.x + c * p.y, p.z); }
    return p;
}

inline Vec3 invRotateXYZ(const Vec3& v, const Vec3& r) {
    Vec3 p = v;
    if (r.z != 0.0f) { float c = std::cos(-r.z), s = std::sin(-r.z); p = Vec3(c * p.x - s * p.y, s * p.x + c * p.y, p.z); }
    if (r.y != 0.0f) { float c = std::cos(-r.y), s = std::sin(-r.y); p = Vec3(c * p.x + s * p.z, p.y, -s * p.x + c * p.z); }
    if (r.x != 0.0f) { float c = std::cos(-r.x), s = std::sin(-r.x); p = Vec3(p.x, c * p.y - s * p.z, s * p.y + c * p.z); }
    return p;
}

inline bool intersectBox(const Ray& r, const Vec3& halfExt, float& tOut, Vec3& nOut, Vec2& uvOut, bool& frontOut) {
    float tmin = -kInf, tmax = kInf;
    int hitAxis = -1;
    float hitSign = 1.0f;
    for (int i = 0; i < 3; ++i) {
        float o = (i == 0 ? r.o.x : (i == 1 ? r.o.y : r.o.z));
        float d = (i == 0 ? r.d.x : (i == 1 ? r.d.y : r.d.z));
        float h = (i == 0 ? halfExt.x : (i == 1 ? halfExt.y : halfExt.z));
        if (std::fabs(d) < 1e-7f) {
            if (o < -h || o > h) return false;
        } else {
            float invD = 1.0f / d;
            float t1 = (-h - o) * invD, t2 = (h - o) * invD;
            float s = -1.0f;
            if (t1 > t2) { std::swap(t1, t2); s = 1.0f; }
            if (t1 > tmin) { tmin = t1; hitAxis = i; hitSign = s; }
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    frontOut = true;
    float tHit = tmin;
    if (tmin <= 1e-4f) {
        if (tmax <= 1e-4f) return false;
        tHit = tmax;
        frontOut = false;
        Vec3 hp = r.o + r.d * tHit;
        float dx = std::fabs(std::fabs(hp.x) - halfExt.x);
        float dy = std::fabs(std::fabs(hp.y) - halfExt.y);
        float dz = std::fabs(std::fabs(hp.z) - halfExt.z);
        if (dx <= dy && dx <= dz) { hitAxis = 0; hitSign = hp.x > 0 ? 1.0f : -1.0f; }
        else if (dy <= dz)        { hitAxis = 1; hitSign = hp.y > 0 ? 1.0f : -1.0f; }
        else                      { hitAxis = 2; hitSign = hp.z > 0 ? 1.0f : -1.0f; }
    }
    if (hitAxis < 0) return false;
    tOut = tHit;
    nOut = Vec3(0, 0, 0);
    if (hitAxis == 0) nOut.x = hitSign;
    else if (hitAxis == 1) nOut.y = hitSign;
    else nOut.z = hitSign;
    if (!frontOut) nOut = nOut * -1.0f;
    Vec3 p = r.o + r.d * tHit;
    if (hitAxis == 1) uvOut = Vec2{p.x * 0.5f, p.z * 0.5f};
    else if (hitAxis == 0) uvOut = Vec2{p.z * 0.5f, p.y * 0.5f};
    else uvOut = Vec2{p.x * 0.5f, p.y * 0.5f};
    return true;
}

inline bool intersectSphere(const Ray& r, float radius, float& tOut, Vec3& nOut, Vec2& uvOut, bool& frontOut) {
    float b = dot(r.o, r.d);
    float c = dot(r.o, r.o) - radius * radius;
    float disc = b * b - c;
    if (disc < 0.0f) return false;
    float s = std::sqrt(disc);
    float t = -b - s;
    frontOut = true;
    if (t <= 1e-4f) { t = -b + s; frontOut = false; }
    if (t <= 1e-4f) return false;
    tOut = t;
    Vec3 p = r.o + r.d * t;
    nOut = normalize(p);
    if (!frontOut) nOut = nOut * -1.0f;
    uvOut = Vec2{0.5f + std::atan2(nOut.z, nOut.x) / (2.0f * kPi), 0.5f - std::asin(clampf(nOut.y, -1.0f, 1.0f)) / kPi};
    return true;
}

inline bool intersectCylinder(const Ray& r, float radius, float halfH, float& tOut, Vec3& nOut, Vec2& uvOut, bool& frontOut) {
    float bestT = kInf;
    Vec3 bestN(0, 1, 0);
    Vec2 bestUv{0, 0};
    frontOut = true;

    float a = r.d.x * r.d.x + r.d.z * r.d.z;
    if (a > 1e-8f) {
        float b = 2.0f * (r.o.x * r.d.x + r.o.z * r.d.z);
        float c = r.o.x * r.o.x + r.o.z * r.o.z - radius * radius;
        float disc = b * b - 4.0f * a * c;
        if (disc >= 0.0f) {
            float s = std::sqrt(disc);
            float ts[2] = {(-b - s) / (2.0f * a), (-b + s) / (2.0f * a)};
            for (float t : ts) {
                if (t > 1e-4f && t < bestT) {
                    float y = r.o.y + r.d.y * t;
                    if (y >= -halfH && y <= halfH) {
                        bestT = t;
                        Vec3 p = r.o + r.d * t;
                        bestN = normalize(Vec3(p.x, 0.0f, p.z));
                        frontOut = (dot(r.d, bestN) < 0.0f);
                        if (!frontOut) bestN = bestN * -1.0f;
                        bestUv = Vec2{std::atan2(p.z, p.x) / (2.0f * kPi) + 0.5f, (y + halfH) * 0.5f};
                    }
                }
            }
        }
    }
    if (std::fabs(r.d.y) > 1e-7f) {
        for (int s = -1; s <= 1; s += 2) {
            float capY = float(s) * halfH;
            float t = (capY - r.o.y) / r.d.y;
            if (t > 1e-4f && t < bestT) {
                float px = r.o.x + r.d.x * t;
                float pz = r.o.z + r.d.z * t;
                if (px * px + pz * pz <= radius * radius) {
                    bestT = t;
                    bestN = Vec3(0, float(s), 0);
                    frontOut = (dot(r.d, bestN) < 0.0f);
                    if (!frontOut) bestN = bestN * -1.0f;
                    bestUv = Vec2{px * 0.5f, pz * 0.5f};
                }
            }
        }
    }
    if (bestT < kInf) { tOut = bestT; nOut = bestN; uvOut = bestUv; return true; }
    return false;
}

inline bool intersectTri(const Ray& r, const Vec3& v0, const Vec3& v1, const Vec3& v2, float& tOut, float& uOut, float& vOut) {
    Vec3 e1 = v1 - v0, e2 = v2 - v0;
    Vec3 p = cross(r.d, e2);
    float det = dot(e1, p);
    if (std::fabs(det) < 1e-8f) return false;
    float invDet = 1.0f / det;
    Vec3 s = r.o - v0;
    float u = dot(s, p) * invDet;
    if (u < 0.0f || u > 1.0f) return false;
    Vec3 q = cross(s, e1);
    float v = dot(r.d, q) * invDet;
    if (v < 0.0f || u + v > 1.0f) return false;
    float t = dot(e2, q) * invDet;
    if (t <= 1e-4f) return false;
    tOut = t; uOut = u; vOut = v;
    return true;
}

inline bool intersectAabb(const Ray& r, const Vec3& invD, const Vec3& bmin, const Vec3& bmax, float maxT) {
    float t0x = (bmin.x - r.o.x) * invD.x, t1x = (bmax.x - r.o.x) * invD.x;
    float tmin = std::min(t0x, t1x), tmax = std::max(t0x, t1x);
    float t0y = (bmin.y - r.o.y) * invD.y, t1y = (bmax.y - r.o.y) * invD.y;
    tmin = std::max(tmin, std::min(t0y, t1y));
    tmax = std::min(tmax, std::max(t0y, t1y));
    float t0z = (bmin.z - r.o.z) * invD.z, t1z = (bmax.z - r.o.z) * invD.z;
    tmin = std::max(tmin, std::min(t0z, t1z));
    tmax = std::min(tmax, std::max(t0z, t1z));
    return tmax >= std::max(tmin, 0.0f) && tmin < maxT;
}

struct CpuScene {
    std::vector<GpuObject> objs;
    std::vector<GpuMaterial> mats;
    std::vector<std::string> matTex;
    std::vector<GpuLight> lights;
    std::vector<GpuBvhNode> bvh;
    std::vector<Scene::LoadedMeshAsset> meshes;
    std::vector<Vec4> verts;
    std::vector<Vec4> normals;
    std::vector<Vec4> uvs;
    std::vector<uint32_t> indices;
    CameraDef cam;
    EnvironmentDef env;
    HdriImage hdri;
    bool hasHdri = false;
    bool infiniteGround = false;

    Hit trace(const Ray& ray, float maxDist = kInf) const {
        Hit best;
        best.t = maxDist;

        Vec3 invD(
            std::fabs(ray.d.x) > 1e-8f ? 1.0f / ray.d.x : 1e8f,
            std::fabs(ray.d.y) > 1e-8f ? 1.0f / ray.d.y : 1e8f,
            std::fabs(ray.d.z) > 1e-8f ? 1.0f / ray.d.z : 1e8f
        );

        if (!bvh.empty()) {
            int stack[64];
            int sp = 0;
            stack[sp++] = 0;
            while (sp > 0) {
                int idx = stack[--sp];
                const GpuBvhNode& node = bvh[idx];
                Vec3 bmin(node.aabbMin_leftFirst.x, node.aabbMin_leftFirst.y, node.aabbMin_leftFirst.z);
                Vec3 bmax(node.aabbMax_primCount.x, node.aabbMax_primCount.y, node.aabbMax_primCount.z);
                if (!intersectAabb(ray, invD, bmin, bmax, best.t)) continue;

                int primCount = int(node.aabbMax_primCount.w + 0.5f);
                int leftFirst = int(node.aabbMin_leftFirst.w + 0.5f);
                if (primCount > 0) {
                    for (int k = 0; k < primCount; ++k) {
                        int oi = leftFirst + k;
                        if (oi < 0 || oi >= int(objs.size())) continue;
                        const GpuObject& o = objs[oi];
                        int pType = int(o.pos_type.w + 0.5f);
                        Vec3 pos(o.pos_type.x, o.pos_type.y, o.pos_type.z);
                        Vec3 sz(o.size_param.x, o.size_param.y, o.size_param.z);
                        Vec3 rot(o.rot_matId.x, o.rot_matId.y, o.rot_matId.z);
                        int matId = int(o.rot_matId.w + 0.5f);

                        Ray lr{ invRotateXYZ(ray.o - pos, rot), invRotateXYZ(ray.d, rot) };
                        float tLocal = kInf;
                        Vec3 nLocal(0, 1, 0);
                        Vec2 uv{0, 0};
                        bool front = true;
                        bool ok = false;

                        if (pType == 0) ok = intersectBox(lr, sz, tLocal, nLocal, uv, front);
                        else if (pType == 1) ok = intersectSphere(lr, sz.x, tLocal, nLocal, uv, front);
                        else if (pType == 2) ok = intersectCylinder(lr, sz.x, sz.y, tLocal, nLocal, uv, front);
                        else if (pType == 3) {
                            int meshSlot = int(o.size_param.w + 0.5f);
                            if (meshSlot >= 0 && meshSlot < int(meshes.size())) {
                                const auto& m = meshes[meshSlot];
                                Vec3 sInv(
                                    std::fabs(sz.x) > 1e-6f ? 1.0f / sz.x : 1.0f,
                                    std::fabs(sz.y) > 1e-6f ? 1.0f / sz.y : 1.0f,
                                    std::fabs(sz.z) > 1e-6f ? 1.0f / sz.z : 1.0f
                                );
                                Ray mr{ Vec3(lr.o.x * sInv.x, lr.o.y * sInv.y, lr.o.z * sInv.z),
                                        Vec3(lr.d.x * sInv.x, lr.d.y * sInv.y, lr.d.z * sInv.z) };
                                Vec3 mInvD(
                                    std::fabs(mr.d.x) > 1e-8f ? 1.0f / mr.d.x : 1e8f,
                                    std::fabs(mr.d.y) > 1e-8f ? 1.0f / mr.d.y : 1e8f,
                                    std::fabs(mr.d.z) > 1e-8f ? 1.0f / mr.d.z : 1e8f
                                );
                                if (intersectAabb(mr, mInvD, m.aabbMin, m.aabbMax, best.t)) {
                                    float closestTri = best.t;
                                    Vec3 bestTriN(0, 1, 0);
                                    Vec2 bestTriUv{0, 0};
                                    for (uint32_t ti = 0; ti < m.triCount; ++ti) {
                                        uint32_t base = (m.triOffset + ti) * 3;
                                        if (base + 2 >= indices.size()) break;
                                        uint32_t i0 = indices[base + 0];
                                        uint32_t i1 = indices[base + 1];
                                        uint32_t i2 = indices[base + 2];
                                        Vec3 v0(verts[i0].x, verts[i0].y, verts[i0].z);
                                        Vec3 v1(verts[i1].x, verts[i1].y, verts[i1].z);
                                        Vec3 v2(verts[i2].x, verts[i2].y, verts[i2].z);
                                        float tt, uu, vv;
                                        if (intersectTri(mr, v0, v1, v2, tt, uu, vv) && tt < closestTri) {
                                            closestTri = tt;
                                            float ww = 1.0f - uu - vv;
                                            if (i2 < normals.size()) {
                                                Vec3 n0(normals[i0].x, normals[i0].y, normals[i0].z);
                                                Vec3 n1(normals[i1].x, normals[i1].y, normals[i1].z);
                                                Vec3 n2(normals[i2].x, normals[i2].y, normals[i2].z);
                                                bestTriN = normalize(n0 * ww + n1 * uu + n2 * vv);
                                            } else {
                                                bestTriN = normalize(cross(v1 - v0, v2 - v0));
                                            }
                                            if (i2 < uvs.size()) {
                                                bestTriUv.x = uvs[i0].x * ww + uvs[i1].x * uu + uvs[i2].x * vv;
                                                bestTriUv.y = uvs[i0].y * ww + uvs[i1].y * uu + uvs[i2].y * vv;
                                            }
                                            ok = true;
                                        }
                                    }
                                    if (ok) {
                                        tLocal = closestTri;
                                        nLocal = normalize(Vec3(bestTriN.x * sInv.x, bestTriN.y * sInv.y, bestTriN.z * sInv.z));
                                        uv = bestTriUv;
                                        front = (dot(lr.d, nLocal) < 0.0f);
                                        if (!front) nLocal = nLocal * -1.0f;
                                    }
                                }
                            }
                        }

                        if (ok && tLocal > 1e-4f && tLocal < best.t) {
                            best.t = tLocal;
                            best.pos = ray.o + ray.d * tLocal;
                            best.normal = normalize(rotateXYZ(nLocal, rot));
                            best.uv = uv;
                            best.matId = matId;
                            best.hit = true;
                            best.frontFace = front;
                            best.isGround = false;
                        }
                    }
                } else if (sp < 62) {
                    stack[sp++] = leftFirst;
                    stack[sp++] = leftFirst + 1;
                }
            }
        }

        if (infiniteGround && std::fabs(ray.d.y) > 1e-6f) {
            float tg = -ray.o.y / ray.d.y;
            if (tg > 1e-4f && tg < best.t) {
                best.t = tg;
                best.pos = ray.o + ray.d * tg;
                best.normal = ray.d.y < 0.0f ? Vec3(0, 1, 0) : Vec3(0, -1, 0);
                best.uv = Vec2{best.pos.x * 0.5f, best.pos.z * 0.5f};
                best.hit = true;
                best.frontFace = true;
                best.isGround = true;
                best.matId = -1;
            }
        }
        return best;
    }

    Vec3 traceShadow(const Ray& r, float maxDist = kInf) const {
        Vec3 trans(1, 1, 1);
        Ray cur = r;
        float left = maxDist;
        for (int pass = 0; pass < 4; ++pass) {
            Hit h = trace(cur, left);
            if (!h.hit) return trans;
            if (h.matId >= 0 && h.matId < int(mats.size())) {
                float tm = mats[h.matId].pbr_params.z;
                if (tm > 0.05f) {
                    Vec3 a(mats[h.matId].albedo_metallic.x, mats[h.matId].albedo_metallic.y, mats[h.matId].albedo_metallic.z);
                    trans = mul3(trans, lerp3(Vec3(0.95f, 0.96f, 0.97f), a, tm * 0.7f));
                    cur.o = h.pos + cur.d * 2e-3f;
                    left -= h.t;
                    continue;
                }
            }
            return Vec3(0, 0, 0);
        }
        return trans;
    }

    Vec3 evalSky(const Vec3& d) const {
        if (hasHdri && hdri.width > 0 && hdri.height > 0) {
            float u = std::atan2(d.z, d.x) / (2.0f * kPi) + 0.5f + env.hdriYaw / (2.0f * kPi);
            u -= std::floor(u);
            float v = 0.5f - std::asin(clampf(d.y, -1.0f, 1.0f)) / kPi;
            int px = int(clampf(u * float(hdri.width), 0.0f, float(hdri.width - 1)));
            int py = int(clampf(v * float(hdri.height), 0.0f, float(hdri.height - 1)));
            size_t idx = (size_t(py) * size_t(hdri.width) + size_t(px)) * 4;
            return Vec3(hdri.rgba[idx], hdri.rgba[idx + 1], hdri.rgba[idx + 2]) * env.hdriExposure;
        }
        Vec3 sunDir = normalize(env.sunDir);
        float up = clampf(d.y, 0.0f, 1.0f);
        Vec3 col = lerp3(Vec3(0.76f, 0.85f, 0.98f), Vec3(0.16f, 0.36f, 0.78f), std::pow(up, 0.55f));
        float mu = std::max(0.0f, dot(d, sunDir));
        col = col + env.sunColor * (std::pow(mu, 8.0f) * 0.25f + std::pow(mu, 256.0f) * env.sunIntensity * 0.8f);
        if (d.y < 0.0f) col = mul3(col, lerp3(Vec3(1, 1, 1), Vec3(0.25f, 0.26f, 0.28f), clampf(-d.y * 4.0f, 0.0f, 1.0f)));
        return col;
    }

    void evalMaterial(const Hit& h, Vec3& albedo, float& metallic, float& roughness, float& transmission, Vec3& emissive) const {
        transmission = 0.0f;
        emissive = Vec3(0, 0, 0);
        if (h.isGround) {
            float gx = std::fabs(std::fmod(std::fabs(h.pos.x), 2.0f) - 1.0f);
            float gz = std::fabs(std::fmod(std::fabs(h.pos.z), 2.0f) - 1.0f);
            bool minorLine = (std::fmod(std::fabs(h.pos.x), 1.0f) < 0.025f) || (std::fmod(std::fabs(h.pos.z), 1.0f) < 0.025f);
            bool majorLine = (gx > 0.97f || gz > 0.97f);
            albedo = majorLine ? Vec3(0.26f, 0.28f, 0.32f) : (minorLine ? Vec3(0.50f, 0.52f, 0.55f) : Vec3(0.42f, 0.43f, 0.45f));
            metallic = 0.0f;
            roughness = 0.72f;
            return;
        }
        if (h.matId >= 0 && h.matId < int(mats.size())) {
            const GpuMaterial& m = mats[h.matId];
            albedo = Vec3(m.albedo_metallic.x, m.albedo_metallic.y, m.albedo_metallic.z);
            metallic = m.albedo_metallic.w;
            roughness = clampf(m.pbr_params.x, 0.02f, 1.0f);
            transmission = clampf(m.pbr_params.z, 0.0f, 1.0f);
            emissive = Vec3(m.emissive_strength.x, m.emissive_strength.y, m.emissive_strength.z) * m.emissive_strength.w;

            const std::string& tex = matTex[h.matId];
            if (tex == "proc:checker") {
                int cx = int(std::floor(h.uv.x * 4.0f)), cz = int(std::floor(h.uv.y * 4.0f));
                float chk = ((cx + cz) & 1) ? 0.92f : 0.18f;
                albedo = mul3(albedo, Vec3(chk, chk, chk));
            } else if (tex == "proc:brick") {
                float u = h.uv.x * 3.0f, v = h.uv.y * 6.0f;
                int row = int(std::floor(v));
                if (row & 1) u += 0.5f;
                float fu = u - std::floor(u), fv = v - std::floor(v);
                bool mortar = (fu < 0.06f || fv < 0.10f);
                float hash = std::sin(float(int(std::floor(u)) * 127 + row * 311)) * 0.5f + 0.5f;
                Vec3 brickCol = Vec3(0.68f, 0.29f, 0.20f) * (0.85f + 0.30f * hash);
                albedo = mortar ? Vec3(0.72f, 0.70f, 0.66f) : mul3(albedo, brickCol);
            }
            return;
        }
        albedo = Vec3(0.75f, 0.75f, 0.75f);
        metallic = 0.0f;
        roughness = 0.7f;
    }
};

inline Vec3 cosineHemisphere(const Vec3& n, Rng& rng) {
    float u1 = rng.nextF(), u2 = rng.nextF();
    float r = std::sqrt(u1), phi = 2.0f * kPi * u2;
    Vec3 t = (std::fabs(n.x) > 0.5f) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
    Vec3 b = normalize(cross(n, t));
    t = cross(b, n);
    return normalize(t * (r * std::cos(phi)) + b * (r * std::sin(phi)) + n * std::sqrt(std::max(0.0f, 1.0f - u1)));
}

inline Vec3 sampleCone(const Vec3& dir, float cosMax, Rng& rng) {
    float u1 = rng.nextF(), u2 = rng.nextF();
    float cosT = 1.0f - u1 * (1.0f - cosMax);
    float sinT = std::sqrt(std::max(0.0f, 1.0f - cosT * cosT));
    float phi = 2.0f * kPi * u2;
    Vec3 t = (std::fabs(dir.x) > 0.5f) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
    Vec3 b = normalize(cross(dir, t));
    t = cross(b, dir);
    return normalize(t * (sinT * std::cos(phi)) + b * (sinT * std::sin(phi)) + dir * cosT);
}

inline Vec3 sampleGGX(const Vec3& n, float rough, Rng& rng) {
    float a = rough * rough, a2 = a * a;
    float u1 = rng.nextF(), u2 = rng.nextF();
    float phi = 2.0f * kPi * u1;
    float cosT = std::sqrt((1.0f - u2) / (1.0f + (a2 - 1.0f) * u2));
    float sinT = std::sqrt(std::max(0.0f, 1.0f - cosT * cosT));
    Vec3 hLocal(sinT * std::cos(phi), sinT * std::sin(phi), cosT);
    Vec3 t = (std::fabs(n.x) > 0.5f) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
    Vec3 b = normalize(cross(n, t));
    t = cross(b, n);
    return normalize(t * hLocal.x + b * hLocal.y + n * hLocal.z);
}

inline Vec3 fresnelSchlick(float cosT, const Vec3& f0) {
    float f = std::pow(clampf(1.0f - cosT, 0.0f, 1.0f), 5.0f);
    return f0 + (Vec3(1, 1, 1) - f0) * f;
}

inline float schlickDielectric(float cosT, float ior) {
    float r0 = (1.0f - ior) / (1.0f + ior);
    r0 *= r0;
    return r0 + (1.0f - r0) * std::pow(clampf(1.0f - cosT, 0.0f, 1.0f), 5.0f);
}

inline Vec3 reflectVec(const Vec3& i, const Vec3& n) { return i - n * (2.0f * dot(i, n)); }

inline bool refractVec(const Vec3& v, const Vec3& n, float eta, Vec3& out) {
    float cosI = clampf(-dot(v, n), -1.0f, 1.0f);
    float sinT2 = eta * eta * (1.0f - cosI * cosI);
    if (sinT2 > 1.0f) return false;
    out = normalize(v * eta + n * (eta * cosI - std::sqrt(1.0f - sinT2)));
    return true;
}

inline Vec3 acesToneMap(const Vec3& x) {
    Vec3 a(x.x * (2.51f * x.x + 0.03f), x.y * (2.51f * x.y + 0.03f), x.z * (2.51f * x.z + 0.03f));
    Vec3 b(x.x * (2.43f * x.x + 0.59f) + 0.14f, x.y * (2.43f * x.y + 0.59f) + 0.14f, x.z * (2.43f * x.z + 0.59f) + 0.14f);
    return Vec3(clampf(a.x / b.x, 0.0f, 1.0f), clampf(a.y / b.y, 0.0f, 1.0f), clampf(a.z / b.z, 0.0f, 1.0f));
}

inline uint8_t toSrgb8(float c) {
    c = clampf(c, 0.0f, 1.0f);
    float s = (c <= 0.0031308f) ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
    return uint8_t(clampf(s * 255.0f + 0.5f, 0.0f, 255.0f));
}

void writePpm(const std::string& path, int w, int h, const std::vector<float>& hdr, float exposure) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::cerr << "[RaySeed CPU] Failed to write " << path << "\n"; return; }
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    std::vector<uint8_t> row(size_t(w) * 3);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            size_t i = (size_t(y) * size_t(w) + size_t(x)) * 3;
            Vec3 c = acesToneMap(Vec3(hdr[i], hdr[i + 1], hdr[i + 2]) * exposure);
            row[size_t(x) * 3 + 0] = toSrgb8(c.x);
            row[size_t(x) * 3 + 1] = toSrgb8(c.y);
            row[size_t(x) * 3 + 2] = toSrgb8(c.z);
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
}

bool runOidn(int w, int h, const std::vector<float>& color, const std::vector<float>& albedo, const std::vector<float>& normal, std::vector<float>& out, double& msOut) {
    auto t0 = std::chrono::steady_clock::now();
    OIDNDevice dev = oidnNewDevice(OIDN_DEVICE_TYPE_CPU);
    oidnCommitDevice(dev);
    const char* err = nullptr;
    if (oidnGetDeviceError(dev, &err) != OIDN_ERROR_NONE) {
        std::cerr << "[OIDN] Device error: " << (err ? err : "unknown") << "\n";
        oidnReleaseDevice(dev);
        return false;
    }

    out.resize(color.size());
    OIDNFilter filter = oidnNewFilter(dev, "RT");
    oidnSetSharedFilterImage(filter, "color",  const_cast<float*>(color.data()),  OIDN_FORMAT_FLOAT3, w, h, 0, 0, 0);
    oidnSetSharedFilterImage(filter, "albedo", const_cast<float*>(albedo.data()), OIDN_FORMAT_FLOAT3, w, h, 0, 0, 0);
    oidnSetSharedFilterImage(filter, "normal", const_cast<float*>(normal.data()), OIDN_FORMAT_FLOAT3, w, h, 0, 0, 0);
    oidnSetSharedFilterImage(filter, "output", out.data(),                        OIDN_FORMAT_FLOAT3, w, h, 0, 0, 0);
    oidnSetFilterBool(filter, "hdr", true);
    oidnSetFilterBool(filter, "cleanAux", true);
    oidnCommitFilter(filter);
    oidnExecuteFilter(filter);

    bool ok = (oidnGetDeviceError(dev, &err) == OIDN_ERROR_NONE);
    if (!ok) std::cerr << "[OIDN] Filter error: " << (err ? err : "unknown") << "\n";

    oidnReleaseFilter(filter);
    oidnReleaseDevice(dev);
    msOut = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    std::string scenePath = "project/universal_showcase/scene.json";
    std::string outPrefix = "/tmp/rayseed_cpu";
    int width = 800, height = 450, spp = 12, maxBounces = 5;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--scene" && i + 1 < argc) scenePath = argv[++i];
        else if (a == "--out" && i + 1 < argc) outPrefix = argv[++i];
        else if (a == "--width" && i + 1 < argc) width = std::max(16, std::atoi(argv[++i]));
        else if (a == "--height" && i + 1 < argc) height = std::max(16, std::atoi(argv[++i]));
        else if (a == "--spp" && i + 1 < argc) spp = std::max(1, std::atoi(argv[++i]));
        else if (a == "--bounces" && i + 1 < argc) maxBounces = std::max(1, std::atoi(argv[++i]));
    }

    auto tLoad0 = std::chrono::steady_clock::now();
    Scene scene;
    std::string err;
    if (!scene.loadFromFile(scenePath, err)) {
        std::cerr << "[RaySeed CPU] Failed to load scene: " << err << "\n";
        return 1;
    }

    CpuScene cs;
    scene.packGpuBuffers(cs.objs, cs.mats, cs.lights, cs.bvh, cs.cam, cs.env);
    cs.infiniteGround = cs.env.infiniteGround;
    cs.meshes = scene.meshAssets;
    cs.verts = scene.meshVerts;
    cs.normals = scene.meshNormals;
    cs.uvs = scene.meshUvs;
    cs.indices = scene.meshIndices;
    cs.matTex.resize(scene.materials.size());
    for (size_t i = 0; i < scene.materials.size(); ++i) cs.matTex[i] = scene.materials[i].albedoTexture;
    if (!cs.env.hdriPath.empty()) cs.hasHdri = cs.hdri.loadRadianceHdr(cs.env.hdriPath);
    double loadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tLoad0).count();

    int threads = 1;
#ifdef _OPENMP
    threads = omp_get_max_threads();
#endif
    std::cout << "[RaySeed CPU] Scene: " << scenePath
              << " | objs=" << cs.objs.size()
              << " mats=" << cs.mats.size()
              << " lights=" << cs.lights.size()
              << " meshes=" << cs.meshes.size()
              << " bvh=" << cs.bvh.size()
              << " hdri=" << (cs.hasHdri ? "yes" : "procedural")
              << " | " << width << "x" << height << " @ " << spp << " spp"
              << " bounces=" << maxBounces
              << " threads=" << threads
              << " load=" << loadMs << " ms\n";

    std::vector<float> bufColor(size_t(width) * size_t(height) * 3, 0.0f);
    std::vector<float> bufAlbedo(size_t(width) * size_t(height) * 3, 0.0f);
    std::vector<float> bufNormal(size_t(width) * size_t(height) * 3, 0.0f);

    Vec3 right, up, forward;
    cs.cam.getBasis(right, up, forward);
    float aspect = float(width) / float(height);
    float tanHalfFov = std::tan(cs.cam.fovDeg * 0.5f * kPi / 180.0f);
    Vec3 sunDir = normalize(cs.env.sunDir);
    float cosSun = std::cos(0.025f);

    auto tPt0 = std::chrono::steady_clock::now();

    #pragma omp parallel for schedule(dynamic, 4)
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            Rng rng(uint32_t(y * 1973u ^ x * 9277u ^ 26699u) | 1u);
            Vec3 accColor(0, 0, 0), accAlbedo(0, 0, 0), accNormal(0, 0, 0);

            for (int s = 0; s < spp; ++s) {
                float u = ((float(x) + rng.nextF()) / float(width) * 2.0f - 1.0f) * aspect * tanHalfFov;
                float v = (1.0f - (float(y) + rng.nextF()) / float(height) * 2.0f) * tanHalfFov;
                Ray ray{ cs.cam.position, normalize(forward + right * u + up * v) };

                Vec3 throughput(1, 1, 1), radiance(0, 0, 0);
                bool aovWritten = false;

                for (int b = 0; b < maxBounces; ++b) {
                    Hit h = cs.trace(ray);
                    if (!h.hit) {
                        Vec3 sky = cs.evalSky(ray.d);
                        if (!aovWritten) { accAlbedo = accAlbedo + clampVec(sky, 1.0f); aovWritten = true; }
                        radiance = radiance + mul3(throughput, sky);
                        break;
                    }

                    Vec3 albedo, emissive;
                    float metallic, roughness, transmission;
                    cs.evalMaterial(h, albedo, metallic, roughness, transmission, emissive);

                    if (!aovWritten) {
                        accAlbedo = accAlbedo + (transmission > 0.2f ? Vec3(0.92f, 0.96f, 0.98f) : albedo);
                        accNormal = accNormal + h.normal;
                        aovWritten = true;
                    }

                    radiance = radiance + mul3(throughput, emissive);

                    if (transmission > 0.5f) {
                        float ior = 1.50f;
                        float eta = h.frontFace ? (1.0f / ior) : ior;
                        float cosI = clampf(-dot(ray.d, h.normal), 0.0f, 1.0f);
                        float reflP = schlickDielectric(cosI, ior);
                        Vec3 refrDir;
                        if (!refractVec(ray.d, h.normal, eta, refrDir) || rng.nextF() < reflP) {
                            ray = Ray{h.pos + h.normal * 1.5e-3f, reflectVec(ray.d, h.normal)};
                        } else {
                            if (h.frontFace) throughput = mul3(throughput, lerp3(Vec3(1, 1, 1), albedo, 0.55f));
                            ray = Ray{h.pos - h.normal * 1.5e-3f, refrDir};
                        }
                        continue;
                    }

                    // Direct Sun lighting
                    {
                        Vec3 lDir = sampleCone(sunDir, cosSun, rng);
                        float ndl = dot(h.normal, lDir);
                        if (ndl > 0.0f) {
                            Vec3 sh = cs.traceShadow(Ray{h.pos + h.normal * 1.5e-3f, lDir});
                            if (max3(sh) > 0.001f) {
                                Vec3 diffCol = albedo * (1.0f - metallic) * (1.0f / kPi);
                                radiance = radiance + mul3(throughput, mul3(diffCol, mul3(cs.env.sunColor * (cs.env.sunIntensity * 0.45f * ndl), sh)));
                            }
                        }
                    }

                    // Direct Point/Spot lights
                    for (const auto& l : cs.lights) {
                        Vec3 lPos(l.pos_radius.x, l.pos_radius.y, l.pos_radius.z);
                        Vec3 toL = lPos - h.pos;
                        float dist2 = std::max(dot(toL, toL), 0.04f);
                        float dist = std::sqrt(dist2);
                        Vec3 lDir = toL * (1.0f / dist);
                        float ndl = dot(h.normal, lDir);
                        if (ndl > 0.0f) {
                            Vec3 sh = cs.traceShadow(Ray{h.pos + h.normal * 1.5e-3f, lDir}, dist - 0.05f);
                            if (max3(sh) > 0.001f) {
                                Vec3 lCol(l.color_intensity.x, l.color_intensity.y, l.color_intensity.z);
                                float inten = l.color_intensity.w;
                                Vec3 diffCol = albedo * (1.0f - metallic) * (1.0f / kPi);
                                radiance = radiance + mul3(throughput, mul3(diffCol, mul3(lCol * (inten * ndl / dist2), sh)));
                            }
                        }
                    }

                    Vec3 viewDir = ray.d * -1.0f;
                    float ndv = std::max(0.001f, dot(h.normal, viewDir));
                    Vec3 f0 = lerp3(Vec3(0.04f, 0.04f, 0.04f), albedo, metallic);
                    Vec3 F = fresnelSchlick(ndv, f0);
                    float specProb = clampf(max3(F) * (1.0f - 0.5f * roughness) + metallic * 0.5f, 0.05f, 0.96f);

                    Vec3 nextDir;
                    if (rng.nextF() < specProb) {
                        Vec3 halfV = sampleGGX(h.normal, roughness, rng);
                        nextDir = reflectVec(ray.d, halfV);
                        if (dot(nextDir, h.normal) <= 0.0f) break;
                        throughput = mul3(throughput, F * (1.0f / specProb));
                    } else {
                        nextDir = cosineHemisphere(h.normal, rng);
                        throughput = mul3(throughput, albedo * (1.0f - metallic) * (1.0f / (1.0f - specProb)));
                    }

                    if (b >= 1) {
                        float p = clampf(max3(throughput), 0.05f, 0.95f);
                        if (rng.nextF() > p) break;
                        throughput = throughput * (1.0f / p);
                    }

                    ray = Ray{h.pos + h.normal * 1.5e-3f, nextDir};
                }

                accColor = accColor + clampVec(radiance, 18.0f);
            }

            float invSpp = 1.0f / float(spp);
            size_t idx = (size_t(y) * size_t(width) + size_t(x)) * 3;
            bufColor[idx + 0]  = accColor.x * invSpp;
            bufColor[idx + 1]  = accColor.y * invSpp;
            bufColor[idx + 2]  = accColor.z * invSpp;
            bufAlbedo[idx + 0] = accAlbedo.x * invSpp;
            bufAlbedo[idx + 1] = accAlbedo.y * invSpp;
            bufAlbedo[idx + 2] = accAlbedo.z * invSpp;
            Vec3 n = accNormal * invSpp;
            float nLen = std::sqrt(dot(n, n));
            if (nLen > 1e-5f) n = n * (1.0f / nLen);
            bufNormal[idx + 0] = n.x;
            bufNormal[idx + 1] = n.y;
            bufNormal[idx + 2] = n.z;
        }
    }

    double ptMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tPt0).count();
    writePpm(outPrefix + "_raw.ppm", width, height, bufColor, cs.env.exposure);

    std::vector<float> bufDenoised;
    double oidnMs = 0.0;
    bool oidnOk = runOidn(width, height, bufColor, bufAlbedo, bufNormal, bufDenoised, oidnMs);
    if (oidnOk) writePpm(outPrefix + "_oidn.ppm", width, height, bufDenoised, cs.env.exposure);

    double totalMs = loadMs + ptMs + oidnMs;
    std::cout << "[RaySeed CPU] DONE | pt=" << ptMs << " ms"
              << " | oidn=" << oidnMs << " ms (" << (oidnOk ? "OK" : "FAIL") << ")"
              << " | total=" << totalMs << " ms (" << (totalMs / 1000.0) << " s)\n";
    return oidnOk ? 0 : 2;
}
