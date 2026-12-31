#pragma once
#include "json_lite.hpp"
#include "math_types.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace aether {

struct ProcMesh {
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec4> uvs; // xy = uv0
    std::vector<uint32_t> indices;
    Vec3 aabbMin{ 1e30f,  1e30f,  1e30f};
    Vec3 aabbMax{-1e30f, -1e30f, -1e30f};

    void clear() {
        positions.clear();
        normals.clear();
        uvs.clear();
        indices.clear();
        aabbMin = { 1e30f,  1e30f,  1e30f};
        aabbMax = {-1e30f, -1e30f, -1e30f};
    }

    void append(const ProcMesh& other) {
        uint32_t base = uint32_t(positions.size());
        positions.insert(positions.end(), other.positions.begin(), other.positions.end());
        normals.insert(normals.end(), other.normals.begin(), other.normals.end());
        uvs.insert(uvs.end(), other.uvs.begin(), other.uvs.end());
        indices.reserve(indices.size() + other.indices.size());
        for (uint32_t idx : other.indices) indices.push_back(base + idx);
    }

    void computeBounds() {
        if (positions.empty()) {
            aabbMin = {-0.5f, -0.5f, -0.5f};
            aabbMax = { 0.5f,  0.5f,  0.5f};
            return;
        }
        aabbMin = { 1e30f,  1e30f,  1e30f};
        aabbMax = {-1e30f, -1e30f, -1e30f};
        for (const auto& p : positions) {
            aabbMin.x = std::min(aabbMin.x, p.x);
            aabbMin.y = std::min(aabbMin.y, p.y);
            aabbMin.z = std::min(aabbMin.z, p.z);
            aabbMax.x = std::max(aabbMax.x, p.x);
            aabbMax.y = std::max(aabbMax.y, p.y);
            aabbMax.z = std::max(aabbMax.z, p.z);
        }
    }

    void recomputeSmoothNormals() {
        normals.assign(positions.size(), Vec3(0, 0, 0));
        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            uint32_t i0 = indices[i], i1 = indices[i + 1], i2 = indices[i + 2];
            if (i0 >= positions.size() || i1 >= positions.size() || i2 >= positions.size()) continue;
            Vec3 fn = cross(positions[i1] - positions[i0], positions[i2] - positions[i0]);
            normals[i0] = normals[i0] + fn;
            normals[i1] = normals[i1] + fn;
            normals[i2] = normals[i2] + fn;
        }
        for (auto& n : normals) {
            float l = length(n);
            n = (l > 1e-6f) ? (n / l) : Vec3(0, 1, 0);
        }
    }

    void recomputeFlatNormals() {
        std::vector<Vec3> np;
        std::vector<Vec3> nn;
        std::vector<Vec4> nu;
        std::vector<uint32_t> ni;
        np.reserve(indices.size());
        nn.reserve(indices.size());
        nu.reserve(indices.size());
        ni.reserve(indices.size());
        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            uint32_t i0 = indices[i], i1 = indices[i + 1], i2 = indices[i + 2];
            if (i0 >= positions.size() || i1 >= positions.size() || i2 >= positions.size()) continue;
            Vec3 p0 = positions[i0], p1 = positions[i1], p2 = positions[i2];
            Vec3 fn = cross(p1 - p0, p2 - p0);
            float l = length(fn);
            fn = (l > 1e-6f) ? (fn / l) : Vec3(0, 1, 0);
            uint32_t b = uint32_t(np.size());
            np.push_back(p0); np.push_back(p1); np.push_back(p2);
            nn.push_back(fn); nn.push_back(fn); nn.push_back(fn);
            nu.push_back(i0 < uvs.size() ? uvs[i0] : Vec4(0, 0, 0, 0));
            nu.push_back(i1 < uvs.size() ? uvs[i1] : Vec4(0, 0, 0, 0));
            nu.push_back(i2 < uvs.size() ? uvs[i2] : Vec4(0, 0, 0, 0));
            ni.push_back(b); ni.push_back(b + 1); ni.push_back(b + 2);
        }
        positions.swap(np);
        normals.swap(nn);
        uvs.swap(nu);
        indices.swap(ni);
    }

    void generateBoxUVs() {
        uvs.resize(positions.size(), Vec4(0, 0, 0, 0));
        if (normals.size() != positions.size()) recomputeSmoothNormals();
        for (size_t i = 0; i < positions.size(); ++i) {
            const Vec3& p = positions[i];
            const Vec3& n = normals[i];
            float ax = std::fabs(n.x), ay = std::fabs(n.y), az = std::fabs(n.z);
            if (ay >= ax && ay >= az) uvs[i] = Vec4(p.x, p.z, 0.0f, 0.0f);
            else if (ax >= ay && ax >= az) uvs[i] = Vec4(p.z, p.y, 0.0f, 0.0f);
            else uvs[i] = Vec4(p.x, p.y, 0.0f, 0.0f);
        }
    }

    void weldVertices(float eps = 1e-4f) {
        if (positions.empty()) return;
        float invEps = 1.0f / std::max(eps, 1e-6f);
        struct Key {
            int64_t x, y, z;
            bool operator<(const Key& o) const {
                if (x != o.x) return x < o.x;
                if (y != o.y) return y < o.y;
                return z < o.z;
            }
        };
        std::map<Key, uint32_t> table;
        std::vector<Vec3> np;
        std::vector<Vec4> nu;
        std::vector<uint32_t> remap(positions.size(), 0);
        for (size_t i = 0; i < positions.size(); ++i) {
            const Vec3& p = positions[i];
            Key k{int64_t(std::llround(p.x * invEps)),
                  int64_t(std::llround(p.y * invEps)),
                  int64_t(std::llround(p.z * invEps))};
            auto it = table.find(k);
            if (it == table.end()) {
                uint32_t id = uint32_t(np.size());
                table[k] = id;
                np.push_back(p);
                nu.push_back(i < uvs.size() ? uvs[i] : Vec4(0, 0, 0, 0));
                remap[i] = id;
            } else {
                remap[i] = it->second;
            }
        }
        std::vector<uint32_t> ni;
        ni.reserve(indices.size());
        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            uint32_t a = remap[indices[i]], b = remap[indices[i + 1]], c = remap[indices[i + 2]];
            if (a != b && b != c && c != a) {
                ni.push_back(a); ni.push_back(b); ni.push_back(c);
            }
        }
        positions.swap(np);
        uvs.swap(nu);
        indices.swap(ni);
        recomputeSmoothNormals();
    }
};

namespace mesh_ops {

inline constexpr float kPi = 3.14159265358979323846f;

inline Vec3 jsonVec3(const Json& j, Vec3 def) {
    if (!j.isArray() || j.aval.size() < 3) return def;
    return {j.at(0).asFloat(def.x), j.at(1).asFloat(def.y), j.at(2).asFloat(def.z)};
}

// ---------------- Primitives ----------------

inline ProcMesh makeBox(Vec3 size, int sx = 1, int sy = 1, int sz = 1) {
    ProcMesh m;
    sx = std::clamp(sx, 1, 64);
    sy = std::clamp(sy, 1, 64);
    sz = std::clamp(sz, 1, 64);
    Vec3 h = size * 0.5f;
    auto addFace = [&](Vec3 origin, Vec3 uDir, Vec3 vDir, int nu, int nv) {
        uint32_t base = uint32_t(m.positions.size());
        Vec3 n = normalize(cross(uDir, vDir));
        for (int iv = 0; iv <= nv; ++iv) {
            float fv = float(iv) / float(nv);
            for (int iu = 0; iu <= nu; ++iu) {
                float fu = float(iu) / float(nu);
                Vec3 p = origin + uDir * fu + vDir * fv;
                m.positions.push_back(p);
                m.normals.push_back(n);
                m.uvs.push_back(Vec4(fu, fv, 0, 0));
            }
        }
        int stride = nu + 1;
        for (int iv = 0; iv < nv; ++iv) {
            for (int iu = 0; iu < nu; ++iu) {
                uint32_t a = base + uint32_t(iv * stride + iu);
                uint32_t b = a + 1;
                uint32_t c = a + uint32_t(stride);
                uint32_t d = c + 1;
                m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(d);
                m.indices.push_back(a); m.indices.push_back(d); m.indices.push_back(c);
            }
        }
    };
    addFace({-h.x, -h.y,  h.z}, { size.x, 0, 0}, {0,  size.y, 0}, sx, sy); // +Z
    addFace({ h.x, -h.y, -h.z}, {-size.x, 0, 0}, {0,  size.y, 0}, sx, sy); // -Z
    addFace({ h.x, -h.y,  h.z}, {0, 0, -size.z}, {0,  size.y, 0}, sz, sy); // +X
    addFace({-h.x, -h.y, -h.z}, {0, 0,  size.z}, {0,  size.y, 0}, sz, sy); // -X
    addFace({-h.x,  h.y,  h.z}, { size.x, 0, 0}, {0, 0, -size.z}, sx, sz); // +Y
    addFace({-h.x, -h.y, -h.z}, { size.x, 0, 0}, {0, 0,  size.z}, sx, sz); // -Y
    m.computeBounds();
    return m;
}

inline ProcMesh makeRoundedBox(Vec3 size, float bevel, int segments = 4) {
    segments = std::clamp(segments, 1, 16);
    float maxB = 0.49f * std::min({std::fabs(size.x), std::fabs(size.y), std::fabs(size.z)});
    float r = std::clamp(bevel, 0.0f, maxB);
    if (r < 1e-5f) return makeBox(size, 1, 1, 1);
    int grid = segments * 2 + 1;
    ProcMesh m = makeBox({2.0f, 2.0f, 2.0f}, grid, grid, grid);
    Vec3 inner = {std::max(size.x * 0.5f - r, 0.0f),
                  std::max(size.y * 0.5f - r, 0.0f),
                  std::max(size.z * 0.5f - r, 0.0f)};
    for (size_t i = 0; i < m.positions.size(); ++i) {
        Vec3 c = m.positions[i]; // on unit cube [-1, 1]^3
        // Clamp to inner box core and push out by bevel radius along normalized corner direction
        Vec3 q = {c.x * (inner.x + r), c.y * (inner.y + r), c.z * (inner.z + r)};
        Vec3 clamped = {std::clamp(q.x, -inner.x, inner.x),
                        std::clamp(q.y, -inner.y, inner.y),
                        std::clamp(q.z, -inner.z, inner.z)};
        Vec3 d = q - clamped;
        float dl = length(d);
        if (dl > 1e-6f) {
            Vec3 n = d / dl;
            m.positions[i] = clamped + n * r;
            m.normals[i] = n;
        } else {
            m.positions[i] = q;
        }
    }
    m.weldVertices(1e-5f);
    m.generateBoxUVs();
    m.computeBounds();
    return m;
}

inline ProcMesh makeSphere(float radius, int rings = 16, int sectors = 24) {
    ProcMesh m;
    rings = std::clamp(rings, 4, 96);
    sectors = std::clamp(sectors, 6, 128);
    radius = std::max(radius, 1e-4f);
    for (int r = 0; r <= rings; ++r) {
        float v = float(r) / float(rings);
        float phi = v * kPi;
        float sp = std::sin(phi), cp = std::cos(phi);
        for (int s = 0; s <= sectors; ++s) {
            float u = float(s) / float(sectors);
            float theta = u * 2.0f * kPi;
            Vec3 n(sp * std::cos(theta), cp, sp * std::sin(theta));
            m.positions.push_back(n * radius);
            m.normals.push_back(n);
            m.uvs.push_back(Vec4(u, v, 0, 0));
        }
    }
    int stride = sectors + 1;
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < sectors; ++s) {
            uint32_t a = uint32_t(r * stride + s);
            uint32_t b = a + 1;
            uint32_t c = a + uint32_t(stride);
            uint32_t d = c + 1;
            if (r > 0)         { m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(c); }
            if (r < rings - 1) { m.indices.push_back(b); m.indices.push_back(d); m.indices.push_back(c); }
        }
    }
    m.computeBounds();
    return m;
}

inline ProcMesh makeIcosphere(float radius, int subdivisions = 2) {
    ProcMesh m;
    subdivisions = std::clamp(subdivisions, 0, 5);
    radius = std::max(radius, 1e-4f);
    const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
    std::vector<Vec3> verts = {
        {-1,  t,  0}, { 1,  t,  0}, {-1, -t,  0}, { 1, -t,  0},
        { 0, -1,  t}, { 0,  1,  t}, { 0, -1, -t}, { 0,  1, -t},
        { t,  0, -1}, { t,  0,  1}, {-t,  0, -1}, {-t,  0,  1}
    };
    for (auto& v : verts) v = normalize(v);
    std::vector<uint32_t> tris = {
        0,11,5, 0,5,1, 0,1,7, 0,7,10, 0,10,11,
        1,5,9, 5,11,4, 11,10,2, 10,7,6, 7,1,8,
        3,9,4, 3,4,2, 3,2,6, 3,6,8, 3,8,9,
        4,9,5, 2,4,11, 6,2,10, 8,6,7, 9,8,1
    };
    for (int sub = 0; sub < subdivisions; ++sub) {
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> midCache;
        auto getMid = [&](uint32_t a, uint32_t b) -> uint32_t {
            auto key = (a < b) ? std::make_pair(a, b) : std::make_pair(b, a);
            auto it = midCache.find(key);
            if (it != midCache.end()) return it->second;
            uint32_t id = uint32_t(verts.size());
            verts.push_back(normalize((verts[a] + verts[b]) * 0.5f));
            midCache[key] = id;
            return id;
        };
        std::vector<uint32_t> nextTris;
        nextTris.reserve(tris.size() * 4);
        for (size_t i = 0; i + 2 < tris.size(); i += 3) {
            uint32_t a = tris[i], b = tris[i + 1], c = tris[i + 2];
            uint32_t ab = getMid(a, b), bc = getMid(b, c), ca = getMid(c, a);
            nextTris.insert(nextTris.end(), {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca});
        }
        tris.swap(nextTris);
    }
    m.positions.reserve(verts.size());
    m.normals.reserve(verts.size());
    for (const auto& v : verts) {
        m.positions.push_back(v * radius);
        m.normals.push_back(v);
    }
    m.indices = std::move(tris);
    m.generateBoxUVs();
    m.computeBounds();
    return m;
}

inline ProcMesh makeCylinder(float rTop, float rBot, float height, int segments = 24, bool caps = true) {
    ProcMesh m;
    segments = std::clamp(segments, 3, 128);
    rTop = std::max(rTop, 0.0f);
    rBot = std::max(rBot, 0.0f);
    float hh = std::max(height, 1e-4f) * 0.5f;
    float slope = (rBot - rTop) / std::max(height, 1e-4f);

    uint32_t sideBase = 0;
    for (int i = 0; i <= segments; ++i) {
        float u = float(i) / float(segments);
        float a = u * 2.0f * kPi;
        float ca = std::cos(a), sa = std::sin(a);
        Vec3 n = normalize(Vec3(ca, slope, sa));
        m.positions.push_back({rBot * ca, -hh, rBot * sa});
        m.normals.push_back(n);
        m.uvs.push_back(Vec4(u, 0, 0, 0));
        m.positions.push_back({rTop * ca,  hh, rTop * sa});
        m.normals.push_back(n);
        m.uvs.push_back(Vec4(u, 1, 0, 0));
    }
    for (int i = 0; i < segments; ++i) {
        uint32_t a = sideBase + uint32_t(i * 2);
        uint32_t b = a + 1;
        uint32_t c = a + 2;
        uint32_t d = a + 3;
        m.indices.push_back(a); m.indices.push_back(c); m.indices.push_back(d);
        m.indices.push_back(a); m.indices.push_back(d); m.indices.push_back(b);
    }
    if (caps) {
        if (rTop > 1e-5f) {
            uint32_t center = uint32_t(m.positions.size());
            m.positions.push_back({0, hh, 0}); m.normals.push_back({0, 1, 0}); m.uvs.push_back(Vec4(0.5f, 0.5f, 0, 0));
            uint32_t ring = uint32_t(m.positions.size());
            for (int i = 0; i <= segments; ++i) {
                float a = float(i) / float(segments) * 2.0f * kPi;
                float ca = std::cos(a), sa = std::sin(a);
                m.positions.push_back({rTop * ca, hh, rTop * sa});
                m.normals.push_back({0, 1, 0});
                m.uvs.push_back(Vec4(0.5f + 0.5f * ca, 0.5f + 0.5f * sa, 0, 0));
            }
            for (int i = 0; i < segments; ++i) {
                m.indices.push_back(center); m.indices.push_back(ring + uint32_t(i + 1)); m.indices.push_back(ring + uint32_t(i));
            }
        }
        if (rBot > 1e-5f) {
            uint32_t center = uint32_t(m.positions.size());
            m.positions.push_back({0, -hh, 0}); m.normals.push_back({0, -1, 0}); m.uvs.push_back(Vec4(0.5f, 0.5f, 0, 0));
            uint32_t ring = uint32_t(m.positions.size());
            for (int i = 0; i <= segments; ++i) {
                float a = float(i) / float(segments) * 2.0f * kPi;
                float ca = std::cos(a), sa = std::sin(a);
                m.positions.push_back({rBot * ca, -hh, rBot * sa});
                m.normals.push_back({0, -1, 0});
                m.uvs.push_back(Vec4(0.5f + 0.5f * ca, 0.5f + 0.5f * sa, 0, 0));
            }
            for (int i = 0; i < segments; ++i) {
                m.indices.push_back(center); m.indices.push_back(ring + uint32_t(i)); m.indices.push_back(ring + uint32_t(i + 1));
            }
        }
    }
    m.computeBounds();
    return m;
}

inline ProcMesh makeTorus(float majorR, float minorR, int majSeg = 32, int minSeg = 16) {
    ProcMesh m;
    majSeg = std::clamp(majSeg, 6, 128);
    minSeg = std::clamp(minSeg, 4, 64);
    majorR = std::max(majorR, 1e-4f);
    minorR = std::max(minorR, 1e-4f);
    for (int i = 0; i <= majSeg; ++i) {
        float u = float(i) / float(majSeg);
        float phi = u * 2.0f * kPi;
        float cp = std::cos(phi), sp = std::sin(phi);
        for (int j = 0; j <= minSeg; ++j) {
            float v = float(j) / float(minSeg);
            float theta = v * 2.0f * kPi;
            float ct = std::cos(theta), st = std::sin(theta);
            float r = majorR + minorR * ct;
            Vec3 p(r * cp, minorR * st, r * sp);
            Vec3 n = normalize(Vec3(ct * cp, st, ct * sp));
            m.positions.push_back(p);
            m.normals.push_back(n);
            m.uvs.push_back(Vec4(u, v, 0, 0));
        }
    }
    int stride = minSeg + 1;
    for (int i = 0; i < majSeg; ++i) {
        for (int j = 0; j < minSeg; ++j) {
            uint32_t a = uint32_t(i * stride + j);
            uint32_t b = a + 1;
            uint32_t c = a + uint32_t(stride);
            uint32_t d = c + 1;
            m.indices.push_back(a); m.indices.push_back(c); m.indices.push_back(d);
            m.indices.push_back(a); m.indices.push_back(d); m.indices.push_back(b);
        }
    }
    m.computeBounds();
    return m;
}

inline ProcMesh makeCapsule(float radius, float height, int segments = 24, int rings = 8) {
    ProcMesh m;
    segments = std::clamp(segments, 6, 96);
    rings = std::clamp(rings, 2, 32);
    radius = std::max(radius, 1e-4f);
    float cylH = std::max(height - 2.0f * radius, 0.0f);
    float hh = cylH * 0.5f;
    std::vector<std::pair<float, float>> prof;
    for (int i = 0; i <= rings; ++i) {
        float a = -kPi * 0.5f + (float(i) / float(rings)) * (kPi * 0.5f);
        prof.push_back({radius * std::cos(a), -hh + radius * std::sin(a)});
    }
    for (int i = 0; i <= rings; ++i) {
        float a = (float(i) / float(rings)) * (kPi * 0.5f);
        prof.push_back({radius * std::cos(a), hh + radius * std::sin(a)});
    }
    for (size_t ri = 0; ri < prof.size(); ++ri) {
        float r = prof[ri].first, y = prof[ri].second;
        float v = float(ri) / float(prof.size() - 1);
        for (int s = 0; s <= segments; ++s) {
            float u = float(s) / float(segments);
            float theta = u * 2.0f * kPi;
            m.positions.push_back({r * std::cos(theta), y, r * std::sin(theta)});
            m.normals.push_back({0, 1, 0});
            m.uvs.push_back(Vec4(u, v, 0, 0));
        }
    }
    int stride = segments + 1;
    for (size_t ri = 0; ri + 1 < prof.size(); ++ri) {
        for (int s = 0; s < segments; ++s) {
            uint32_t a = uint32_t(ri * stride + s);
            uint32_t b = a + 1;
            uint32_t c = a + uint32_t(stride);
            uint32_t d = c + 1;
            m.indices.push_back(a); m.indices.push_back(c); m.indices.push_back(d);
            m.indices.push_back(a); m.indices.push_back(d); m.indices.push_back(b);
        }
    }
    m.weldVertices(1e-5f);
    m.recomputeSmoothNormals();
    m.computeBounds();
    return m;
}

inline ProcMesh makeLathe(const std::vector<std::pair<float, float>>& profile, int segments = 32) {
    ProcMesh m;
    if (profile.size() < 2) return m;
    segments = std::clamp(segments, 4, 128);
    for (size_t ri = 0; ri < profile.size(); ++ri) {
        float r = std::max(profile[ri].first, 0.0f);
        float y = profile[ri].second;
        float v = float(ri) / float(profile.size() - 1);
        for (int s = 0; s <= segments; ++s) {
            float u = float(s) / float(segments);
            float theta = u * 2.0f * kPi;
            m.positions.push_back({r * std::cos(theta), y, r * std::sin(theta)});
            m.normals.push_back({0, 1, 0});
            m.uvs.push_back(Vec4(u, v, 0, 0));
        }
    }
    int stride = segments + 1;
    for (size_t ri = 0; ri + 1 < profile.size(); ++ri) {
        for (int s = 0; s < segments; ++s) {
            uint32_t a = uint32_t(ri * stride + s);
            uint32_t b = a + 1;
            uint32_t c = a + uint32_t(stride);
            uint32_t d = c + 1;
            m.indices.push_back(a); m.indices.push_back(c); m.indices.push_back(d);
            m.indices.push_back(a); m.indices.push_back(d); m.indices.push_back(b);
        }
    }
    m.weldVertices(1e-5f);
    m.recomputeSmoothNormals();
    m.computeBounds();
    return m;
}

inline ProcMesh makeExtrudePolygon(const std::vector<std::pair<float, float>>& pts, float height, float bevel = 0.0f) {
    ProcMesh m;
    if (pts.size() < 3) return m;
    float hh = std::max(height, 1e-4f) * 0.5f;
    float bv = std::clamp(bevel, 0.0f, hh * 0.45f);
    // Compute 2D centroid for simple fan triangulation (convex/star-shaped) + inset for bevel
    float cx = 0.0f, cz = 0.0f;
    for (const auto& p : pts) { cx += p.first; cz += p.second; }
    cx /= float(pts.size()); cz /= float(pts.size());

    auto makeRing = [&](float y, float insetScale) {
        uint32_t base = uint32_t(m.positions.size());
        for (const auto& p : pts) {
            float x = cx + (p.first - cx) * insetScale;
            float z = cz + (p.second - cz) * insetScale;
            m.positions.push_back({x, y, z});
            m.normals.push_back({0, 1, 0});
            m.uvs.push_back(Vec4(x, z, 0, 0));
        }
        return base;
    };

    std::vector<uint32_t> rings;
    if (bv > 1e-5f) {
        rings.push_back(makeRing(-hh, 0.92f));
        rings.push_back(makeRing(-hh + bv, 1.0f));
        rings.push_back(makeRing( hh - bv, 1.0f));
        rings.push_back(makeRing( hh, 0.92f));
    } else {
        rings.push_back(makeRing(-hh, 1.0f));
        rings.push_back(makeRing( hh, 1.0f));
    }

    uint32_t n = uint32_t(pts.size());
    for (size_t ri = 0; ri + 1 < rings.size(); ++ri) {
        uint32_t r0 = rings[ri], r1 = rings[ri + 1];
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t j = (i + 1) % n;
            m.indices.push_back(r0 + i); m.indices.push_back(r0 + j); m.indices.push_back(r1 + j);
            m.indices.push_back(r0 + i); m.indices.push_back(r1 + j); m.indices.push_back(r1 + i);
        }
    }
    // Bottom & top caps
    uint32_t botC = uint32_t(m.positions.size());
    m.positions.push_back({cx, -hh, cz}); m.normals.push_back({0, -1, 0}); m.uvs.push_back(Vec4(cx, cz, 0, 0));
    uint32_t topC = uint32_t(m.positions.size());
    m.positions.push_back({cx,  hh, cz}); m.normals.push_back({0,  1, 0}); m.uvs.push_back(Vec4(cx, cz, 0, 0));
    uint32_t botR = rings.front(), topR = rings.back();
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t j = (i + 1) % n;
        m.indices.push_back(botC); m.indices.push_back(botR + j); m.indices.push_back(botR + i);
        m.indices.push_back(topC); m.indices.push_back(topR + i); m.indices.push_back(topR + j);
    }
    m.recomputeFlatNormals();
    m.generateBoxUVs();
    m.computeBounds();
    return m;
}

inline ProcMesh makeSweepTube(const std::vector<Vec3>& path, float radius, int sides = 16, bool closed = false) {
    ProcMesh m;
    if (path.size() < 2) return m;
    sides = std::clamp(sides, 3, 64);
    radius = std::max(radius, 1e-4f);

    Vec3 prevT = normalize(path[1] - path[0]);
    Vec3 upRef = (std::fabs(prevT.y) < 0.9f) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
    Vec3 curN = normalize(cross(prevT, upRef));
    Vec3 curB = normalize(cross(prevT, curN));

    for (size_t i = 0; i < path.size(); ++i) {
        Vec3 tang;
        if (i == 0) tang = normalize(path[1] - path[0]);
        else if (i + 1 == path.size()) tang = normalize(path[i] - path[i - 1]);
        else tang = normalize(path[i + 1] - path[i - 1]);
        if (length(tang) < 1e-6f) tang = prevT;
        // Parallel transport frame to avoid twisting
        Vec3 axis = cross(prevT, tang);
        float sinA = length(axis);
        if (sinA > 1e-5f) {
            curN = normalize(curN - tang * dot(curN, tang));
            curB = normalize(cross(tang, curN));
        }
        prevT = tang;
        float v = float(i) / float(path.size() - 1);
        for (int s = 0; s <= sides; ++s) {
            float u = float(s) / float(sides);
            float a = u * 2.0f * kPi;
            Vec3 radial = curN * std::cos(a) + curB * std::sin(a);
            m.positions.push_back(path[i] + radial * radius);
            m.normals.push_back(radial);
            m.uvs.push_back(Vec4(u, v, 0, 0));
        }
    }
    int stride = sides + 1;
    size_t segs = closed ? path.size() : (path.size() - 1);
    for (size_t i = 0; i < segs; ++i) {
        size_t ni = (i + 1) % path.size();
        for (int s = 0; s < sides; ++s) {
            uint32_t a = uint32_t(i * stride + s);
            uint32_t b = a + 1;
            uint32_t c = uint32_t(ni * stride + s);
            uint32_t d = c + 1;
            m.indices.push_back(a); m.indices.push_back(c); m.indices.push_back(d);
            m.indices.push_back(a); m.indices.push_back(d); m.indices.push_back(b);
        }
    }
    m.computeBounds();
    return m;
}

// ---------------- Topology Modifiers ----------------

inline void applyTransform(ProcMesh& m, const Vec3& pos, const Vec3& rot, const Vec3& scl) {
    Mat4 mat = Mat4::trs(pos, rot, scl);
    for (auto& p : m.positions) {
        p = Vec3(mat.m[0] * p.x + mat.m[4] * p.y + mat.m[8]  * p.z + mat.m[12],
                 mat.m[1] * p.x + mat.m[5] * p.y + mat.m[9]  * p.z + mat.m[13],
                 mat.m[2] * p.x + mat.m[6] * p.y + mat.m[10] * p.z + mat.m[14]);
    }
    m.recomputeSmoothNormals();
    m.computeBounds();
}

// Loop Subdivision Surface (smooth organic curvature) or flat subdivision (adds sculpting density)
inline void applySubdivide(ProcMesh& m, int levels = 1, bool smooth = true) {
    levels = std::clamp(levels, 1, 4);
    if (smooth) m.weldVertices(1e-5f);
    for (int lv = 0; lv < levels; ++lv) {
        if (m.indices.size() > 120000) break; // safety cap against accidental explosion
        size_t oldVCount = m.positions.size();
        // Build edge -> opposite vertices map for Loop weights
        struct EdgeInfo {
            uint32_t midIdx = 0;
            uint32_t opp0 = UINT32_MAX;
            uint32_t opp1 = UINT32_MAX;
            int count = 0;
        };
        std::map<std::pair<uint32_t, uint32_t>, EdgeInfo> edges;
        std::vector<std::vector<uint32_t>> adj(oldVCount);
        auto addAdj = [&](uint32_t u, uint32_t v) {
            auto& vec = adj[u];
            if (std::find(vec.begin(), vec.end(), v) == vec.end()) vec.push_back(v);
        };
        auto regEdge = [&](uint32_t a, uint32_t b, uint32_t opp) {
            addAdj(a, b); addAdj(b, a);
            auto key = (a < b) ? std::make_pair(a, b) : std::make_pair(b, a);
            auto& e = edges[key];
            if (e.count == 0) e.opp0 = opp;
            else if (e.count == 1) e.opp1 = opp;
            e.count++;
        };
        for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
            uint32_t a = m.indices[i], b = m.indices[i + 1], c = m.indices[i + 2];
            regEdge(a, b, c); regEdge(b, c, a); regEdge(c, a, b);
        }

        std::vector<Vec3> newPos = m.positions;
        std::vector<Vec4> newUvs = m.uvs;
        if (newUvs.size() < oldVCount) newUvs.resize(oldVCount, Vec4(0, 0, 0, 0));

        // Reposition original (even) vertices with Loop weights
        if (smooth) {
            for (size_t vi = 0; vi < oldVCount; ++vi) {
                const auto& nb = adj[vi];
                size_t n = nb.size();
                if (n < 3) continue;
                float beta = (n == 3) ? (3.0f / 16.0f) : (3.0f / (8.0f * float(n)));
                Vec3 sum(0, 0, 0);
                for (uint32_t j : nb) sum = sum + m.positions[j];
                newPos[vi] = m.positions[vi] * (1.0f - float(n) * beta) + sum * beta;
            }
        }

        // Create odd edge vertices
        for (auto& kv : edges) {
            uint32_t a = kv.first.first, b = kv.first.second;
            auto& ei = kv.second;
            Vec3 ep;
            if (smooth && ei.count == 2 && ei.opp0 != UINT32_MAX && ei.opp1 != UINT32_MAX) {
                ep = (m.positions[a] + m.positions[b]) * (3.0f / 8.0f) +
                     (m.positions[ei.opp0] + m.positions[ei.opp1]) * (1.0f / 8.0f);
            } else {
                ep = (m.positions[a] + m.positions[b]) * 0.5f;
            }
            ei.midIdx = uint32_t(newPos.size());
            newPos.push_back(ep);
            Vec4 uva = newUvs[a], uvb = newUvs[b];
            newUvs.push_back(Vec4((uva.x + uvb.x) * 0.5f, (uva.y + uvb.y) * 0.5f, 0, 0));
        }

        auto getMid = [&](uint32_t a, uint32_t b) -> uint32_t {
            auto key = (a < b) ? std::make_pair(a, b) : std::make_pair(b, a);
            return edges[key].midIdx;
        };

        std::vector<uint32_t> newIdx;
        newIdx.reserve(m.indices.size() * 4);
        for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
            uint32_t a = m.indices[i], b = m.indices[i + 1], c = m.indices[i + 2];
            uint32_t ab = getMid(a, b), bc = getMid(b, c), ca = getMid(c, a);
            newIdx.insert(newIdx.end(), {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca});
        }
        m.positions.swap(newPos);
        m.uvs.swap(newUvs);
        m.indices.swap(newIdx);
    }
    m.recomputeSmoothNormals();
    m.computeBounds();
}

// Chamfer/bevel modifier: shrinks each triangle slightly toward its centroid and bridges beveled edge quads + corners
inline void applyBevel(ProcMesh& m, float width = 0.05f) {
    if (m.indices.size() < 3 || width <= 1e-5f) return;
    m.weldVertices(1e-5f);
    size_t triCount = m.indices.size() / 3;
    std::vector<Vec3> triCentroids(triCount);
    std::vector<uint32_t> insetVerts(m.indices.size());
    std::vector<Vec3> np;
    std::vector<uint32_t> ni;
    np.reserve(m.indices.size());
    ni.reserve(m.indices.size() * 3);

    for (size_t t = 0; t < triCount; ++t) {
        uint32_t i0 = m.indices[t * 3], i1 = m.indices[t * 3 + 1], i2 = m.indices[t * 3 + 2];
        Vec3 p0 = m.positions[i0], p1 = m.positions[i1], p2 = m.positions[i2];
        Vec3 c = (p0 + p1 + p2) * (1.0f / 3.0f);
        triCentroids[t] = c;
        auto shrink = [&](const Vec3& p) -> Vec3 {
            Vec3 d = c - p;
            float l = length(d);
            float step = std::min(width, l * 0.45f);
            return (l > 1e-6f) ? (p + d * (step / l)) : p;
        };
        uint32_t b = uint32_t(np.size());
        np.push_back(shrink(p0));
        np.push_back(shrink(p1));
        np.push_back(shrink(p2));
        insetVerts[t * 3 + 0] = b;
        insetVerts[t * 3 + 1] = b + 1;
        insetVerts[t * 3 + 2] = b + 2;
        ni.push_back(b); ni.push_back(b + 1); ni.push_back(b + 2);
    }

    // Bridge shared edges with bevel quads
    struct HalfEdge { uint32_t ia, ib; };
    std::map<std::pair<uint32_t, uint32_t>, HalfEdge> edgeMap;
    for (size_t t = 0; t < triCount; ++t) {
        uint32_t orig[3] = {m.indices[t * 3], m.indices[t * 3 + 1], m.indices[t * 3 + 2]};
        uint32_t ins[3]  = {insetVerts[t * 3], insetVerts[t * 3 + 1], insetVerts[t * 3 + 2]};
        for (int e = 0; e < 3; ++e) {
            uint32_t a = orig[e], b = orig[(e + 1) % 3];
            uint32_t ia = ins[e], ib = ins[(e + 1) % 3];
            auto revKey = std::make_pair(b, a);
            auto it = edgeMap.find(revKey);
            if (it != edgeMap.end()) {
                // Opposite half-edge exists: (it->second.ia corresponds to b, it->second.ib corresponds to a)
                uint32_t oa = it->second.ib;
                uint32_t ob = it->second.ia;
                ni.push_back(ia); ni.push_back(oa); ni.push_back(ob);
                ni.push_back(ia); ni.push_back(ob); ni.push_back(ib);
                edgeMap.erase(it);
            } else {
                edgeMap[{a, b}] = {ia, ib};
            }
        }
    }
    m.positions.swap(np);
    m.indices.swap(ni);
    m.recomputeSmoothNormals();
    m.generateBoxUVs();
    m.computeBounds();
}

inline void applyTaper(ProcMesh& m, int axis, float amount) {
    m.computeBounds();
    float mn = (axis == 0) ? m.aabbMin.x : (axis == 1 ? m.aabbMin.y : m.aabbMin.z);
    float mx = (axis == 0) ? m.aabbMax.x : (axis == 1 ? m.aabbMax.y : m.aabbMax.z);
    float span = std::max(mx - mn, 1e-5f);
    for (auto& p : m.positions) {
        float t = (((axis == 0) ? p.x : (axis == 1 ? p.y : p.z)) - mn) / span;
        float s = std::max(1.0f + amount * t, 0.01f);
        if (axis == 0) { p.y *= s; p.z *= s; }
        else if (axis == 1) { p.x *= s; p.z *= s; }
        else { p.x *= s; p.y *= s; }
    }
    m.recomputeSmoothNormals();
    m.computeBounds();
}

inline void applyTwist(ProcMesh& m, int axis, float angleDeg) {
    m.computeBounds();
    float mn = (axis == 0) ? m.aabbMin.x : (axis == 1 ? m.aabbMin.y : m.aabbMin.z);
    float mx = (axis == 0) ? m.aabbMax.x : (axis == 1 ? m.aabbMax.y : m.aabbMax.z);
    float span = std::max(mx - mn, 1e-5f);
    float radTotal = angleDeg * (kPi / 180.0f);
    for (auto& p : m.positions) {
        float t = (((axis == 0) ? p.x : (axis == 1 ? p.y : p.z)) - mn) / span;
        float a = radTotal * (t - 0.5f);
        float ca = std::cos(a), sa = std::sin(a);
        if (axis == 1) { float nx = p.x * ca - p.z * sa, nz = p.x * sa + p.z * ca; p.x = nx; p.z = nz; }
        else if (axis == 0) { float ny = p.y * ca - p.z * sa, nz = p.y * sa + p.z * ca; p.y = ny; p.z = nz; }
        else { float nx = p.x * ca - p.y * sa, ny = p.x * sa + p.y * ca; p.x = nx; p.y = ny; }
    }
    m.recomputeSmoothNormals();
    m.computeBounds();
}

inline void applyBend(ProcMesh& m, int axis, float angleDeg) {
    if (std::fabs(angleDeg) < 1e-3f) return;
    m.computeBounds();
    float mn = (axis == 0) ? m.aabbMin.x : (axis == 1 ? m.aabbMin.y : m.aabbMin.z);
    float mx = (axis == 0) ? m.aabbMax.x : (axis == 1 ? m.aabbMax.y : m.aabbMax.z);
    float span = std::max(mx - mn, 1e-5f);
    float totalRad = angleDeg * (kPi / 180.0f);
    float radius = span / totalRad;
    float mid = (mn + mx) * 0.5f;
    for (auto& p : m.positions) {
        float coord = ((axis == 0) ? p.x : (axis == 1 ? p.y : p.z)) - mid;
        float theta = coord / radius;
        float ct = std::cos(theta), st = std::sin(theta);
        if (axis == 1) {
            float r = radius - p.x;
            p.x = radius - r * ct;
            p.y = mid + r * st;
        } else if (axis == 0) {
            float r = radius - p.y;
            p.y = radius - r * ct;
            p.x = mid + r * st;
        } else {
            float r = radius - p.x;
            p.x = radius - r * ct;
            p.z = mid + r * st;
        }
    }
    m.recomputeSmoothNormals();
    m.computeBounds();
}

inline void applyMirror(ProcMesh& m, int axis, float offset = 0.0f) {
    ProcMesh copy = m;
    for (auto& p : copy.positions) {
        if (axis == 0) p.x = 2.0f * offset - p.x;
        else if (axis == 1) p.y = 2.0f * offset - p.y;
        else p.z = 2.0f * offset - p.z;
    }
    for (size_t i = 0; i + 2 < copy.indices.size(); i += 3) {
        std::swap(copy.indices[i + 1], copy.indices[i + 2]);
    }
    m.append(copy);
    m.recomputeSmoothNormals();
    m.computeBounds();
}

inline void applyArray(ProcMesh& m, const std::string& mode, int count, Vec3 offset, int axis, float radius, float angleDeg) {
    count = std::clamp(count, 1, 64);
    if (count <= 1) return;
    ProcMesh base = m;
    m.clear();
    for (int i = 0; i < count; ++i) {
        ProcMesh inst = base;
        if (mode == "radial") {
            float a = (float(i) / float(count)) * (angleDeg * kPi / 180.0f);
            Vec3 pos{0, 0, 0}, rot{0, 0, 0};
            if (axis == 1)      { pos = {std::cos(a) * radius, 0, std::sin(a) * radius}; rot = {0, -a, 0}; }
            else if (axis == 0) { pos = {0, std::cos(a) * radius, std::sin(a) * radius}; rot = {a, 0, 0}; }
            else                { pos = {std::cos(a) * radius, std::sin(a) * radius, 0}; rot = {0, 0, a}; }
            applyTransform(inst, pos, rot, {1, 1, 1});
        } else {
            applyTransform(inst, offset * float(i), {0, 0, 0}, {1, 1, 1});
        }
        m.append(inst);
    }
    m.computeBounds();
}

inline void applyExtrudeFaces(ProcMesh& m, Vec3 selectDir, float dotMin, float distance, float scale = 1.0f) {
    if (m.indices.size() < 3) return;
    Vec3 sd = normalize(selectDir);
    size_t triCount = m.indices.size() / 3;
    std::vector<uint32_t> newIdx;
    newIdx.reserve(m.indices.size() * 2);
    for (size_t t = 0; t < triCount; ++t) {
        uint32_t i0 = m.indices[t * 3], i1 = m.indices[t * 3 + 1], i2 = m.indices[t * 3 + 2];
        Vec3 p0 = m.positions[i0], p1 = m.positions[i1], p2 = m.positions[i2];
        Vec3 fn = normalize(cross(p1 - p0, p2 - p0));
        if (dot(fn, sd) >= dotMin) {
            Vec3 c = (p0 + p1 + p2) * (1.0f / 3.0f);
            Vec3 q0 = c + (p0 - c) * scale + fn * distance;
            Vec3 q1 = c + (p1 - c) * scale + fn * distance;
            Vec3 q2 = c + (p2 - c) * scale + fn * distance;
            uint32_t b = uint32_t(m.positions.size());
            m.positions.push_back(q0); m.positions.push_back(q1); m.positions.push_back(q2);
            m.normals.push_back(fn);   m.normals.push_back(fn);   m.normals.push_back(fn);
            m.uvs.push_back(Vec4(0,0,0,0)); m.uvs.push_back(Vec4(1,0,0,0)); m.uvs.push_back(Vec4(0,1,0,0));
            // Cap
            newIdx.push_back(b); newIdx.push_back(b + 1); newIdx.push_back(b + 2);
            // Side quads
            uint32_t o[3] = {i0, i1, i2};
            uint32_t q[3] = {b, b + 1, b + 2};
            for (int e = 0; e < 3; ++e) {
                int ne = (e + 1) % 3;
                newIdx.push_back(o[e]); newIdx.push_back(o[ne]); newIdx.push_back(q[ne]);
                newIdx.push_back(o[e]); newIdx.push_back(q[ne]); newIdx.push_back(q[e]);
            }
        } else {
            newIdx.push_back(i0); newIdx.push_back(i1); newIdx.push_back(i2);
        }
    }
    m.indices.swap(newIdx);
    m.recomputeSmoothNormals();
    m.generateBoxUVs();
    m.computeBounds();
}

// ---------------- Sculpting Brushes & 3D FBM Noise Displacement ----------------

inline float hash31(int x, int y, int z, uint32_t seed) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(z) * 2147483647u + seed * 1597334677u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= (h >> 16);
    return float(h & 0x00FFFFFFu) / 16777216.0f;
}

inline float valueNoise3D(Vec3 p, uint32_t seed) {
    int ix = int(std::floor(p.x)), iy = int(std::floor(p.y)), iz = int(std::floor(p.z));
    float fx = p.x - float(ix), fy = p.y - float(iy), fz = p.z - float(iz);
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uy = fy * fy * (3.0f - 2.0f * fy);
    float uz = fz * fz * (3.0f - 2.0f * fz);
    auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
    float n000 = hash31(ix,     iy,     iz,     seed);
    float n100 = hash31(ix + 1, iy,     iz,     seed);
    float n010 = hash31(ix,     iy + 1, iz,     seed);
    float n110 = hash31(ix + 1, iy + 1, iz,     seed);
    float n001 = hash31(ix,     iy,     iz + 1, seed);
    float n101 = hash31(ix + 1, iy,     iz + 1, seed);
    float n011 = hash31(ix,     iy + 1, iz + 1, seed);
    float n111 = hash31(ix + 1, iy + 1, iz + 1, seed);
    float x00 = lerp(n000, n100, ux), x10 = lerp(n010, n110, ux);
    float x01 = lerp(n001, n101, ux), x11 = lerp(n011, n111, ux);
    return lerp(lerp(x00, x10, uy), lerp(x01, x11, uy), uz) * 2.0f - 1.0f;
}

inline void applyDisplaceNoise(ProcMesh& m, float scale, float amplitude, int octaves = 3, uint32_t seed = 42u) {
    octaves = std::clamp(octaves, 1, 6);
    if (m.normals.size() != m.positions.size()) m.recomputeSmoothNormals();
    for (size_t i = 0; i < m.positions.size(); ++i) {
        Vec3 p = m.positions[i] * scale;
        float val = 0.0f, amp = 1.0f, freq = 1.0f, normSum = 0.0f;
        for (int o = 0; o < octaves; ++o) {
            val += valueNoise3D(p * freq, seed + uint32_t(o) * 97u) * amp;
            normSum += amp;
            amp *= 0.5f;
            freq *= 2.03f;
        }
        m.positions[i] = m.positions[i] + m.normals[i] * ((val / std::max(normSum, 1e-5f)) * amplitude);
    }
    m.recomputeSmoothNormals();
    m.computeBounds();
}

inline void applySculptBrush(ProcMesh& m, const std::string& mode, Vec3 center, float radius, float strength, Vec3 grabDelta) {
    if (radius <= 1e-5f || m.positions.empty()) return;
    if (m.normals.size() != m.positions.size()) m.recomputeSmoothNormals();

    // Compute average plane normal & position inside brush for flatten/smooth
    Vec3 avgN(0, 0, 0), avgP(0, 0, 0);
    int inCount = 0;
    for (size_t i = 0; i < m.positions.size(); ++i) {
        float d = length(m.positions[i] - center);
        if (d < radius) {
            avgN = avgN + m.normals[i];
            avgP = avgP + m.positions[i];
            inCount++;
        }
    }
    if (inCount == 0) return;
    avgN = (length(avgN) > 1e-6f) ? normalize(avgN) : Vec3(0, 1, 0);
    avgP = avgP * (1.0f / float(inCount));

    std::vector<Vec3> origPos = m.positions;
    for (size_t i = 0; i < m.positions.size(); ++i) {
        Vec3 diff = origPos[i] - center;
        float d = length(diff);
        if (d >= radius) continue;
        float t = 1.0f - (d / radius);
        float w = t * t * (3.0f - 2.0f * t); // smoothstep falloff
        if (mode == "inflate") {
            m.positions[i] = origPos[i] + m.normals[i] * (strength * w);
        } else if (mode == "grab") {
            m.positions[i] = origPos[i] + grabDelta * (strength * w);
        } else if (mode == "pinch") {
            m.positions[i] = origPos[i] + (center - origPos[i]) * std::clamp(strength * w, -1.0f, 1.0f);
        } else if (mode == "flatten") {
            float signedDist = dot(origPos[i] - avgP, avgN);
            m.positions[i] = origPos[i] - avgN * (signedDist * std::clamp(strength * w, 0.0f, 1.0f));
        } else if (mode == "crease") {
            Vec3 toC = (center - origPos[i]) * (0.35f * strength * w);
            m.positions[i] = origPos[i] + toC - m.normals[i] * (strength * w);
        } else if (mode == "smooth") {
            m.positions[i] = origPos[i] + (avgP - origPos[i]) * std::clamp(strength * w * 0.5f, 0.0f, 1.0f);
        }
    }
    m.recomputeSmoothNormals();
    m.computeBounds();
}

// ---------------- BSP-Tree CSG Boolean Engine (Union / Subtract / Intersect) ----------------

namespace csg {

struct Plane {
    Vec3 normal{0, 1, 0};
    float w = 0.0f;
    void flip() { normal = normal * -1.0f; w = -w; }
};

struct Polygon {
    std::vector<Vec3> verts;
    Plane plane;
    bool valid() const { return verts.size() >= 3 && length(plane.normal) > 1e-6f; }
    void computePlane() {
        if (verts.size() < 3) return;
        Vec3 n = cross(verts[1] - verts[0], verts[2] - verts[0]);
        float l = length(n);
        if (l > 1e-7f) {
            plane.normal = n / l;
            plane.w = dot(plane.normal, verts[0]);
        } else {
            plane.normal = {0, 0, 0};
            plane.w = 0.0f;
        }
    }
    void flip() {
        std::reverse(verts.begin(), verts.end());
        plane.flip();
    }
};

inline void splitPolygon(const Plane& plane, const Polygon& poly,
                         std::vector<Polygon>& coplanarFront, std::vector<Polygon>& coplanarBack,
                         std::vector<Polygon>& front, std::vector<Polygon>& back) {
    constexpr float kEps = 1e-4f;
    int polygonType = 0;
    std::vector<int> types(poly.verts.size(), 0);
    for (size_t i = 0; i < poly.verts.size(); ++i) {
        float t = dot(plane.normal, poly.verts[i]) - plane.w;
        int type = (t < -kEps) ? 2 : ((t > kEps) ? 1 : 0);
        polygonType |= type;
        types[i] = type;
    }
    if (polygonType == 0) {
        if (dot(plane.normal, poly.plane.normal) > 0.0f) coplanarFront.push_back(poly);
        else coplanarBack.push_back(poly);
    } else if (polygonType == 1) {
        front.push_back(poly);
    } else if (polygonType == 2) {
        back.push_back(poly);
    } else {
        std::vector<Vec3> f, b;
        for (size_t i = 0; i < poly.verts.size(); ++i) {
            size_t j = (i + 1) % poly.verts.size();
            int ti = types[i], tj = types[j];
            const Vec3& vi = poly.verts[i];
            const Vec3& vj = poly.verts[j];
            if (ti != 2) f.push_back(vi);
            if (ti != 1) b.push_back(vi);
            if ((ti | tj) == 3) {
                float denom = dot(plane.normal, vj - vi);
                float t = (std::fabs(denom) > 1e-8f) ? ((plane.w - dot(plane.normal, vi)) / denom) : 0.5f;
                Vec3 v = vi + (vj - vi) * std::clamp(t, 0.0f, 1.0f);
                f.push_back(v);
                b.push_back(v);
            }
        }
        if (f.size() >= 3) { Polygon pf{std::move(f), poly.plane}; front.push_back(std::move(pf)); }
        if (b.size() >= 3) { Polygon pb{std::move(b), poly.plane}; back.push_back(std::move(pb)); }
    }
}

struct Node {
    Plane plane;
    bool hasPlane = false;
    std::unique_ptr<Node> front;
    std::unique_ptr<Node> back;
    std::vector<Polygon> polygons;

    void invert() {
        for (auto& p : polygons) p.flip();
        if (hasPlane) plane.flip();
        if (front) front->invert();
        if (back) back->invert();
        std::swap(front, back);
    }

    std::vector<Polygon> clipPolygons(const std::vector<Polygon>& polys, int depth = 0) const {
        if (!hasPlane || depth > 48) return polys;
        std::vector<Polygon> f, b;
        for (const auto& p : polys) splitPolygon(plane, p, f, b, f, b);
        if (front) f = front->clipPolygons(f, depth + 1);
        if (back)  b = back->clipPolygons(b, depth + 1);
        else b.clear();
        f.insert(f.end(), b.begin(), b.end());
        return f;
    }

    void clipTo(const Node& other) {
        polygons = other.clipPolygons(polygons);
        if (front) front->clipTo(other);
        if (back)  back->clipTo(other);
    }

    void allPolygons(std::vector<Polygon>& out) const {
        out.insert(out.end(), polygons.begin(), polygons.end());
        if (front) front->allPolygons(out);
        if (back)  back->allPolygons(out);
    }

    void build(const std::vector<Polygon>& list, int depth = 0) {
        if (list.empty()) return;
        if (depth > 48) {
            polygons.insert(polygons.end(), list.begin(), list.end());
            return;
        }
        if (!hasPlane) {
            plane = list[0].plane;
            hasPlane = true;
        }
        std::vector<Polygon> f, b;
        for (const auto& p : list) splitPolygon(plane, p, polygons, polygons, f, b);
        if (!f.empty()) {
            if (!front) front = std::make_unique<Node>();
            front->build(f, depth + 1);
        }
        if (!b.empty()) {
            if (!back) back = std::make_unique<Node>();
            back->build(b, depth + 1);
        }
    }
};

inline std::vector<Polygon> meshToPolygons(const ProcMesh& m) {
    std::vector<Polygon> polys;
    polys.reserve(m.indices.size() / 3);
    for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        Polygon p;
        p.verts = {m.positions[m.indices[i]], m.positions[m.indices[i + 1]], m.positions[m.indices[i + 2]]};
        p.computePlane();
        if (p.valid()) polys.push_back(std::move(p));
    }
    return polys;
}

inline ProcMesh polygonsToMesh(const std::vector<Polygon>& polys) {
    ProcMesh m;
    for (const auto& p : polys) {
        if (p.verts.size() < 3) continue;
        uint32_t base = uint32_t(m.positions.size());
        for (const auto& v : p.verts) {
            m.positions.push_back(v);
            m.normals.push_back(p.plane.normal);
            m.uvs.push_back(Vec4(0, 0, 0, 0));
        }
        for (size_t i = 2; i < p.verts.size(); ++i) {
            m.indices.push_back(base);
            m.indices.push_back(base + uint32_t(i - 1));
            m.indices.push_back(base + uint32_t(i));
        }
    }
    m.generateBoxUVs();
    m.computeBounds();
    return m;
}

inline bool polyOverlapsAabb(const Polygon& p, const Vec3& bmin, const Vec3& bmax) {
    Vec3 pmin(1e30f, 1e30f, 1e30f), pmax(-1e30f, -1e30f, -1e30f);
    for (const auto& v : p.verts) {
        pmin.x = std::min(pmin.x, v.x); pmin.y = std::min(pmin.y, v.y); pmin.z = std::min(pmin.z, v.z);
        pmax.x = std::max(pmax.x, v.x); pmax.y = std::max(pmax.y, v.y); pmax.z = std::max(pmax.z, v.z);
    }
    return !(pmax.x < bmin.x || pmin.x > bmax.x ||
             pmax.y < bmin.y || pmin.y > bmax.y ||
             pmax.z < bmin.z || pmin.z > bmax.z);
}

inline ProcMesh booleanOp(const ProcMesh& aMesh, const ProcMesh& bMesh, const std::string& op) {
    auto pa = meshToPolygons(aMesh);
    auto pb = meshToPolygons(bMesh);
    if (pa.empty()) return (op == "union") ? bMesh : ProcMesh{};
    if (pb.empty()) return (op == "intersect") ? ProcMesh{} : aMesh;

    // Fast whole-mesh AABB reject
    const float epsPad = 1e-3f;
    Vec3 aMin = aMesh.aabbMin - Vec3(epsPad, epsPad, epsPad);
    Vec3 aMax = aMesh.aabbMax + Vec3(epsPad, epsPad, epsPad);
    Vec3 bMin = bMesh.aabbMin - Vec3(epsPad, epsPad, epsPad);
    Vec3 bMax = bMesh.aabbMax + Vec3(epsPad, epsPad, epsPad);
    bool aabbDisjoint = (aMax.x < bMin.x || aMin.x > bMax.x ||
                         aMax.y < bMin.y || aMin.y > bMax.y ||
                         aMax.z < bMin.z || aMin.z > bMax.z);
    if (aabbDisjoint) {
        if (op == "union") {
            ProcMesh res = aMesh;
            res.append(bMesh);
            res.computeBounds();
            return res;
        }
        if (op == "subtract") return aMesh;
        return ProcMesh{};
    }

    // Per-polygon AABB pre-filtering: only polygons overlapping the other operand's AABB enter BSP clipping
    std::vector<Polygon> paHit, paPass, pbHit, pbPass;
    paHit.reserve(pa.size());
    pbHit.reserve(pb.size());
    for (const auto& p : pa) {
        if (polyOverlapsAabb(p, bMin, bMax)) paHit.push_back(p);
        else paPass.push_back(p);
    }
    for (const auto& p : pb) {
        if (polyOverlapsAabb(p, aMin, aMax)) pbHit.push_back(p);
        else pbPass.push_back(p);
    }

    // Guard against O(N^2) stalls on heavily subdivided meshes
    constexpr size_t MAX_CSG_POLYGONS = 6000;
    if (paHit.size() + pbHit.size() > MAX_CSG_POLYGONS) {
        if (op == "union") {
            ProcMesh res = aMesh;
            res.append(bMesh);
            res.computeBounds();
            return res;
        }
        return (op == "subtract") ? aMesh : ProcMesh{};
    }

    std::vector<Polygon> out;
    if (!paHit.empty() && !pbHit.empty()) {
        Node a, b;
        a.build(paHit);
        b.build(pbHit);
        if (op == "union") {
            a.clipTo(b);
            b.clipTo(a);
            b.invert();
            b.clipTo(a);
            b.invert();
            std::vector<Polygon> bp; b.allPolygons(bp);
            a.build(bp);
        } else if (op == "subtract") {
            a.invert();
            a.clipTo(b);
            b.clipTo(a);
            b.invert();
            b.clipTo(a);
            b.invert();
            std::vector<Polygon> bp; b.allPolygons(bp);
            a.build(bp);
            a.invert();
        } else if (op == "intersect") {
            a.invert();
            b.clipTo(a);
            b.invert();
            a.clipTo(b);
            b.clipTo(a);
            std::vector<Polygon> bp; b.allPolygons(bp);
            a.build(bp);
            a.invert();
        }
        a.allPolygons(out);
    } else {
        if (op == "union") {
            out.insert(out.end(), paHit.begin(), paHit.end());
            out.insert(out.end(), pbHit.begin(), pbHit.end());
        } else if (op == "subtract") {
            out.insert(out.end(), paHit.begin(), paHit.end());
        }
    }

    if (op == "union") {
        out.insert(out.end(), paPass.begin(), paPass.end());
        out.insert(out.end(), pbPass.begin(), pbPass.end());
    } else if (op == "subtract") {
        out.insert(out.end(), paPass.begin(), paPass.end());
    }
    return polygonsToMesh(out);
}

} // namespace csg

// ---------------- JSON Stack Evaluator & OBJ Export ----------------

inline int parseAxis(const std::string& s, int def = 1) {
    if (s == "x" || s == "X") return 0;
    if (s == "y" || s == "Y") return 1;
    if (s == "z" || s == "Z") return 2;
    return def;
}

inline bool buildProceduralMesh(const Json& spec, ProcMesh& out, std::string* errOut = nullptr, int depth = 0) {
    out.clear();
    if (depth > 6) {
        if (errOut) *errOut = "proc_mesh recursion depth exceeded";
        return false;
    }
    const Json& ops = spec.has("ops") ? spec["ops"] : spec;
    if (!ops.isArray() || ops.aval.empty()) {
        if (errOut) *errOut = "proc_mesh requires non-empty 'ops' array";
        return false;
    }

    for (const auto& op : ops.aval) {
        if (!op.isObject()) continue;
        std::string kind = op["op"].asStr(op["type"].asStr(""));
        bool merge = op["merge"].asBool(false);

        auto commitShape = [&](ProcMesh shape) {
            if (op.has("position") || op.has("rotation") || op.has("scale")) {
                applyTransform(shape,
                               jsonVec3(op["position"], {0, 0, 0}),
                               jsonVec3(op["rotation"], {0, 0, 0}),
                               jsonVec3(op["scale"],    {1, 1, 1}));
            }
            if (merge || !out.positions.empty()) out.append(shape);
            else out = std::move(shape);
        };

        if (kind == "box") {
            Vec3 sz = jsonVec3(op["size"], {1, 1, 1});
            Vec3 seg = jsonVec3(op["segments"], {1, 1, 1});
            commitShape(makeBox(sz, int(seg.x), int(seg.y), int(seg.z)));
        } else if (kind == "rounded_box") {
            Vec3 sz = jsonVec3(op["size"], {1, 1, 1});
            float bv = op.has("bevel") ? op["bevel"].asFloat(0.1f) : op["radius"].asFloat(0.1f);
            int seg = op["segments"].asInt(4);
            commitShape(makeRoundedBox(sz, bv, seg));
        } else if (kind == "sphere") {
            commitShape(makeSphere(op["radius"].asFloat(0.5f), op["rings"].asInt(16), op["sectors"].asInt(24)));
        } else if (kind == "icosphere") {
            commitShape(makeIcosphere(op["radius"].asFloat(0.5f), op["subdivisions"].asInt(2)));
        } else if (kind == "cylinder" || kind == "cone" || kind == "frustum") {
            float rBot = op["radiusBottom"].asFloat(op["radius"].asFloat(0.5f));
            float rTop = (kind == "cone") ? op["radiusTop"].asFloat(0.0f) : op["radiusTop"].asFloat(rBot);
            commitShape(makeCylinder(rTop, rBot, op["height"].asFloat(1.0f), op["segments"].asInt(24), op["caps"].asBool(true)));
        } else if (kind == "torus") {
            commitShape(makeTorus(op["majorRadius"].asFloat(0.6f), op["minorRadius"].asFloat(0.2f),
                                  op["majorSegments"].asInt(32), op["minorSegments"].asInt(16)));
        } else if (kind == "capsule") {
            commitShape(makeCapsule(op["radius"].asFloat(0.35f), op["height"].asFloat(1.5f),
                                    op["segments"].asInt(24), op["rings"].asInt(8)));
        } else if (kind == "lathe") {
            std::vector<std::pair<float, float>> pts;
            const Json& arr = op.has("points") ? op["points"] : op["profile"];
            if (arr.isArray()) {
                for (const auto& pt : arr.aval) {
                    if (pt.isArray() && pt.aval.size() >= 2)
                        pts.push_back({pt.at(0).asFloat(0.0f), pt.at(1).asFloat(0.0f)});
                }
            }
            commitShape(makeLathe(pts, op["segments"].asInt(32)));
        } else if (kind == "extrude_polygon") {
            std::vector<std::pair<float, float>> pts;
            const Json& arr = op.has("points") ? op["points"] : op["profile"];
            if (arr.isArray()) {
                for (const auto& pt : arr.aval) {
                    if (pt.isArray() && pt.aval.size() >= 2)
                        pts.push_back({pt.at(0).asFloat(0.0f), pt.at(1).asFloat(0.0f)});
                }
            }
            commitShape(makeExtrudePolygon(pts, op["height"].asFloat(1.0f), op["bevel"].asFloat(0.0f)));
        } else if (kind == "sweep" || kind == "tube") {
            std::vector<Vec3> path;
            if (op["path"].isArray()) {
                for (const auto& pt : op["path"].aval) {
                    if (pt.isArray() && pt.aval.size() >= 3)
                        path.push_back(jsonVec3(pt, {0, 0, 0}));
                }
            }
            int sides = op.has("sides") ? op["sides"].asInt(16) : op["segments"].asInt(16);
            commitShape(makeSweepTube(path, op["radius"].asFloat(0.1f), sides, op["closed"].asBool(false)));
        } else if (kind == "subdivide") {
            int levels = op.has("levels") ? op["levels"].asInt(1) : op["iterations"].asInt(1);
            applySubdivide(out, levels, op["smooth"].asBool(true));
        } else if (kind == "bevel") {
            float width = op.has("width") ? op["width"].asFloat(0.05f) : op["amount"].asFloat(0.05f);
            applyBevel(out, width);
        } else if (kind == "extrude_faces") {
            applyExtrudeFaces(out, jsonVec3(op["dir"], {0, 1, 0}), op["dotMin"].asFloat(0.7f),
                              op["distance"].asFloat(0.25f), op["scale"].asFloat(1.0f));
        } else if (kind == "taper") {
            applyTaper(out, parseAxis(op["axis"].asStr("y"), 1), op["amount"].asFloat(-0.4f));
        } else if (kind == "twist") {
            applyTwist(out, parseAxis(op["axis"].asStr("y"), 1), op["angleDeg"].asFloat(90.0f));
        } else if (kind == "bend") {
            applyBend(out, parseAxis(op["axis"].asStr("y"), 1), op["angleDeg"].asFloat(45.0f));
        } else if (kind == "mirror") {
            applyMirror(out, parseAxis(op["axis"].asStr("x"), 0), op["offset"].asFloat(0.0f));
        } else if (kind == "array") {
            applyArray(out, op["mode"].asStr("linear"), op["count"].asInt(2),
                       jsonVec3(op["offset"], {1, 0, 0}),
                       parseAxis(op["axis"].asStr("y"), 1),
                       op["radius"].asFloat(1.0f),
                       op["angleDeg"].asFloat(360.0f));
        } else if (kind == "transform") {
            applyTransform(out,
                           jsonVec3(op["position"], {0, 0, 0}),
                           jsonVec3(op["rotation"], {0, 0, 0}),
                           jsonVec3(op["scale"],    {1, 1, 1}));
        } else if (kind == "sculpt") {
            std::string mode = op.has("mode") ? op["mode"].asStr("inflate") : op["brush"].asStr("inflate");
            applySculptBrush(out, mode,
                             jsonVec3(op["center"], {0, 0, 0}),
                             op["radius"].asFloat(0.5f),
                             op["strength"].asFloat(0.15f),
                             jsonVec3(op["delta"], {0, 0.2f, 0}));
        } else if (kind == "displace_noise") {
            float sc = op.has("scale") ? op["scale"].asFloat(2.0f) : op["frequency"].asFloat(2.0f);
            applyDisplaceNoise(out, sc, op["amplitude"].asFloat(0.1f),
                               op["octaves"].asInt(3), uint32_t(op["seed"].asInt(42)));
        } else if (kind == "smooth_normals") {
            out.weldVertices(1e-5f);
            out.recomputeSmoothNormals();
        } else if (kind == "flat_normals") {
            out.recomputeFlatNormals();
        } else if (kind == "csg_union" || kind == "csg_subtract" || kind == "csg_intersect") {
            ProcMesh operand;
            std::string subErr;
            const Json& opSpec = op.has("operand") ? op["operand"] : op["ops"];
            if (!buildProceduralMesh(opSpec, operand, &subErr, depth + 1)) {
                if (errOut) *errOut = "CSG operand failed: " + subErr;
                return false;
            }
            std::string bop = (kind == "csg_union") ? "union" : ((kind == "csg_subtract") ? "subtract" : "intersect");
            out = csg::booleanOp(out, operand, bop);
        }
    }

    if (out.indices.size() < 3) {
        if (errOut) *errOut = "proc_mesh produced no triangles";
        return false;
    }
    if (out.normals.size() != out.positions.size()) out.recomputeSmoothNormals();
    if (out.uvs.size() != out.positions.size()) out.generateBoxUVs();
    out.computeBounds();
    return true;
}

inline bool exportProcMeshObj(const ProcMesh& m, const std::string& path, std::string* errOut = nullptr) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) {
        if (errOut) *errOut = "Cannot open OBJ path: " + path;
        return false;
    }
    f << "# Exported by RaySeed Procedural 3D Modeler\n";
    for (const auto& p : m.positions) f << "v " << p.x << " " << p.y << " " << p.z << "\n";
    for (const auto& n : m.normals)   f << "vn " << n.x << " " << n.y << " " << n.z << "\n";
    for (const auto& uv : m.uvs)      f << "vt " << uv.x << " " << uv.y << "\n";
    for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        uint32_t a = m.indices[i] + 1, b = m.indices[i + 1] + 1, c = m.indices[i + 2] + 1;
        f << "f " << a << "/" << a << "/" << a << " "
                  << b << "/" << b << "/" << b << " "
                  << c << "/" << c << "/" << c << "\n";
    }
    return f.good();
}

} // namespace mesh_ops
} // namespace aether
