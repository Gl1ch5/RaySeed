#pragma once
#include "math_types.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#ifndef CGLTF_IMPLEMENTATION
#define CGLTF_IMPLEMENTATION
#endif
#include "../external/cgltf.h"

namespace aether {

struct GltfMaterialData {
    std::string name;
    Vec3 albedo{0.8f, 0.8f, 0.8f};
    float metallic = 0.0f;
    float roughness = 0.5f;
    Vec3 emissive{0.0f, 0.0f, 0.0f};
    float emissiveIntensity = 0.0f;
    float transmission = 0.0f;
    float clearcoat = 0.0f;
};

struct GltfMeshData {
    std::vector<Vec4> positions; // xyz = local pos, w = 0
    std::vector<Vec4> normals;   // xyz = unit normal, w = local material index
    std::vector<Vec4> uvs;       // xy = uv0, zw = 0
    std::vector<uint32_t> indices;
    std::vector<GltfMaterialData> materials;
    Vec3 aabbMin{ 1e30f,  1e30f,  1e30f};
    Vec3 aabbMax{-1e30f, -1e30f, -1e30f};
};

inline bool loadGltfMeshFile(const std::string& path, GltfMeshData& out, std::string* errOut = nullptr) {
    out = GltfMeshData{};
    cgltf_options opts{};
    cgltf_data* data = nullptr;
    cgltf_result res = cgltf_parse_file(&opts, path.c_str(), &data);
    if (res != cgltf_result_success || !data) {
        if (errOut) *errOut = "cgltf_parse_file failed: " + path;
        return false;
    }
    res = cgltf_load_buffers(&opts, data, path.c_str());
    if (res != cgltf_result_success) {
        cgltf_free(data);
        if (errOut) *errOut = "cgltf_load_buffers failed: " + path;
        return false;
    }

    // Extract materials
    for (cgltf_size i = 0; i < data->materials_count; ++i) {
        const cgltf_material& cm = data->materials[i];
        GltfMaterialData gm;
        gm.name = cm.name ? std::string(cm.name) : ("gltf_mat_" + std::to_string(i));
        if (cm.has_pbr_metallic_roughness) {
            const auto& pbr = cm.pbr_metallic_roughness;
            gm.albedo = Vec3(pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2]);
            gm.metallic = std::clamp(pbr.metallic_factor, 0.0f, 1.0f);
            gm.roughness = std::clamp(pbr.roughness_factor, 0.04f, 1.0f);
        }
        if (cm.has_transmission) {
            gm.transmission = std::clamp(cm.transmission.transmission_factor, 0.0f, 1.0f);
        }
        if (cm.has_clearcoat) {
            gm.clearcoat = std::clamp(cm.clearcoat.clearcoat_factor, 0.0f, 1.0f);
        }
        gm.emissive = Vec3(cm.emissive_factor[0], cm.emissive_factor[1], cm.emissive_factor[2]);
        float emMax = std::max({gm.emissive.x, gm.emissive.y, gm.emissive.z});
        if (emMax > 1e-4f) {
            gm.emissiveIntensity = cm.has_emissive_strength ? cm.emissive_strength.emissive_strength : 1.0f;
        }
        out.materials.push_back(gm);
    }

    auto appendMeshWithMatrix = [&](const cgltf_mesh* mesh, const float m[16]) {
        if (!mesh) return;
        // Exact inverse-transpose of upper-left 3x3 (column-major cgltf matrix)
        const float c00 =  (m[5] * m[10] - m[9] * m[6]);
        const float c01 = -(m[1] * m[10] - m[9] * m[2]);
        const float c02 =  (m[1] * m[6]  - m[5] * m[2]);
        const float c10 = -(m[4] * m[10] - m[8] * m[6]);
        const float c11 =  (m[0] * m[10] - m[8] * m[2]);
        const float c12 = -(m[0] * m[6]  - m[4] * m[2]);
        const float c20 =  (m[4] * m[9]  - m[8] * m[5]);
        const float c21 = -(m[0] * m[9]  - m[8] * m[1]);
        const float c22 =  (m[0] * m[5]  - m[4] * m[1]);
        const float det = m[0] * c00 + m[4] * c01 + m[8] * c02;
        const bool singular = (std::fabs(det) < 1e-12f);
        const bool mirrored = (det < 0.0f);
        const float invDet = singular ? 0.0f : (1.0f / det);

        auto xformPoint = [&](const Vec3& p) -> Vec3 {
            return Vec3(
                m[0] * p.x + m[4] * p.y + m[8]  * p.z + m[12],
                m[1] * p.x + m[5] * p.y + m[9]  * p.z + m[13],
                m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]
            );
        };
        auto xformNormal = [&](const Vec3& n) -> Vec3 {
            if (singular) return Vec3(0, 1, 0);
            Vec3 r(
                (c00 * n.x + c01 * n.y + c02 * n.z) * invDet,
                (c10 * n.x + c11 * n.y + c12 * n.z) * invDet,
                (c20 * n.x + c21 * n.y + c22 * n.z) * invDet
            );
            float l = length(r);
            return (l > 1e-6f) ? (r / l) : Vec3(0, 1, 0);
        };

        for (cgltf_size pi = 0; pi < mesh->primitives_count; ++pi) {
            const cgltf_primitive& prim = mesh->primitives[pi];
            if (prim.type != cgltf_primitive_type_triangles) continue;

            const cgltf_accessor* posAcc = nullptr;
            const cgltf_accessor* nrmAcc = nullptr;
            const cgltf_accessor* uvAcc  = nullptr;
            for (cgltf_size ai = 0; ai < prim.attributes_count; ++ai) {
                const auto& attr = prim.attributes[ai];
                if (attr.type == cgltf_attribute_type_position) posAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_normal) nrmAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_texcoord && attr.index == 0) uvAcc = attr.data;
            }
            if (!posAcc || posAcc->count == 0) continue;

            int localMatIdx = -1;
            if (prim.material && data->materials) {
                localMatIdx = int(prim.material - data->materials);
            }

            uint32_t baseVert = uint32_t(out.positions.size());
            size_t vCount = size_t(posAcc->count);
            out.positions.resize(baseVert + vCount);
            out.normals.resize(baseVert + vCount);
            out.uvs.resize(baseVert + vCount);

            for (size_t vi = 0; vi < vCount; ++vi) {
                float p[3] = {0, 0, 0};
                cgltf_accessor_read_float(posAcc, vi, p, 3);
                Vec3 wp = xformPoint(Vec3(p[0], p[1], p[2]));
                out.positions[baseVert + vi] = Vec4(wp, 0.0f);
                out.aabbMin.x = std::min(out.aabbMin.x, wp.x);
                out.aabbMin.y = std::min(out.aabbMin.y, wp.y);
                out.aabbMin.z = std::min(out.aabbMin.z, wp.z);
                out.aabbMax.x = std::max(out.aabbMax.x, wp.x);
                out.aabbMax.y = std::max(out.aabbMax.y, wp.y);
                out.aabbMax.z = std::max(out.aabbMax.z, wp.z);

                Vec3 wn(0, 1, 0);
                if (nrmAcc && vi < nrmAcc->count) {
                    float n[3] = {0, 1, 0};
                    cgltf_accessor_read_float(nrmAcc, vi, n, 3);
                    wn = xformNormal(Vec3(n[0], n[1], n[2]));
                }
                out.normals[baseVert + vi] = Vec4(wn, float(localMatIdx));

                float uv[2] = {0, 0};
                if (uvAcc && vi < uvAcc->count) {
                    cgltf_accessor_read_float(uvAcc, vi, uv, 2);
                }
                out.uvs[baseVert + vi] = Vec4(uv[0], uv[1], 0.0f, 0.0f);
            }

            size_t startIdx = out.indices.size();
            if (prim.indices && prim.indices->count >= 3) {
                size_t ic = (prim.indices->count / 3) * 3;
                out.indices.reserve(startIdx + ic);
                for (size_t ii = 0; ii < ic; ++ii) {
                    cgltf_size idx = cgltf_accessor_read_index(prim.indices, ii);
                    if (idx < vCount) out.indices.push_back(baseVert + uint32_t(idx));
                    else out.indices.push_back(baseVert);
                }
            } else {
                size_t ic = (vCount / 3) * 3;
                out.indices.reserve(startIdx + ic);
                for (size_t ii = 0; ii < ic; ++ii) out.indices.push_back(baseVert + uint32_t(ii));
            }

            // Flip triangle winding under negative-determinant (mirrored) transforms
            if (mirrored) {
                for (size_t ii = startIdx; ii + 2 < out.indices.size(); ii += 3) {
                    std::swap(out.indices[ii + 1], out.indices[ii + 2]);
                }
            }

            // Compute flat face normals if mesh lacked vertex normals
            if (!nrmAcc) {
                for (size_t ii = startIdx; ii + 2 < out.indices.size(); ii += 3) {
                    uint32_t i0 = out.indices[ii], i1 = out.indices[ii + 1], i2 = out.indices[ii + 2];
                    Vec3 p0(out.positions[i0].x, out.positions[i0].y, out.positions[i0].z);
                    Vec3 p1(out.positions[i1].x, out.positions[i1].y, out.positions[i1].z);
                    Vec3 p2(out.positions[i2].x, out.positions[i2].y, out.positions[i2].z);
                    Vec3 fn = normalize(cross(p1 - p0, p2 - p0));
                    if (dot(fn, fn) < 1e-6f) fn = Vec3(0, 1, 0);
                    out.normals[i0] = Vec4(fn, float(localMatIdx));
                    out.normals[i1] = Vec4(fn, float(localMatIdx));
                    out.normals[i2] = Vec4(fn, float(localMatIdx));
                }
            }
        }
    };

    bool hadNodes = false;
    auto traverseNode = [&](auto& self, const cgltf_node* node) -> void {
        if (!node) return;
        if (node->mesh) {
            hadNodes = true;
            float worldM[16];
            cgltf_node_transform_world(node, worldM);
            appendMeshWithMatrix(node->mesh, worldM);
        }
        for (cgltf_size ci = 0; ci < node->children_count; ++ci) {
            self(self, node->children[ci]);
        }
    };

    const cgltf_scene* activeScene = data->scene
        ? data->scene
        : (data->scenes_count > 0 ? &data->scenes[0] : nullptr);
    if (activeScene) {
        for (cgltf_size ni = 0; ni < activeScene->nodes_count; ++ni) {
            traverseNode(traverseNode, activeScene->nodes[ni]);
        }
    } else {
        for (cgltf_size ni = 0; ni < data->nodes_count; ++ni) {
            const cgltf_node* node = &data->nodes[ni];
            if (!node->mesh) continue;
            hadNodes = true;
            float worldM[16];
            cgltf_node_transform_world(node, worldM);
            appendMeshWithMatrix(node->mesh, worldM);
        }
    }
    if (!hadNodes && !activeScene) {
        const float ident[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        for (cgltf_size mi = 0; mi < data->meshes_count; ++mi) {
            appendMeshWithMatrix(&data->meshes[mi], ident);
        }
    }

    cgltf_free(data);

    if (out.indices.size() < 3) {
        if (errOut) *errOut = "glTF contains no triangles: " + path;
        return false;
    }
    if (out.aabbMin.x > out.aabbMax.x) {
        out.aabbMin = Vec3(-0.5f, -0.5f, -0.5f);
        out.aabbMax = Vec3( 0.5f,  0.5f,  0.5f);
    }
    std::cout << "[RaySeed glTF] Loaded " << path << " (" << (out.indices.size() / 3)
              << " tris, " << out.positions.size() << " verts, "
              << out.materials.size() << " mats)\n";
    return true;
}

} // namespace aether
