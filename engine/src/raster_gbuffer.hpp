#pragma once
#include "math_types.hpp"
#include "scene.hpp"
#include <cmath>
#include <cstdint>
#include <vector>

namespace aether {

// Tightly packed 40-byte world-space vertex for Hardware Raster G-Buffer (Cyberpunk Hybrid RTX)
struct RasterVertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    int32_t objId;
    int32_t matId;
};

namespace raster_detail {

inline Vec3 xformPoint(const Mat4& m, const Vec3& p) {
    return {
        m.m[0] * p.x + m.m[4] * p.y + m.m[8]  * p.z + m.m[12],
        m.m[1] * p.x + m.m[5] * p.y + m.m[9]  * p.z + m.m[13],
        m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14]
    };
}

inline Vec3 xformNormal(const Mat4& m, const Vec3& n, const Vec3& sc) {
    // Normal transform for TRS: R * (n / sc)
    Vec3 invScaled = {
        n.x / (std::abs(sc.x) > 1e-5f ? sc.x : 1.0f),
        n.y / (std::abs(sc.y) > 1e-5f ? sc.y : 1.0f),
        n.z / (std::abs(sc.z) > 1e-5f ? sc.z : 1.0f)
    };
    Vec3 wn = {
        m.m[0] * invScaled.x / (std::abs(sc.x) > 1e-5f ? sc.x : 1.0f) +
        m.m[4] * invScaled.y / (std::abs(sc.y) > 1e-5f ? sc.y : 1.0f) +
        m.m[8] * invScaled.z / (std::abs(sc.z) > 1e-5f ? sc.z : 1.0f),
        m.m[1] * invScaled.x / (std::abs(sc.x) > 1e-5f ? sc.x : 1.0f) +
        m.m[5] * invScaled.y / (std::abs(sc.y) > 1e-5f ? sc.y : 1.0f) +
        m.m[9] * invScaled.z / (std::abs(sc.z) > 1e-5f ? sc.z : 1.0f),
        m.m[2] * invScaled.x / (std::abs(sc.x) > 1e-5f ? sc.x : 1.0f) +
        m.m[6] * invScaled.y / (std::abs(sc.y) > 1e-5f ? sc.y : 1.0f) +
        m.m[10] * invScaled.z / (std::abs(sc.z) > 1e-5f ? sc.z : 1.0f)
    };
    float len = std::sqrt(wn.x * wn.x + wn.y * wn.y + wn.z * wn.z);
    if (len > 1e-6f) return {wn.x / len, wn.y / len, wn.z / len};
    return {0.0f, 1.0f, 0.0f};
}

inline void appendBox(std::vector<RasterVertex>& verts, std::vector<uint32_t>& idx,
                      const Mat4& trs, const Vec3& sc, int32_t objId, int32_t matId) {
    struct Face { float nx, ny, nz; float p[4][3]; };
    static const Face faces[6] = {
        { 0,  0,  1, {{-1,-1, 1}, { 1,-1, 1}, { 1, 1, 1}, {-1, 1, 1}}},
        { 0,  0, -1, {{ 1,-1,-1}, {-1,-1,-1}, {-1, 1,-1}, { 1, 1,-1}}},
        { 1,  0,  0, {{ 1,-1, 1}, { 1,-1,-1}, { 1, 1,-1}, { 1, 1, 1}}},
        {-1,  0,  0, {{-1,-1,-1}, {-1,-1, 1}, {-1, 1, 1}, {-1, 1,-1}}},
        { 0,  1,  0, {{-1, 1, 1}, { 1, 1, 1}, { 1, 1,-1}, {-1, 1,-1}}},
        { 0, -1,  0, {{-1,-1,-1}, { 1,-1,-1}, { 1,-1, 1}, {-1,-1, 1}}}
    };
    static const float uvs[4][2] = {{0,0}, {1,0}, {1,1}, {0,1}};
    for (int f = 0; f < 6; ++f) {
        uint32_t base = uint32_t(verts.size());
        Vec3 wn = xformNormal(trs, {faces[f].nx, faces[f].ny, faces[f].nz}, sc);
        for (int k = 0; k < 4; ++k) {
            Vec3 wp = xformPoint(trs, {faces[f].p[k][0], faces[f].p[k][1], faces[f].p[k][2]});
            verts.push_back({wp.x, wp.y, wp.z, wn.x, wn.y, wn.z, uvs[k][0], uvs[k][1], objId, matId});
        }
        idx.push_back(base + 0); idx.push_back(base + 1); idx.push_back(base + 2);
        idx.push_back(base + 0); idx.push_back(base + 2); idx.push_back(base + 3);
    }
}

inline void appendSphere(std::vector<RasterVertex>& verts, std::vector<uint32_t>& idx,
                         const Mat4& trs, const Vec3& sc, int32_t objId, int32_t matId,
                         int stacks = 16, int slices = 24) {
    const float pi = 3.14159265359f;
    uint32_t base = uint32_t(verts.size());
    for (int i = 0; i <= stacks; ++i) {
        float v = float(i) / float(stacks);
        float phi = v * pi;
        float sp = std::sin(phi), cp = std::cos(phi);
        for (int j = 0; j <= slices; ++j) {
            float u = float(j) / float(slices);
            float theta = u * 2.0f * pi;
            Vec3 lp = {sp * std::cos(theta), cp, sp * std::sin(theta)};
            Vec3 wp = xformPoint(trs, lp);
            Vec3 wn = xformNormal(trs, lp, sc);
            verts.push_back({wp.x, wp.y, wp.z, wn.x, wn.y, wn.z, u, v, objId, matId});
        }
    }
    int ring = slices + 1;
    for (int i = 0; i < stacks; ++i) {
        for (int j = 0; j < slices; ++j) {
            uint32_t a = base + uint32_t(i * ring + j);
            uint32_t b = a + uint32_t(ring);
            idx.push_back(a);     idx.push_back(b);     idx.push_back(a + 1);
            idx.push_back(a + 1); idx.push_back(b);     idx.push_back(b + 1);
        }
    }
}

inline void appendCylinder(std::vector<RasterVertex>& verts, std::vector<uint32_t>& idx,
                           const Mat4& trs, const Vec3& sc, int32_t objId, int32_t matId,
                           int segs = 24) {
    const float pi = 3.14159265359f;
    uint32_t sideBase = uint32_t(verts.size());
    for (int i = 0; i <= segs; ++i) {
        float u = float(i) / float(segs);
        float a = u * 2.0f * pi;
        float ca = std::cos(a), sa = std::sin(a);
        Vec3 wn = xformNormal(trs, {ca, 0.0f, sa}, sc);
        Vec3 pBot = xformPoint(trs, {ca, -1.0f, sa});
        Vec3 pTop = xformPoint(trs, {ca,  1.0f, sa});
        verts.push_back({pBot.x, pBot.y, pBot.z, wn.x, wn.y, wn.z, u, 0.0f, objId, matId});
        verts.push_back({pTop.x, pTop.y, pTop.z, wn.x, wn.y, wn.z, u, 1.0f, objId, matId});
    }
    for (int i = 0; i < segs; ++i) {
        uint32_t k = sideBase + uint32_t(i * 2);
        idx.push_back(k);     idx.push_back(k + 2); idx.push_back(k + 1);
        idx.push_back(k + 1); idx.push_back(k + 2); idx.push_back(k + 3);
    }
    for (int cap = 0; cap < 2; ++cap) {
        float y = (cap == 0) ? 1.0f : -1.0f;
        Vec3 wn = xformNormal(trs, {0.0f, y, 0.0f}, sc);
        uint32_t centerIdx = uint32_t(verts.size());
        Vec3 pc = xformPoint(trs, {0.0f, y, 0.0f});
        verts.push_back({pc.x, pc.y, pc.z, wn.x, wn.y, wn.z, 0.5f, 0.5f, objId, matId});
        uint32_t ringBase = uint32_t(verts.size());
        for (int i = 0; i <= segs; ++i) {
            float a = (float(i) / float(segs)) * 2.0f * pi;
            float ca = std::cos(a), sa = std::sin(a);
            Vec3 pr = xformPoint(trs, {ca, y, sa});
            verts.push_back({pr.x, pr.y, pr.z, wn.x, wn.y, wn.z, ca * 0.5f + 0.5f, sa * 0.5f + 0.5f, objId, matId});
        }
        for (int i = 0; i < segs; ++i) {
            if (cap == 0) {
                idx.push_back(centerIdx); idx.push_back(ringBase + uint32_t(i + 1)); idx.push_back(ringBase + uint32_t(i));
            } else {
                idx.push_back(centerIdx); idx.push_back(ringBase + uint32_t(i)); idx.push_back(ringBase + uint32_t(i + 1));
            }
        }
    }
}

} // namespace raster_detail

inline void buildRasterGeometry(const std::vector<GpuObject>& objs,
                                const std::vector<Vec4>& meshVerts,
                                const std::vector<Vec4>& meshNormals,
                                const std::vector<Vec4>& meshUvs,
                                const std::vector<uint32_t>& meshIndices,
                                bool infiniteGround,
                                std::vector<RasterVertex>& outVerts,
                                std::vector<uint32_t>& outIdx) {
    outVerts.clear();
    outIdx.clear();
    outVerts.reserve(4096);
    outIdx.reserve(8192);

    for (size_t oi = 0; oi < objs.size(); ++oi) {
        const GpuObject& go = objs[oi];
        int pType = int(go.pos_type.w + 0.5f);
        Vec3 pos = {go.pos_type.x, go.pos_type.y, go.pos_type.z};
        Vec3 sz  = {go.size_param.x, go.size_param.y, go.size_param.z};
        Vec3 rot = {go.rot_matId.x, go.rot_matId.y, go.rot_matId.z};
        int32_t matId = int32_t(std::lround(go.rot_matId.w));
        int32_t objId = int32_t(oi);

        if (pType == 0) {
            Mat4 trs = Mat4::trs(pos, rot, sz);
            raster_detail::appendBox(outVerts, outIdx, trs, sz, objId, matId);
        } else if (pType == 1) {
            Vec3 sc = {sz.x, sz.x, sz.x};
            Mat4 trs = Mat4::trs(pos, rot, sc);
            raster_detail::appendSphere(outVerts, outIdx, trs, sc, objId, matId);
        } else if (pType == 2) {
            Vec3 sc = {sz.x, sz.y, sz.x};
            Mat4 trs = Mat4::trs(pos, rot, sc);
            raster_detail::appendCylinder(outVerts, outIdx, trs, sc, objId, matId);
        } else if (pType == 3) {
            uint32_t triOff = uint32_t(go.anim_flags.x + 0.5f);
            uint32_t triCnt = uint32_t(go.anim_flags.y + 0.5f);
            if (triCnt == 0 || size_t(triOff + triCnt) * 3 > meshIndices.size()) continue;
            Mat4 trs = Mat4::trs(pos, rot, sz);
            outVerts.reserve(outVerts.size() + triCnt * 3);
            outIdx.reserve(outIdx.size() + triCnt * 3);
            for (uint32_t t = 0; t < triCnt; ++t) {
                uint32_t i0 = meshIndices[(triOff + t) * 3 + 0];
                uint32_t i1 = meshIndices[(triOff + t) * 3 + 1];
                uint32_t i2 = meshIndices[(triOff + t) * 3 + 2];
                if (i0 >= meshVerts.size() || i1 >= meshVerts.size() || i2 >= meshVerts.size()) continue;
                uint32_t vIds[3] = {i0, i1, i2};
                uint32_t triBase = uint32_t(outVerts.size());
                for (int k = 0; k < 3; ++k) {
                    uint32_t vi = vIds[k];
                    Vec3 lp = {meshVerts[vi].x, meshVerts[vi].y, meshVerts[vi].z};
                    Vec4 ln = (vi < meshNormals.size()) ? meshNormals[vi] : Vec4(0.0f, 1.0f, 0.0f, 0.0f);
                    Vec4 uv = (vi < meshUvs.size()) ? meshUvs[vi] : Vec4(0.0f, 0.0f, 0.0f, 0.0f);
                    Vec3 wp = raster_detail::xformPoint(trs, lp);
                    Vec3 wn = raster_detail::xformNormal(trs, {ln.x, ln.y, ln.z}, sz);
                    int32_t vMat = (matId >= 0) ? matId : int32_t(std::lround(ln.w));
                    outVerts.push_back({wp.x, wp.y, wp.z, wn.x, wn.y, wn.z, uv.x, uv.y, objId, vMat});
                }
                outIdx.push_back(triBase + 0);
                outIdx.push_back(triBase + 1);
                outIdx.push_back(triBase + 2);
            }
        }
    }

    if (infiniteGround) {
        uint32_t base = uint32_t(outVerts.size());
        const float E = 500.0f;
        outVerts.push_back({-E, 0.0f, -E, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, -1, -2});
        outVerts.push_back({ E, 0.0f, -E, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, -1, -2});
        outVerts.push_back({ E, 0.0f,  E, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, -1, -2});
        outVerts.push_back({-E, 0.0f,  E, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, -1, -2});
        outIdx.push_back(base + 0); outIdx.push_back(base + 1); outIdx.push_back(base + 2);
        outIdx.push_back(base + 0); outIdx.push_back(base + 2); outIdx.push_back(base + 3);
    }
}

} // namespace aether
