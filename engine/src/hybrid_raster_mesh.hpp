#pragma once
#include "math_types.hpp"
#include "scene.hpp"
#include <cmath>
#include <cstdint>
#include <vector>

namespace aether {

struct RasterVertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    int32_t objId;
    int32_t matId;
};

inline void appendUnitBox(std::vector<RasterVertex>& verts, std::vector<uint32_t>& idx, int32_t objId, int32_t matId) {
    struct Face { float nx, ny, nz; float p[4][3]; };
    static const Face faces[6] = {
        { 0,  0,  1, {{-1,-1, 1}, { 1,-1, 1}, { 1, 1, 1}, {-1, 1, 1}}},
        { 0,  0, -1, {{ 1,-1,-1}, {-1,-1,-1}, {-1, 1,-1}, { 1, 1,-1}}},
        { 1,  0,  0, {{ 1,-1, 1}, { 1,-1,-1}, { 1, 1,-1}, { 1, 1, 1}}},
        {-1,  0,  0, {{-1,-1,-1}, {-1,-1, 1}, {-1, 1, 1}, {-1, 1,-1}}},
        { 0,  1,  0, {{-1, 1, 1}, { 1, 1, 1}, { 1, 1,-1}, {-1, 1,-1}}},
        { 0, -1,  0, {{-1,-1,-1}, { 1,-1,-1}, { 1,-1, 1}, {-1,-1, 1}}}
    };
    const float uvs[4][2] = {{0,0}, {1,0}, {1,1}, {0,1}};
    for (int f = 0; f < 6; ++f) {
        uint32_t base = uint32_t(verts.size());
        for (int k = 0; k < 4; ++k) {
            verts.push_back({faces[f].p[k][0], faces[f].p[k][1], faces[f].p[k][2],
                             faces[f].nx, faces[f].ny, faces[f].nz,
                             uvs[k][0], uvs[k][1], objId, matId});
        }
        idx.push_back(base + 0); idx.push_back(base + 1); idx.push_back(base + 2);
        idx.push_back(base + 0); idx.push_back(base + 2); idx.push_back(base + 3);
    }
}

inline void appendUnitSphere(std::vector<RasterVertex>& verts, std::vector<uint32_t>& idx, int32_t objId, int32_t matId,
                             int stacks = 24, int slices = 48) {
    const float pi = 3.14159265359f;
    uint32_t base = uint32_t(verts.size());
    for (int i = 0; i <= stacks; ++i) {
        float v = float(i) / float(stacks);
        float phi = v * pi;
        float sp = std::sin(phi), cp = std::cos(phi);
        for (int j = 0; j <= slices; ++j) {
            float u = float(j) / float(slices);
            float theta = u * 2.0f * pi;
            float x = sp * std::cos(theta);
            float y = cp;
            float z = sp * std::sin(theta);
            verts.push_back({x, y, z, x, y, z, u, v, objId, matId});
        }
    }
    int stride = slices + 1;
    for (int i = 0; i < stacks; ++i) {
        for (int j = 0; j < slices; ++j) {
            uint32_t a = base + uint32_t(i * stride + j);
            uint32_t b = a + 1;
            uint32_t c = base + uint32_t((i + 1) * stride + j);
            uint32_t d = c + 1;
            idx.push_back(a); idx.push_back(c); idx.push_back(b);
            idx.push_back(b); idx.push_back(c); idx.push_back(d);
        }
    }
}

inline void appendUnitCylinder(std::vector<RasterVertex>& verts, std::vector<uint32_t>& idx, int32_t objId, int32_t matId,
                               int segs = 48) {
    const float pi = 3.14159265359f;
    // Side surface
    uint32_t sideBase = uint32_t(verts.size());
    for (int i = 0; i <= segs; ++i) {
        float u = float(i) / float(segs);
        float a = u * 2.0f * pi;
        float cx = std::cos(a), cz = std::sin(a);
        verts.push_back({cx, -1.0f, cz, cx, 0.0f, cz, u, 0.0f, objId, matId});
        verts.push_back({cx,  1.0f, cz, cx, 0.0f, cz, u, 1.0f, objId, matId});
    }
    for (int i = 0; i < segs; ++i) {
        uint32_t b0 = sideBase + uint32_t(i * 2);
        uint32_t t0 = b0 + 1;
        uint32_t b1 = b0 + 2;
        uint32_t t1 = b0 + 3;
        idx.push_back(b0); idx.push_back(t0); idx.push_back(b1);
        idx.push_back(b1); idx.push_back(t0); idx.push_back(t1);
    }
    // Top & bottom caps
    for (int cap = 0; cap < 2; ++cap) {
        float y = (cap == 0) ? 1.0f : -1.0f;
        uint32_t centerIdx = uint32_t(verts.size());
        verts.push_back({0.0f, y, 0.0f, 0.0f, y, 0.0f, 0.5f, 0.5f, objId, matId});
        uint32_t ringStart = uint32_t(verts.size());
        for (int i = 0; i <= segs; ++i) {
            float a = (float(i) / float(segs)) * 2.0f * pi;
            float cx = std::cos(a), cz = std::sin(a);
            verts.push_back({cx, y, cz, 0.0f, y, 0.0f, cx * 0.5f + 0.5f, cz * 0.5f + 0.5f, objId, matId});
        }
        for (int i = 0; i < segs; ++i) {
            uint32_t v0 = ringStart + uint32_t(i);
            uint32_t v1 = ringStart + uint32_t(i + 1);
            if (cap == 0) {
                idx.push_back(centerIdx); idx.push_back(v1); idx.push_back(v0);
            } else {
                idx.push_back(centerIdx); idx.push_back(v0); idx.push_back(v1);
            }
        }
    }
}

inline void buildHybridRasterGeometry(
    const std::vector<GpuObject>& gpuObjs,
    const Scene& scene,
    bool infiniteGround,
    std::vector<RasterVertex>& outVerts,
    std::vector<uint32_t>& outIndices)
{
    outVerts.clear();
    outIndices.clear();
    outVerts.reserve(gpuObjs.size() * 64 + 16);
    outIndices.reserve(gpuObjs.size() * 96 + 16);

    for (size_t oi = 0; oi < gpuObjs.size(); ++oi) {
        const GpuObject& o = gpuObjs[oi];
        int pType = int(o.pos_type.w + 0.5f);
        int32_t objId = int32_t(oi);
        int32_t matId = int32_t(std::floor(o.rot_matId.w + 0.5f));

        if (pType == 0) {
            appendUnitBox(outVerts, outIndices, objId, matId);
        } else if (pType == 1) {
            appendUnitSphere(outVerts, outIndices, objId, matId);
        } else if (pType == 2) {
            appendUnitCylinder(outVerts, outIndices, objId, matId);
        } else if (pType == 3) {
            int triOff = int(o.anim_flags.x + 0.5f);
            int triCount = int(o.anim_flags.y + 0.5f);
            std::lock_guard<std::mutex> lock(scene.mtx);
            for (int t = 0; t < triCount; ++t) {
                size_t base = size_t(triOff + t) * 3;
                if (base + 2 >= scene.meshIndices.size()) break;
                uint32_t vBase = uint32_t(outVerts.size());
                for (int k = 0; k < 3; ++k) {
                    uint32_t vi = scene.meshIndices[base + k];
                    if (vi >= scene.meshVerts.size()) continue;
                    const Vec4& vp = scene.meshVerts[vi];
                    const Vec4& vn = (vi < scene.meshNormals.size()) ? scene.meshNormals[vi] : Vec4(0, 1, 0, -1);
                    const Vec4& vu = (vi < scene.meshUvs.size()) ? scene.meshUvs[vi] : Vec4(0, 0, 0, 0);
                    int32_t triMat = (matId >= 0) ? matId : int32_t(std::floor(vn.w + 0.5f));
                    outVerts.push_back({vp.x, vp.y, vp.z, vn.x, vn.y, vn.z, vu.x, vu.y, objId, triMat});
                }
                if (outVerts.size() == vBase + 3) {
                    outIndices.push_back(vBase + 0);
                    outIndices.push_back(vBase + 1);
                    outIndices.push_back(vBase + 2);
                }
            }
        }
    }

    if (infiniteGround) {
        uint32_t base = uint32_t(outVerts.size());
        outVerts.push_back({-1.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, -2, -2});
        outVerts.push_back({ 1.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, -2, -2});
        outVerts.push_back({ 1.0f, 0.0f,  1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, -2, -2});
        outVerts.push_back({-1.0f, 0.0f,  1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, -2, -2});
        outIndices.push_back(base + 0); outIndices.push_back(base + 2); outIndices.push_back(base + 1);
        outIndices.push_back(base + 0); outIndices.push_back(base + 3); outIndices.push_back(base + 2);
    }
}

} // namespace aether
