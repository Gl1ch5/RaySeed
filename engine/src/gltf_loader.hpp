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

struct GltfJointData {
    std::string name;
    int parentIndex = -1;
    Mat4 inverseBindMatrix{};
    Mat4 localBindMatrix{};
};

struct GltfAnimKeyframe {
    float time = 0.0f;
    Vec4 value{0, 0, 0, 1}; // xyz for translation/scale, xyzw for quat rotation
};

struct GltfAnimChannel {
    int jointIndex = -1;
    std::string path; // "translation", "rotation", "scale"
    std::vector<GltfAnimKeyframe> keys;
};

struct GltfAnimClip {
    std::string name;
    float duration = 0.0f;
    std::vector<GltfAnimChannel> channels;
};

struct GltfSkinVertex {
    uint16_t joints[4]{0, 0, 0, 0};
    float weights[4]{1.0f, 0.0f, 0.0f, 0.0f};
};

struct GltfMeshData {
    std::vector<Vec4> positions; // xyz = local pos, w = 0
    std::vector<Vec4> normals;   // xyz = unit normal, w = local material index
    std::vector<Vec4> uvs;       // xy = uv0, zw = 0
    std::vector<uint32_t> indices;
    std::vector<GltfMaterialData> materials;
    std::vector<GltfJointData> joints;
    std::vector<GltfSkinVertex> skinVerts;
    std::vector<GltfAnimClip> animations;
    Vec3 aabbMin{ 1e30f,  1e30f,  1e30f};
    Vec3 aabbMax{-1e30f, -1e30f, -1e30f};
};

// CPU Linear-Blend Skinning evaluator (also feeds dynamic BLAS/BVH refit)
inline void evaluateLinearBlendSkinning(const GltfMeshData& mesh,
                                        const std::vector<Mat4>& jointWorldMats,
                                        std::vector<Vec4>& outPositions,
                                        std::vector<Vec4>& outNormals) {
    outPositions = mesh.positions;
    outNormals = mesh.normals;
    if (mesh.joints.empty() || mesh.skinVerts.size() != mesh.positions.size() || jointWorldMats.size() < mesh.joints.size()) {
        return;
    }
    std::vector<Mat4> skinMats(mesh.joints.size());
    for (size_t j = 0; j < mesh.joints.size(); ++j) {
        skinMats[j] = Mat4::mul(jointWorldMats[j], mesh.joints[j].inverseBindMatrix);
    }
    for (size_t vi = 0; vi < mesh.positions.size(); ++vi) {
        const auto& sv = mesh.skinVerts[vi];
        const Vec4& bp = mesh.positions[vi];
        const Vec4& bn = mesh.normals[vi];
        Vec3 sp{0, 0, 0}, sn{0, 0, 0};
        float wSum = 0.0f;
        for (int k = 0; k < 4; ++k) {
            float w = sv.weights[k];
            if (w <= 1e-5f || sv.joints[k] >= skinMats.size()) continue;
            const Mat4& M = skinMats[sv.joints[k]];
            Vec3 tp{
                M.m[0] * bp.x + M.m[4] * bp.y + M.m[8]  * bp.z + M.m[12],
                M.m[1] * bp.x + M.m[5] * bp.y + M.m[9]  * bp.z + M.m[13],
                M.m[2] * bp.x + M.m[6] * bp.y + M.m[10] * bp.z + M.m[14]
            };
            Vec3 tn{
                M.m[0] * bn.x + M.m[4] * bn.y + M.m[8]  * bn.z,
                M.m[1] * bn.x + M.m[5] * bn.y + M.m[9]  * bn.z,
                M.m[2] * bn.x + M.m[6] * bn.y + M.m[10] * bn.z
            };
            sp = sp + tp * w;
            sn = sn + tn * w;
            wSum += w;
        }
        if (wSum > 1e-4f) {
            outPositions[vi] = Vec4(sp, bp.w);
            outNormals[vi] = Vec4(normalize(sn), bn.w);
        }
    }
}

// Evaluate a glTF animation clip at timeSec into hierarchical joint world matrices
inline bool evaluateGltfAnimation(const GltfMeshData& mesh, int clipIndex, float timeSec,
                                  bool loop, std::vector<Mat4>& outJointWorlds) {
    if (mesh.joints.empty() || clipIndex < 0 || clipIndex >= int(mesh.animations.size())) return false;
    const auto& clip = mesh.animations[size_t(clipIndex)];
    float t = timeSec;
    if (clip.duration > 1e-5f) {
        if (loop) {
            t = std::fmod(t, clip.duration);
            if (t < 0.0f) t += clip.duration;
        } else {
            t = std::clamp(t, 0.0f, clip.duration);
        }
    } else {
        t = 0.0f;
    }

    size_t jCount = mesh.joints.size();
    std::vector<Vec3> trans(jCount, Vec3(0, 0, 0));
    std::vector<Vec4> rot(jCount, Vec4(0, 0, 0, 1));
    std::vector<Vec3> scl(jCount, Vec3(1, 1, 1));
    std::vector<bool> hasAnim(jCount, false);

    auto sampleChannel = [&](const GltfAnimChannel& ch) -> Vec4 {
        if (ch.keys.empty()) return Vec4(0, 0, 0, 1);
        if (ch.keys.size() == 1 || t <= ch.keys.front().time) return ch.keys.front().value;
        if (t >= ch.keys.back().time) return ch.keys.back().value;
        size_t hi = 1;
        while (hi < ch.keys.size() && ch.keys[hi].time < t) ++hi;
        const auto& k0 = ch.keys[hi - 1];
        const auto& k1 = ch.keys[hi];
        float span = std::max(1e-6f, k1.time - k0.time);
        float alpha = std::clamp((t - k0.time) / span, 0.0f, 1.0f);
        if (ch.path == "rotation") {
            // Shortest-arc normalized linear interpolation (fast nlerp for quaternions)
            Vec4 q0 = k0.value, q1 = k1.value;
            float d = q0.x * q1.x + q0.y * q1.y + q0.z * q1.z + q0.w * q1.w;
            if (d < 0.0f) { q1.x = -q1.x; q1.y = -q1.y; q1.z = -q1.z; q1.w = -q1.w; }
            Vec4 q(q0.x + (q1.x - q0.x) * alpha, q0.y + (q1.y - q0.y) * alpha,
                   q0.z + (q1.z - q0.z) * alpha, q0.w + (q1.w - q0.w) * alpha);
            float ql = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
            if (ql > 1e-6f) { q.x /= ql; q.y /= ql; q.z /= ql; q.w /= ql; }
            return q;
        }
        return Vec4(k0.value.x + (k1.value.x - k0.value.x) * alpha,
                    k0.value.y + (k1.value.y - k0.value.y) * alpha,
                    k0.value.z + (k1.value.z - k0.value.z) * alpha,
                    k0.value.w + (k1.value.w - k0.value.w) * alpha);
    };

    for (const auto& ch : clip.channels) {
        if (ch.jointIndex < 0 || size_t(ch.jointIndex) >= jCount) continue;
        Vec4 v = sampleChannel(ch);
        hasAnim[size_t(ch.jointIndex)] = true;
        if (ch.path == "translation") trans[size_t(ch.jointIndex)] = Vec3(v.x, v.y, v.z);
        else if (ch.path == "rotation") rot[size_t(ch.jointIndex)] = v;
        else if (ch.path == "scale") scl[size_t(ch.jointIndex)] = Vec3(v.x, v.y, v.z);
    }

    std::vector<Mat4> locals(jCount);
    for (size_t ji = 0; ji < jCount; ++ji) {
        if (!hasAnim[ji]) {
            locals[ji] = mesh.joints[ji].localBindMatrix;
            continue;
        }
        const Vec4& q = rot[ji];
        const Vec3& s = scl[ji];
        const Vec3& p = trans[ji];
        float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
        float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
        float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
        Mat4 m{};
        m.m[0]  = (1.0f - 2.0f * (yy + zz)) * s.x;
        m.m[1]  = (2.0f * (xy + wz)) * s.x;
        m.m[2]  = (2.0f * (xz - wy)) * s.x;
        m.m[3]  = 0.0f;
        m.m[4]  = (2.0f * (xy - wz)) * s.y;
        m.m[5]  = (1.0f - 2.0f * (xx + zz)) * s.y;
        m.m[6]  = (2.0f * (yz + wx)) * s.y;
        m.m[7]  = 0.0f;
        m.m[8]  = (2.0f * (xz + wy)) * s.z;
        m.m[9]  = (2.0f * (yz - wx)) * s.z;
        m.m[10] = (1.0f - 2.0f * (xx + yy)) * s.z;
        m.m[11] = 0.0f;
        m.m[12] = p.x; m.m[13] = p.y; m.m[14] = p.z; m.m[15] = 1.0f;
        locals[ji] = m;
    }

    outJointWorlds.resize(jCount);
    for (size_t ji = 0; ji < jCount; ++ji) {
        int par = mesh.joints[ji].parentIndex;
        if (par >= 0 && par < int(ji)) outJointWorlds[ji] = Mat4::mul(outJointWorlds[size_t(par)], locals[ji]);
        else outJointWorlds[ji] = locals[ji];
    }
    return true;
}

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
        // Extract skeleton (first skin) and animation clips
    if (data->skins_count > 0) {
        const cgltf_skin& skin = data->skins[0];
        out.joints.resize(skin.joints_count);
        for (cgltf_size ji = 0; ji < skin.joints_count; ++ji) {
            const cgltf_node* jn = skin.joints[ji];
            GltfJointData& jd = out.joints[ji];
            jd.name = (jn && jn->name) ? std::string(jn->name) : ("joint_" + std::to_string(ji));
            jd.parentIndex = -1;
            if (jn && jn->parent) {
                for (cgltf_size pj = 0; pj < skin.joints_count; ++pj) {
                    if (skin.joints[pj] == jn->parent) {
                        jd.parentIndex = int(pj);
                        break;
                    }
                }
            }
            if (skin.inverse_bind_matrices && ji < skin.inverse_bind_matrices->count) {
                float ibm[16] = {};
                cgltf_accessor_read_float(skin.inverse_bind_matrices, ji, ibm, 16);
                for (int k = 0; k < 16; ++k) jd.inverseBindMatrix.m[k] = ibm[k];
            }
            if (jn) {
                float lm[16] = {};
                cgltf_node_transform_local(jn, lm);
                for (int k = 0; k < 16; ++k) jd.localBindMatrix.m[k] = lm[k];
            }
        }

        for (cgltf_size ai = 0; ai < data->animations_count; ++ai) {
            const cgltf_animation& anim = data->animations[ai];
            GltfAnimClip clip;
            clip.name = anim.name ? std::string(anim.name) : ("anim_" + std::to_string(ai));
            clip.duration = 0.0f;
            for (cgltf_size ci = 0; ci < anim.channels_count; ++ci) {
                const cgltf_animation_channel& ch = anim.channels[ci];
                if (!ch.target_node || !ch.sampler || !ch.sampler->input || !ch.sampler->output) continue;
                int jIdx = -1;
                for (cgltf_size ji = 0; ji < skin.joints_count; ++ji) {
                    if (skin.joints[ji] == ch.target_node) { jIdx = int(ji); break; }
                }
                if (jIdx < 0) continue;
                GltfAnimChannel gc;
                gc.jointIndex = jIdx;
                int numComp = 3;
                if (ch.target_path == cgltf_animation_path_type_translation) gc.path = "translation";
                else if (ch.target_path == cgltf_animation_path_type_scale) gc.path = "scale";
                else if (ch.target_path == cgltf_animation_path_type_rotation) { gc.path = "rotation"; numComp = 4; }
                else continue;

                cgltf_size kCount = ch.sampler->input->count;
                if (ch.sampler->output->count < kCount) kCount = ch.sampler->output->count;
                gc.keys.resize(kCount);
                for (cgltf_size ki = 0; ki < kCount; ++ki) {
                    float t = 0.0f;
                    cgltf_accessor_read_float(ch.sampler->input, ki, &t, 1);
                    float v[4] = {0, 0, 0, 1};
                    cgltf_accessor_read_float(ch.sampler->output, ki, v, numComp);
                    gc.keys[ki].time = t;
                    gc.keys[ki].value = Vec4(v[0], v[1], v[2], v[3]);
                    if (t > clip.duration) clip.duration = t;
                }
                if (!gc.keys.empty()) clip.channels.push_back(std::move(gc));
            }
            if (!clip.channels.empty()) out.animations.push_back(std::move(clip));
        }
    }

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
            const cgltf_accessor* jntAcc = nullptr;
            const cgltf_accessor* wgtAcc = nullptr;
            for (cgltf_size ai = 0; ai < prim.attributes_count; ++ai) {
                const auto& attr = prim.attributes[ai];
                if (attr.type == cgltf_attribute_type_position) posAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_normal) nrmAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_texcoord && attr.index == 0) uvAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_joints && attr.index == 0) jntAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_weights && attr.index == 0) wgtAcc = attr.data;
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
            if (data->skins_count > 0 || (jntAcc && wgtAcc)) {
                out.skinVerts.resize(baseVert + vCount);
            }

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

                if (!out.skinVerts.empty()) {
                    GltfSkinVertex sv{};
                    if (jntAcc && vi < jntAcc->count) {
                        cgltf_uint j[4] = {0, 0, 0, 0};
                        cgltf_accessor_read_uint(jntAcc, vi, j, 4);
                        for (int k = 0; k < 4; ++k) sv.joints[k] = uint16_t(j[k]);
                    }
                    if (wgtAcc && vi < wgtAcc->count) {
                        float w[4] = {1, 0, 0, 0};
                        cgltf_accessor_read_float(wgtAcc, vi, w, 4);
                        for (int k = 0; k < 4; ++k) sv.weights[k] = w[k];
                    }
                    out.skinVerts[baseVert + vi] = sv;
                }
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
