#pragma once
#include "json_lite.hpp"
#include "math_types.hpp"
#include "gltf_loader.hpp"
#include "mesh_ops.hpp"
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace aether {

inline constexpr size_t MAX_OBJECTS     = 2048;
inline constexpr size_t MAX_MATERIALS   = 512;
inline constexpr size_t MAX_LIGHTS      = 256;
inline constexpr size_t MAX_BVH_NODES   = 4096;
inline constexpr size_t MAX_MESH_ASSETS = 256;

struct MaterialDef {
    std::string name;
    Vec3 albedo{0.76f, 0.76f, 0.75f};
    float metallic = 0.0f;
    float roughness = 0.78f;
    float clearcoat = 0.0f;
    float transmission = 0.0f;
    Vec3 emissive{0.0f, 0.0f, 0.0f};
    float emissiveIntensity = 0.0f;
    std::string detail = "none";
    std::string albedoTexture;
    int albedoTexIndex = -1;
};

struct ObjectDef {
    uint32_t id = 0;
    std::string name;
    std::string type = "box"; // box, sphere, cylinder, mesh
    std::string meshPath;
    int meshSlot = -1;
    Vec3 position{0, 0, 0};
    Vec3 size{1, 1, 1};
    Vec3 rotation{0, 0, 0};
    Vec3 prevPosition{0, 0, 0};
    Vec3 prevSize{1, 1, 1};
    Vec3 prevRotation{0, 0, 0};
    bool hasPrevTransform = false;
    std::string material = "default";
    bool hasMaterialOverride = false;
    bool solid = true;
    uint32_t parentId = 0;
    std::string pendingParentName;
    bool visible = true;
    bool isGroupAnchor = false;
    uint32_t layerMask = 0xFFFFFFFFu;
    std::string prefabPath;
    std::string procSpecJson;
    std::string sourceChunkPath;
    float maxDrawDist = 0.0f; // 0 = unlimited; >0 enables distance culling in packGpuBuffers
    std::vector<std::string> tags;
    std::unordered_map<std::string, std::string> components;
    Vec3 prevWorldPos{0, 0, 0};
    Vec3 prevWorldRot{0, 0, 0};
    Vec3 prevWorldSize{1, 1, 1};
    bool hasPrevWorldTransform = false;
    std::string animClip;
    float animTime = 0.0f;
    float animSpeed = 1.0f;
    bool animLoop = true;
    bool animPlaying = false;
};

struct RaycastHit {
    uint32_t objectId = 0;
    float distance = 0.0f;
    Vec3 position{0, 0, 0};
    Vec3 normal{0, 1, 0};
};

struct LightDef {
    std::string name;
    std::string type = "point"; // point, spot
    Vec3 position{0, 4, 0};
    Vec3 color{1, 1, 1};
    float intensity = 10.0f;
    float radius = 18.0f;
    Vec3 direction{0, -1, 0};
    float innerAngleDeg = 20.0f;
    float outerAngleDeg = 38.0f;
};

struct CameraDef {
    Vec3 position{0.0f, 3.2f, 10.5f};
    float yaw = 0.0f;
    float pitch = -0.18f;
    float roll = 0.0f;
    float fovDeg = 70.0f;

    void getBasis(Vec3& right, Vec3& up, Vec3& forward) const {
        float cp = std::cos(pitch);
        forward = normalize(Vec3(std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp));
        Vec3 baseRight = normalize(cross(forward, Vec3(0, 1, 0)));
        Vec3 baseUp = normalize(cross(baseRight, forward));
        float cr = std::cos(roll), sr = std::sin(roll);
        right = normalize(baseRight * cr + baseUp * sr);
        up    = normalize(baseUp * cr - baseRight * sr);
    }
};

struct EnvironmentDef {
    std::string hdriPath = "engine/assets/sky/kloofendal_48d_partly_cloudy_puresky_2k.hdr";
    float hdriExposure = 1.25f;
    float hdriYaw = 0.65f;
    int skyMode = 0;          // 0 = hdri, 1 = procedural (Nishita)
    float sunElevation = 24.0f; // degrees
    float sunAzimuth = -145.0f; // degrees
    float turbidity = 2.5f;
    Vec3 sunDir{0.52f, 0.56f, -0.64f};
    float sunIntensity = 5.2f;
    Vec3 sunColor{1.0f, 0.96f, 0.89f};
    float giStrength = 1.15f;
    float reflStrength = 1.0f;
    float sunSpecScale = 1.0f;
    float exposure = 0.95f;
    float bloomStrength = 0.07f;
    float hazeDensity = 0.0f;
    int toneMapMode = 0;
    std::string lutName;
    float lutIntensity = 0.0f;
    int debugMode = 0;
    bool infiniteGround = false;
    std::string groundMaterial = "proto_light";

    void updateSunDirFromAngles() {
        float el = sunElevation * 0.0174532925f;
        float az = sunAzimuth * 0.0174532925f;
        sunDir = normalize(Vec3(std::cos(el) * std::sin(az), std::sin(el), -std::cos(el) * std::cos(az)));
    }
};

inline Vec3 jsonToVec3(const Json& j, Vec3 def) {
    if (!j.isArray() || j.aval.size() < 3) return def;
    return {j.at(0).asFloat(def.x), j.at(1).asFloat(def.y), j.at(2).asFloat(def.z)};
}

inline Json vec3ToJson(const Vec3& v) {
    Json a = Json::array();
    a.push(v.x); a.push(v.y); a.push(v.z);
    return a;
}

class Scene {
public:
    std::string title = "RaySeed Starter Scene";
    CameraDef camera;
    EnvironmentDef env;
    std::vector<MaterialDef> materials;
    std::vector<ObjectDef> objects;
    std::vector<LightDef> lights;
    struct LoadedMeshAsset {
        std::string path;
        uint32_t vertOffset = 0;
        uint32_t vertCount = 0;
        uint32_t triOffset = 0;
        uint32_t triCount = 0;
        Vec3 aabbMin{-0.5f, -0.5f, -0.5f};
        Vec3 aabbMax{ 0.5f,  0.5f,  0.5f};
        GltfMeshData skinData; // populated when mesh has glTF joints/animations
    };

    struct UndoSnapshot {
        std::vector<ObjectDef> objects;
    };
    static constexpr size_t MAX_UNDO_STEPS = 48;
    std::vector<UndoSnapshot> undoStack;
    std::vector<UndoSnapshot> redoStack;
    static constexpr size_t MAX_BINDLESS_TEXTURES = 64;
    std::vector<std::string> texturePaths;
    bool texturesDirty = false;

    int registerTexturePathLocked(const std::string& p) {
        if (p.empty()) return -1;
        for (size_t i = 0; i < texturePaths.size(); ++i) {
            if (texturePaths[i] == p) return int(i);
        }
        if (texturePaths.size() >= MAX_BINDLESS_TEXTURES) return -1;
        int idx = int(texturePaths.size());
        texturePaths.push_back(p);
        texturesDirty = true;
        return idx;
    }

    void pushUndoLocked() {
        undoStack.push_back(UndoSnapshot{objects});
        if (undoStack.size() > MAX_UNDO_STEPS) undoStack.erase(undoStack.begin());
        redoStack.clear();
    }

    void pushUndo() {
        std::lock_guard<std::mutex> lk(mtx);
        pushUndoLocked();
    }

    bool undo() {
        std::lock_guard<std::mutex> lk(mtx);
        if (undoStack.empty()) return false;
        redoStack.push_back(UndoSnapshot{objects});
        if (redoStack.size() > MAX_UNDO_STEPS) redoStack.erase(redoStack.begin());
        objects = std::move(undoStack.back().objects);
        undoStack.pop_back();
        geometryDirty = true;
        dirty = true;
        resetHistory = true;
        return true;
    }

    bool redo() {
        std::lock_guard<std::mutex> lk(mtx);
        if (redoStack.empty()) return false;
        undoStack.push_back(UndoSnapshot{objects});
        if (undoStack.size() > MAX_UNDO_STEPS) undoStack.erase(undoStack.begin());
        objects = std::move(redoStack.back().objects);
        redoStack.pop_back();
        geometryDirty = true;
        dirty = true;
        resetHistory = true;
        return true;
    }

    // Advance active glTF skeletal animations and update vertex buffers for BLAS/BVH refit
    bool updateAnimations(float dt) {
        std::lock_guard<std::mutex> lk(mtx);
        bool anyUpdated = false;
        for (auto& o : objects) {
            if (!o.animPlaying || o.meshSlot < 0 || o.meshSlot >= int(meshAssets.size())) continue;
            auto& ma = meshAssets[size_t(o.meshSlot)];
            if (ma.skinData.joints.empty() || ma.skinData.animations.empty()) continue;
            int clipIdx = 0;
            if (!o.animClip.empty()) {
                for (size_t ci = 0; ci < ma.skinData.animations.size(); ++ci) {
                    if (ma.skinData.animations[ci].name == o.animClip) { clipIdx = int(ci); break; }
                }
            }
            o.animTime += dt * o.animSpeed;
            std::vector<Mat4> jWorlds;
            if (!evaluateGltfAnimation(ma.skinData, clipIdx, o.animTime, o.animLoop, jWorlds)) continue;
            std::vector<Vec4> outPos, outNrm;
            evaluateLinearBlendSkinning(ma.skinData, jWorlds, outPos, outNrm);
            size_t count = std::min(size_t(ma.vertCount), outPos.size());
            if (ma.vertOffset + count <= meshVerts.size() && ma.vertOffset + count <= meshNormals.size()) {
                for (size_t vi = 0; vi < count; ++vi) {
                    meshVerts[ma.vertOffset + vi] = outPos[vi];
                    float savedMatId = meshNormals[ma.vertOffset + vi].w;
                    meshNormals[ma.vertOffset + vi] = Vec4(outNrm[vi].x, outNrm[vi].y, outNrm[vi].z, savedMatId);
                }
                anyUpdated = true;
            }
        }
        if (anyUpdated) {
            meshesDirty = true;
            geometryDirty = true;
            dirty = true;
        }
        return anyUpdated;
    }

    bool dirty = true;
    bool geometryDirty = true;
    bool lightsDirty = false;
    bool hdriDirty = true;
    bool meshesDirty = false;
    bool lutDirty = false;
    bool colorGradingDirty = false;
    bool hasActiveMotion = false;
    bool resetHistory = true;
    uint32_t nextObjectId = 1;
    std::vector<uint32_t> bvhObjectOrder;
    std::unordered_map<std::string, std::string> addonConfigs;
    std::vector<LoadedMeshAsset> meshAssets;
    std::vector<Vec4> meshVerts;
    std::vector<Vec4> meshNormals;
    std::vector<Vec4> meshUvs;
    std::vector<uint32_t> meshIndices;
    std::string sceneBaseDir;
    std::vector<std::string> loadedIncludes;
    std::string uiHtmlPath;
    mutable std::mutex mtx;

    static std::string dirOfPath(const std::string& p) {
        size_t pos = p.find_last_of("/\\");
        return (pos == std::string::npos) ? std::string() : p.substr(0, pos + 1);
    }

    static std::string resolveRelPath(const std::string& baseDir, const std::string& rel) {
        if (rel.empty()) return rel;
        if (rel[0] == '/' || (rel.size() > 1 && rel[1] == ':')) return rel;
        if (!baseDir.empty()) {
            std::string cand = baseDir + rel;
            std::ifstream tf(cand);
            if (tf.is_open()) return cand;
        }
        return rel;
    }

    static int primTypeToInt(const std::string& s) {
        if (s == "sphere") return 1;
        if (s == "cylinder") return 2;
        if (s == "mesh" || s == "proc_mesh") return 3;
        return 0;
    }

    int registerProcMeshLocked(const std::string& cacheKey, const Json& spec, std::string* errOut = nullptr) {
        if (!cacheKey.empty()) {
            for (size_t i = 0; i < meshAssets.size(); ++i) {
                if (meshAssets[i].path == cacheKey) return int(i);
            }
        }
        if (meshAssets.size() >= MAX_MESH_ASSETS) {
            if (errOut) *errOut = "Scene exceeds MAX_MESH_ASSETS";
            return -1;
        }
        ProcMesh pm;
        if (!mesh_ops::buildProceduralMesh(spec, pm, errOut)) return -1;

        LoadedMeshAsset asset;
        asset.path = cacheKey.empty() ? ("proc_mesh_" + std::to_string(meshAssets.size())) : cacheKey;
        asset.vertOffset = uint32_t(meshVerts.size());
        asset.vertCount = uint32_t(pm.positions.size());
        asset.triOffset = uint32_t(meshIndices.size() / 3);
        asset.triCount = uint32_t(pm.indices.size() / 3);
        asset.aabbMin = pm.aabbMin;
        asset.aabbMax = pm.aabbMax;

        for (size_t vi = 0; vi < pm.positions.size(); ++vi) {
            meshVerts.push_back(Vec4(pm.positions[vi], 0.0f));
            meshNormals.push_back(Vec4(pm.normals[vi], -1.0f)); // -1 = use object material
            meshUvs.push_back(vi < pm.uvs.size() ? pm.uvs[vi] : Vec4(0, 0, 0, 0));
        }
        for (uint32_t idx : pm.indices) {
            meshIndices.push_back(asset.vertOffset + idx);
        }
        int slot = int(meshAssets.size());
        meshAssets.push_back(asset);
        meshesDirty = true;
        return slot;
    }

    int ensureMeshLoaded(const std::string& path) {
        if (path.empty()) return -1;
        for (size_t i = 0; i < meshAssets.size(); ++i) {
            if (meshAssets[i].path == path) return int(i);
        }
        if (meshAssets.size() >= MAX_MESH_ASSETS) return -1;
        GltfMeshData gd;
        std::string err;
        if (!loadGltfMeshFile(path, gd, &err)) {
            std::cerr << "[RaySeed] " << err << "\n";
            return -1;
        }
        // Import glTF materials into scene.materials (respecting MAX_MATERIALS)
        std::vector<int> matRemap(gd.materials.size(), -1);
        for (size_t mi = 0; mi < gd.materials.size(); ++mi) {
            if (materials.size() >= MAX_MATERIALS) break;
            MaterialDef md;
            md.name = "gltf_" + std::to_string(meshAssets.size()) + "_" + gd.materials[mi].name;
            md.albedo = gd.materials[mi].albedo;
            md.metallic = gd.materials[mi].metallic;
            md.roughness = gd.materials[mi].roughness;
            md.clearcoat = gd.materials[mi].clearcoat;
            md.transmission = gd.materials[mi].transmission;
            md.emissive = gd.materials[mi].emissive;
            md.emissiveIntensity = gd.materials[mi].emissiveIntensity;
            matRemap[mi] = int(materials.size());
            materials.push_back(md);
        }
        LoadedMeshAsset asset;
        asset.path = path;
        asset.vertOffset = uint32_t(meshVerts.size());
        asset.vertCount = uint32_t(gd.positions.size());
        asset.triOffset = uint32_t(meshIndices.size() / 3);
        asset.triCount = uint32_t(gd.indices.size() / 3);
        asset.aabbMin = gd.aabbMin;
        asset.aabbMax = gd.aabbMax;
        if (!gd.joints.empty()) asset.skinData = gd;

        for (size_t vi = 0; vi < gd.positions.size(); ++vi) {
            meshVerts.push_back(gd.positions[vi]);
            Vec4 n = gd.normals[vi];
            int lmid = int(n.w);
            int gmid = (lmid >= 0 && lmid < int(matRemap.size())) ? matRemap[lmid] : -1;
            n.w = float(gmid);
            meshNormals.push_back(n);
            meshUvs.push_back(gd.uvs[vi]);
        }
        for (uint32_t idx : gd.indices) {
            meshIndices.push_back(asset.vertOffset + idx);
        }
        int slot = int(meshAssets.size());
        meshAssets.push_back(asset);
        meshesDirty = true;
        return slot;
    }

    bool tryParseObjectJson(const Json& jo, ObjectDef& outObj, std::string* errOut = nullptr) {
        ObjectDef o;
        o.type = jo["type"].asStr("box");
        o.meshPath = jo["mesh"].asStr("");
        if (o.type == "proc_mesh" || jo.has("ops")) {
            std::string specDump = jo.has("ops") ? jo["ops"].dump() : jo.dump();
            int slot = registerProcMeshLocked("proc:" + specDump, jo, errOut);
            if (slot < 0) return false;
            o.type = "proc_mesh";
            o.meshSlot = slot;
            o.procSpecJson = specDump;
            o.hasMaterialOverride = true;
        } else if (!o.meshPath.empty() || o.type == "mesh") {
            if (o.meshPath.empty()) {
                if (errOut) *errOut = "mesh object requires non-empty 'mesh' path";
                return false;
            }
            std::string resolvedMesh = resolveRelPath(sceneBaseDir, o.meshPath);
            int slot = ensureMeshLoaded(resolvedMesh);
            if (slot < 0) {
                if (errOut) *errOut = "Failed to load glTF/GLB mesh: " + o.meshPath;
                return false;
            }
            o.type = "mesh";
            o.meshSlot = slot;
        }
        o.id = nextObjectId++;
        o.name = jo["name"].asStr("obj_" + std::to_string(o.id));
        o.position = jsonToVec3(jo["position"], o.position);
        o.size = jsonToVec3(jo["size"], (o.type == "mesh" || o.type == "proc_mesh") ? Vec3(1, 1, 1) : o.size);
        o.rotation = jsonToVec3(jo["rotation"], o.rotation);
        o.prevPosition = o.position;
        o.prevSize = o.size;
        o.prevRotation = o.rotation;
        o.hasPrevTransform = true;
        std::string matStr = jo.has("material") ? jo["material"].asStr("") : "";
        if (o.type == "proc_mesh") {
            o.hasMaterialOverride = true;
            o.material = matStr.empty() ? "default" : matStr;
        } else {
            o.hasMaterialOverride = !matStr.empty();
            o.material = o.hasMaterialOverride ? matStr : "default";
        }
        o.solid = jo["solid"].asBool(true);
        o.visible = jo["visible"].asBool(true);
        if (jo.has("layerMask")) o.layerMask = uint32_t(jo["layerMask"].asInt(-1));
        if (jo.has("maxDrawDist")) o.maxDrawDist = std::max(0.0f, jo["maxDrawDist"].asFloat(0.0f));
        if (jo.has("tags") && jo["tags"].isArray()) {
            for (const auto& jt : jo["tags"].aval) {
                std::string ts = jt.asStr("");
                if (!ts.empty()) o.tags.push_back(ts);
            }
        }
        if (jo.has("components") && jo["components"].isObject()) {
            for (const auto& kv : jo["components"].oval) {
                o.components[kv.first] = kv.second.dump();
            }
        }
        if (jo.has("parentId")) {
            int pid = jo["parentId"].asInt(0);
            if (pid > 0) o.parentId = uint32_t(pid);
        } else if (jo.has("parent")) {
            if (jo["parent"].type == Json::Type::Number) {
                int pid = jo["parent"].asInt(0);
                if (pid > 0) o.parentId = uint32_t(pid);
            } else {
                o.pendingParentName = jo["parent"].asStr("");
                if (!o.pendingParentName.empty()) {
                    for (const auto& ex : objects) {
                        if (ex.name == o.pendingParentName) { o.parentId = ex.id; break; }
                    }
                }
            }
        }
        outObj = std::move(o);
        return true;
    }

    static int detailToInt(const std::string& s) {
        if (s == "white_plaster") return 1;
        if (s == "concrete")      return 2;
        if (s == "wood_oak")      return 3;
        if (s == "brushed_metal") return 4;
        if (s == "marble_white")  return 5;
        if (s == "dark_stone")    return 6;
        if (s == "glass")         return 7;
        if (s == "gold_brushed")  return 8;
        if (s == "pbr_fabric")    return 10;
        if (s == "pbr_wood")      return 11;
        if (s == "pbr_brick")     return 12;
        if (s == "pbr_metal")     return 13;
        if (s == "pbr_leather")   return 14;
        // Clean UE5-Style Prototype PBR Pack (20..25)
        if (s == "proto_light")   return 20;
        if (s == "proto_dark")    return 21;
        if (s == "proto_blue")    return 22;
        if (s == "proto_orange")  return 23;
        if (s == "proto_green")   return 24;
        if (s == "proto_yellow" || s == "proto_amber") return 25;
        return 0;
    }

    static int lightTypeToInt(const std::string& s) { return (s == "spot") ? 1 : 0; }

    void appendMaterialsFromJsonLocked(const Json& jmats) {
        if (!jmats.isArray()) return;
        for (const auto& jm : jmats.aval) {
            if (materials.size() >= MAX_MATERIALS) break;
            std::string mname = jm["name"].asStr("mat");
            bool exists = false;
            for (const auto& em : materials) { if (em.name == mname) { exists = true; break; } }
            if (exists) continue;
            MaterialDef m;
            m.name = mname;
            m.albedo = jsonToVec3(jm["albedo"], m.albedo);
            m.metallic = jm["metallic"].asFloat(0.0f);
            m.roughness = jm["roughness"].asFloat(0.75f);
            m.clearcoat = jm["clearcoat"].asFloat(0.0f);
            m.transmission = jm["transmission"].asFloat(0.0f);
            m.emissive = jsonToVec3(jm["emissive"], {0, 0, 0});
            m.emissiveIntensity = jm["emissiveIntensity"].asFloat(0.0f);
            m.detail = jm["detail"].asStr("none");
            m.albedoTexture = jm["albedoTexture"].asStr("");
            if (!m.albedoTexture.empty()) {
                m.albedoTexIndex = registerTexturePathLocked(m.albedoTexture);
            }
            materials.push_back(m);
        }
    }

    void appendLightsFromJsonLocked(const Json& jlights, const Mat4* worldXform = nullptr, const std::string& namePrefix = "") {
        if (!jlights.isArray()) return;
        for (const auto& jl : jlights.aval) {
            if (lights.size() >= MAX_LIGHTS) break;
            LightDef l;
            l.name = namePrefix + jl["name"].asStr("light");
            l.type = jl["type"].asStr("point");
            l.position = jsonToVec3(jl["position"], l.position);
            l.color = jsonToVec3(jl["color"], l.color);
            l.intensity = jl["intensity"].asFloat(10.0f);
            l.radius = jl["radius"].asFloat(18.0f);
            l.direction = normalize(jsonToVec3(jl["direction"], {0, -1, 0}));
            l.innerAngleDeg = jl["innerAngle"].asFloat(20.0f);
            l.outerAngleDeg = jl["outerAngle"].asFloat(38.0f);
            if (worldXform) {
                const Mat4& m = *worldXform;
                Vec3 p = l.position;
                l.position = Vec3(m.m[0]*p.x + m.m[4]*p.y + m.m[8]*p.z + m.m[12],
                                  m.m[1]*p.x + m.m[5]*p.y + m.m[9]*p.z + m.m[13],
                                  m.m[2]*p.x + m.m[6]*p.y + m.m[10]*p.z + m.m[14]);
                Vec3 d = l.direction;
                Vec3 wd(m.m[0]*d.x + m.m[4]*d.y + m.m[8]*d.z,
                        m.m[1]*d.x + m.m[5]*d.y + m.m[9]*d.z,
                        m.m[2]*d.x + m.m[6]*d.y + m.m[10]*d.z);
                if (length(wd) > 1e-6f) l.direction = normalize(wd);
            }
            lights.push_back(l);
        }
    }

    bool instantiatePrefabLocked(const std::string& rawPrefabPath, const Json& instJson,
                                 const std::string& baseDir, uint32_t& outRootId,
                                 std::string* errOut = nullptr, int depth = 0) {
        outRootId = 0;
        if (depth > 8) {
            if (errOut) *errOut = "Prefab nesting depth exceeded: " + rawPrefabPath;
            return false;
        }
        std::string resolved = resolveRelPath(baseDir, rawPrefabPath);
        std::ifstream f(resolved);
        if (!f.is_open()) {
            if (errOut) *errOut = "Cannot open prefab file: " + rawPrefabPath;
            return false;
        }
        std::stringstream ss; ss << f.rdbuf();
        Json pref;
        try { pref = Json::parse(ss.str()); }
        catch (const std::exception& e) {
            if (errOut) *errOut = std::string("Prefab JSON parse error: ") + e.what();
            return false;
        }
        if (objects.size() >= MAX_OBJECTS) {
            if (errOut) *errOut = "Scene exceeds MAX_OBJECTS";
            return false;
        }

        appendMaterialsFromJsonLocked(pref["materials"]);

        // Create pure transform anchor node for the prefab instance
        ObjectDef anchor;
        anchor.id = nextObjectId++;
        anchor.name = instJson["name"].asStr("prefab_" + std::to_string(anchor.id));
        anchor.type = "group";
        anchor.isGroupAnchor = true;
        anchor.prefabPath = rawPrefabPath;
        anchor.position = jsonToVec3(instJson["position"], {0, 0, 0});
        anchor.rotation = jsonToVec3(instJson["rotation"], {0, 0, 0});
        anchor.size = jsonToVec3(instJson["size"], jsonToVec3(instJson["scale"], {1, 1, 1}));
        anchor.prevPosition = anchor.position;
        anchor.prevRotation = anchor.rotation;
        anchor.prevSize = anchor.size;
        anchor.hasPrevTransform = true;
        anchor.visible = instJson["visible"].asBool(true);
        if (instJson.has("layerMask")) anchor.layerMask = uint32_t(instJson["layerMask"].asInt(-1));
        if (instJson.has("parentId")) {
            int pid = instJson["parentId"].asInt(0);
            if (pid > 0) anchor.parentId = uint32_t(pid);
        } else if (instJson.has("parent") && instJson["parent"].type == Json::Type::String) {
            anchor.pendingParentName = instJson["parent"].asStr("");
        }
        if (instJson.has("tags") && instJson["tags"].isArray()) {
            for (const auto& jt : instJson["tags"].aval) {
                std::string ts = jt.asStr("");
                if (!ts.empty()) anchor.tags.push_back(ts);
            }
        }
        if (instJson.has("components") && instJson["components"].isObject()) {
            for (const auto& kv : instJson["components"].oval) {
                anchor.components[kv.first] = kv.second.dump();
            }
        }
        uint32_t rootId = anchor.id;
        std::string prefix = anchor.name + "/";
        Mat4 anchorMat = Mat4::trs(anchor.position, anchor.rotation, anchor.size);
        objects.push_back(std::move(anchor));

        std::string prefDir = dirOfPath(resolved);
        size_t startIdx = objects.size();
        std::unordered_map<std::string, uint32_t> localNameToId;

        if (pref["objects"].isArray()) {
            for (const auto& jo : pref["objects"].aval) {
                if (objects.size() >= MAX_OBJECTS) break;
                if (jo.has("prefab") && !jo["prefab"].asStr("").empty()) {
                    uint32_t nestedId = 0;
                    std::string nerr;
                    if (instantiatePrefabLocked(jo["prefab"].asStr(""), jo, prefDir, nestedId, &nerr, depth + 1)) {
                        for (size_t k = startIdx; k < objects.size(); ++k) {
                            if (objects[k].id == nestedId) {
                                if (objects[k].parentId == 0 && objects[k].pendingParentName.empty()) {
                                    objects[k].parentId = rootId;
                                }
                                objects[k].name = prefix + objects[k].name;
                                break;
                            }
                        }
                    }
                } else {
                    ObjectDef child;
                    std::string cerr;
                    std::string savedBase = sceneBaseDir;
                    sceneBaseDir = prefDir;
                    bool ok = tryParseObjectJson(jo, child, &cerr);
                    sceneBaseDir = savedBase;
                    if (ok) {
                        std::string localName = child.name;
                        child.name = prefix + localName;
                        localNameToId[localName] = child.id;
                        if (child.parentId == 0 && child.pendingParentName.empty()) {
                            child.parentId = rootId;
                        }
                        objects.push_back(std::move(child));
                    }
                }
            }
            // Resolve internal parent names within this prefab instance
            for (size_t k = startIdx; k < objects.size(); ++k) {
                if (objects[k].parentId == 0 && !objects[k].pendingParentName.empty()) {
                    auto it = localNameToId.find(objects[k].pendingParentName);
                    objects[k].parentId = (it != localNameToId.end()) ? it->second : rootId;
                    objects[k].pendingParentName.clear();
                }
            }
        }

        appendLightsFromJsonLocked(pref["lights"], &anchorMat, prefix);
        outRootId = rootId;
        dirty = true;
        geometryDirty = true;
        resetHistory = true;
        return true;
    }

    void applySceneChunkLocked(const Json& chunk, const std::string& baseDir, int depth = 0, const std::string& chunkTag = "") {
        if (depth > 8 || !chunk.isObject()) return;
        if (chunk.has("includes") && chunk["includes"].isArray()) {
            for (const auto& inc : chunk["includes"].aval) {
                std::string rel = inc.asStr("");
                if (rel.empty()) continue;
                if (depth == 0) loadedIncludes.push_back(rel);
                std::string resolved = resolveRelPath(baseDir, rel);
                std::ifstream inf(resolved);
                if (!inf.is_open()) {
                    std::cerr << "[RaySeed] Skipping missing scene include: " << rel << "\n";
                    continue;
                }
                std::stringstream iss; iss << inf.rdbuf();
                try {
                    Json sub = Json::parse(iss.str());
                    applySceneChunkLocked(sub, dirOfPath(resolved), depth + 1, rel);
                } catch (const std::exception& e) {
                    std::cerr << "[RaySeed] Failed parsing include " << rel << ": " << e.what() << "\n";
                }
            }
        }
        if (chunk.has("camera")) {
            const auto& c = chunk["camera"];
            camera.position = jsonToVec3(c["position"], camera.position);
            camera.yaw = c["yaw"].asFloat(camera.yaw);
            camera.pitch = c["pitch"].asFloat(camera.pitch);
            camera.roll = c["roll"].asFloat(camera.roll);
            camera.fovDeg = c["fov"].asFloat(camera.fovDeg);
        }
        if (chunk.has("environment")) {
            const auto& e = chunk["environment"];
            std::string newHdri = e["hdri"].asStr(env.hdriPath);
            if (newHdri != env.hdriPath) { env.hdriPath = newHdri; hdriDirty = true; }
            env.hdriExposure = e["hdriExposure"].asFloat(env.hdriExposure);
            env.hdriYaw = e["hdriYaw"].asFloat(env.hdriYaw);
            env.sunDir = normalize(jsonToVec3(e["sunDir"], env.sunDir));
            env.sunIntensity = e["sunIntensity"].asFloat(env.sunIntensity);
            env.sunColor = jsonToVec3(e["sunColor"], env.sunColor);
            env.giStrength = e["giStrength"].asFloat(env.giStrength);
            env.reflStrength = e["reflStrength"].asFloat(env.reflStrength);
            env.sunSpecScale = e["sunSpecScale"].asFloat(env.sunSpecScale);
            env.exposure = e["exposure"].asFloat(env.exposure);
            env.bloomStrength = e["bloomStrength"].asFloat(env.bloomStrength);
            env.hazeDensity = e["hazeDensity"].asFloat(env.hazeDensity);
            env.debugMode = e["debugMode"].asInt(env.debugMode);
            env.infiniteGround = e["infiniteGround"].asBool(env.infiniteGround);
            env.groundMaterial = e["groundMaterial"].asStr(env.groundMaterial);
            if (e.has("skyMode")) {
                std::string sm = e["skyMode"].asStr("hdri");
                env.skyMode = (sm == "procedural" || sm == "nishita") ? 1 : 0;
            }
            bool hadAngles = false;
            if (e.has("sunElevation")) { env.sunElevation = e["sunElevation"].asFloat(env.sunElevation); hadAngles = true; }
            if (e.has("sunAzimuth"))   { env.sunAzimuth   = e["sunAzimuth"].asFloat(env.sunAzimuth);     hadAngles = true; }
            if (e.has("turbidity"))    { env.turbidity    = e["turbidity"].asFloat(env.turbidity); }
            if (hadAngles && !e.has("sunDir")) env.updateSunDirFromAngles();
            if (e.has("toneMapMode"))  { env.toneMapMode  = e["toneMapMode"].asInt(env.toneMapMode); colorGradingDirty = true; }
            if (e.has("lutName")) {
                std::string nl = e["lutName"].asStr("");
                if (nl != env.lutName) { env.lutName = nl; lutDirty = true; }
            }
            if (e.has("lutIntensity")) { env.lutIntensity = e["lutIntensity"].asFloat(env.lutIntensity); colorGradingDirty = true; }
        }
        if (chunk.has("addons") && chunk["addons"].isObject()) {
            for (const auto& kv : chunk["addons"].oval) {
                addonConfigs[kv.first] = kv.second.dump();
            }
        }
        appendMaterialsFromJsonLocked(chunk["materials"]);
        if (chunk["objects"].isArray()) {
            for (const auto& jo : chunk["objects"].aval) {
                if (objects.size() >= MAX_OBJECTS) break;
                size_t beforeCount = objects.size();
                if (jo.has("prefab") && !jo["prefab"].asStr("").empty()) {
                    uint32_t rootId = 0;
                    std::string perr;
                    if (!instantiatePrefabLocked(jo["prefab"].asStr(""), jo, baseDir, rootId, &perr)) {
                        std::cerr << "[RaySeed] Skipping invalid prefab: " << perr << "\n";
                    }
                } else {
                    ObjectDef o;
                    std::string oerr;
                    if (tryParseObjectJson(jo, o, &oerr)) {
                        objects.push_back(std::move(o));
                    } else {
                        std::cerr << "[RaySeed] Skipping invalid scene object: " << oerr << "\n";
                    }
                }
                if (!chunkTag.empty()) {
                    for (size_t idx = beforeCount; idx < objects.size(); ++idx) {
                        objects[idx].sourceChunkPath = chunkTag;
                    }
                }
            }
        }
        appendLightsFromJsonLocked(chunk["lights"]);
    }

    bool loadFromJson(const Json& root, std::string* errOut = nullptr) {
        std::lock_guard<std::mutex> lock(mtx);
        // Validate hard GPU buffer limits before mutating scene state
        if (root["materials"].isArray() && root["materials"].aval.size() + 1 > MAX_MATERIALS) {
            if (errOut) *errOut = "Scene exceeds MAX_MATERIALS (" + std::to_string(MAX_MATERIALS) + ", including default)";
            return false;
        }
        if (root["objects"].isArray() && root["objects"].aval.size() > MAX_OBJECTS) {
            if (errOut) *errOut = "Scene exceeds MAX_OBJECTS (" + std::to_string(MAX_OBJECTS) + ")";
            return false;
        }
        if (root["lights"].isArray() && root["lights"].aval.size() > MAX_LIGHTS) {
            if (errOut) *errOut = "Scene exceeds MAX_LIGHTS (" + std::to_string(MAX_LIGHTS) + ")";
            return false;
        }
        title = root["title"].asStr("RaySeed Scene");

        addonConfigs.clear();
        meshAssets.clear();
        meshVerts.clear();
        meshNormals.clear();
        meshUvs.clear();
        meshIndices.clear();
        meshesDirty = true;

        materials.clear();
        MaterialDef defMat; defMat.name = "default"; defMat.detail = "proto_light";
        materials.push_back(defMat);

        objects.clear();
        lights.clear();
        loadedIncludes.clear();
        uiHtmlPath.clear();
        if (root.has("ui")) {
            std::string relUi = root["ui"].asStr("");
            if (!relUi.empty()) uiHtmlPath = resolveRelPath(sceneBaseDir, relUi);
        }

        applySceneChunkLocked(root, sceneBaseDir, 0, "");

        // Resolve deferred parent names across all loaded objects & includes
        for (auto& o : objects) {
            if (o.parentId == 0 && !o.pendingParentName.empty()) {
                for (const auto& p : objects) {
                    if (p.id != o.id && p.name == o.pendingParentName) {
                        o.parentId = p.id;
                        break;
                    }
                }
            }
            o.pendingParentName.clear();
        }

        dirty = true;
        geometryDirty = true;
        resetHistory = true;
        return true;
    }

    bool loadFromFile(const std::string& path, std::string& errOut) {
        std::ifstream f(path);
        if (!f.is_open()) { errOut = "Cannot open scene file: " + path; return false; }
        std::stringstream ss; ss << f.rdbuf();
        {
            std::lock_guard<std::mutex> lock(mtx);
            sceneBaseDir = dirOfPath(path);
        }
        try { return loadFromJson(Json::parse(ss.str()), &errOut); }
        catch (const std::exception& e) { errOut = e.what(); return false; }
    }

    static void computeObjectAabb(const GpuObject& o, Vec3& outMin, Vec3& outMax, const std::vector<LoadedMeshAsset>* meshes = nullptr) {
        int pType = int(o.pos_type.w + 0.5f);
        Vec3 pos(o.pos_type.x, o.pos_type.y, o.pos_type.z);
        Vec3 sz(o.size_param.x, o.size_param.y, o.size_param.z);
        Vec3 halfExt = sz;
        if (pType == 0 || pType == 2) {
            Vec3 localHalf = (pType == 2) ? Vec3(sz.x, sz.y, sz.x) : sz;
            halfExt = localHalf;
            Vec3 rot(o.rot_matId.x, o.rot_matId.y, o.rot_matId.z);
            if (rot.x * rot.x + rot.y * rot.y + rot.z * rot.z > 1e-6f) {
                float cx = std::cos(rot.x), sx = std::sin(rot.x);
                float cy = std::cos(rot.y), sy = std::sin(rot.y);
                float cz = std::cos(rot.z), szr = std::sin(rot.z);
                float r00 = cz * cy, r01 = cz * sy * sx - szr * cx, r02 = cz * sy * cx + szr * sx;
                float r10 = szr * cy, r11 = szr * sy * sx + cz * cx, r12 = szr * sy * cx - cz * sx;
                float r20 = -sy, r21 = cy * sx, r22 = cy * cx;
                halfExt.x = std::abs(r00)*localHalf.x + std::abs(r01)*localHalf.y + std::abs(r02)*localHalf.z;
                halfExt.y = std::abs(r10)*localHalf.x + std::abs(r11)*localHalf.y + std::abs(r12)*localHalf.z;
                halfExt.z = std::abs(r20)*localHalf.x + std::abs(r21)*localHalf.y + std::abs(r22)*localHalf.z;
            }
        } else if (pType == 1) {
            halfExt = Vec3(sz.x, sz.x, sz.x);
        } else if (pType == 3 && meshes) {
            int slot = (o.size_param.w < 0.0f) ? -1 : int(o.size_param.w + 0.5f);
            if (slot >= 0 && slot < int(meshes->size())) {
                const auto& ma = (*meshes)[slot];
                Vec3 localCenter = (ma.aabbMin + ma.aabbMax) * 0.5f;
                Vec3 localHalf   = (ma.aabbMax - ma.aabbMin) * 0.5f;
                localCenter = Vec3(localCenter.x * sz.x, localCenter.y * sz.y, localCenter.z * sz.z);
                localHalf   = Vec3(localHalf.x * std::abs(sz.x), localHalf.y * std::abs(sz.y), localHalf.z * std::abs(sz.z));
                Vec3 rot(o.rot_matId.x, o.rot_matId.y, o.rot_matId.z);
                float cx = std::cos(rot.x), sx = std::sin(rot.x);
                float cy = std::cos(rot.y), sy = std::sin(rot.y);
                float cz = std::cos(rot.z), szr = std::sin(rot.z);
                float r00 = cz * cy, r01 = cz * sy * sx - szr * cx, r02 = cz * sy * cx + szr * sx;
                float r10 = szr * cy, r11 = szr * sy * sx + cz * cx, r12 = szr * sy * cx - cz * sx;
                float r20 = -sy, r21 = cy * sx, r22 = cy * cx;
                pos = pos + Vec3(r00*localCenter.x + r01*localCenter.y + r02*localCenter.z,
                                 r10*localCenter.x + r11*localCenter.y + r12*localCenter.z,
                                 r20*localCenter.x + r21*localCenter.y + r22*localCenter.z);
                halfExt.x = std::abs(r00)*localHalf.x + std::abs(r01)*localHalf.y + std::abs(r02)*localHalf.z;
                halfExt.y = std::abs(r10)*localHalf.x + std::abs(r11)*localHalf.y + std::abs(r12)*localHalf.z;
                halfExt.z = std::abs(r20)*localHalf.x + std::abs(r21)*localHalf.y + std::abs(r22)*localHalf.z;
            }
        }
        constexpr float eps = 0.002f;
        outMin = {pos.x - halfExt.x - eps, pos.y - halfExt.y - eps, pos.z - halfExt.z - eps};
        outMax = {pos.x + halfExt.x + eps, pos.y + halfExt.y + eps, pos.z + halfExt.z + eps};
    }

    static void buildLinearBvh(std::vector<GpuObject>& objs, std::vector<GpuBvhNode>& nodes, const std::vector<LoadedMeshAsset>* meshes = nullptr, std::vector<Mat4>* motions = nullptr, std::vector<uint32_t>* objIds = nullptr) {
        nodes.clear();
        int n = int(objs.size());
        if (n == 0) {
            GpuBvhNode empty{};
            empty.aabbMin_leftFirst = {0,0,0,0};
            empty.aabbMax_primCount = {0,0,0,0};
            nodes.push_back(empty);
            return;
        }
        struct PrimInfo { Vec3 bMin, bMax, centroid; GpuObject obj; Mat4 motion; uint32_t objId = 0; };
        std::vector<PrimInfo> prims(n);
        for (int i = 0; i < n; ++i) {
            prims[i].obj = objs[i];
            prims[i].motion = (motions && i < int(motions->size())) ? (*motions)[i] : Mat4{};
            prims[i].objId = (objIds && i < int(objIds->size())) ? (*objIds)[i] : 0u;
            computeObjectAabb(objs[i], prims[i].bMin, prims[i].bMax, meshes);
            prims[i].centroid = (prims[i].bMin + prims[i].bMax) * 0.5f;
        }
        nodes.reserve(n * 2);
        // Bound BVH depth to stay strictly within the 32-slot traversal stack in common.glsl
        constexpr int FORCE_MEDIAN_DEPTH = 16;
        constexpr int MAX_BVH_DEPTH = 30;
        auto build = [&](auto& self, int first, int count, int depth) -> int {
            int idx = int(nodes.size());
            nodes.emplace_back();
            Vec3 bMin(1e30f, 1e30f, 1e30f), bMax(-1e30f, -1e30f, -1e30f);
            Vec3 cMin(1e30f, 1e30f, 1e30f), cMax(-1e30f, -1e30f, -1e30f);
            for (int i = first; i < first + count; ++i) {
                bMin = {std::min(bMin.x, prims[i].bMin.x), std::min(bMin.y, prims[i].bMin.y), std::min(bMin.z, prims[i].bMin.z)};
                bMax = {std::max(bMax.x, prims[i].bMax.x), std::max(bMax.y, prims[i].bMax.y), std::max(bMax.z, prims[i].bMax.z)};
                cMin = {std::min(cMin.x, prims[i].centroid.x), std::min(cMin.y, prims[i].centroid.y), std::min(cMin.z, prims[i].centroid.z)};
                cMax = {std::max(cMax.x, prims[i].centroid.x), std::max(cMax.y, prims[i].centroid.y), std::max(cMax.z, prims[i].centroid.z)};
            }
            if (count <= 4 || depth >= MAX_BVH_DEPTH) {
                nodes[idx].aabbMin_leftFirst = Vec4(bMin, float(first));
                nodes[idx].aabbMax_primCount = Vec4(bMax, float(count));
                return idx;
            }
            auto surfArea = [](const Vec3& mn, const Vec3& mx) -> float {
                Vec3 d = mx - mn;
                return (d.x > 0.0f && d.y > 0.0f && d.z > 0.0f) ? 2.0f * (d.x * d.y + d.y * d.z + d.z * d.x) : 0.0f;
            };
            auto comp = [](const Vec3& v, int a) -> float { return a == 0 ? v.x : (a == 1 ? v.y : v.z); };
            Vec3 ext = cMax - cMin;
            int bestAxis = (ext.y > ext.x && ext.y >= ext.z) ? 1 : (ext.z > ext.x ? 2 : 0);
            float bestCost = 1e30f;
            float bestSplit = 0.0f;
            bool foundSah = false;
            constexpr int NUM_BINS = 8;
            if (depth < FORCE_MEDIAN_DEPTH) {
                for (int axis = 0; axis < 3; ++axis) {
                    float axLen = comp(ext, axis);
                    if (axLen < 1e-5f) continue;
                    struct Bin { Vec3 bMin{1e30f,1e30f,1e30f}, bMax{-1e30f,-1e30f,-1e30f}; int cnt = 0; };
                    Bin bins[NUM_BINS];
                    float c0 = comp(cMin, axis);
                    float invLen = float(NUM_BINS) / axLen;
                    for (int i = first; i < first + count; ++i) {
                        int bi = std::clamp(int((comp(prims[i].centroid, axis) - c0) * invLen), 0, NUM_BINS - 1);
                        bins[bi].cnt++;
                        bins[bi].bMin = {std::min(bins[bi].bMin.x, prims[i].bMin.x), std::min(bins[bi].bMin.y, prims[i].bMin.y), std::min(bins[bi].bMin.z, prims[i].bMin.z)};
                        bins[bi].bMax = {std::max(bins[bi].bMax.x, prims[i].bMax.x), std::max(bins[bi].bMax.y, prims[i].bMax.y), std::max(bins[bi].bMax.z, prims[i].bMax.z)};
                    }
                    float leftArea[NUM_BINS - 1], rightArea[NUM_BINS - 1];
                    int leftCnt[NUM_BINS - 1], rightCnt[NUM_BINS - 1];
                    Vec3 lMin(1e30f,1e30f,1e30f), lMax(-1e30f,-1e30f,-1e30f);
                    int lc = 0;
                    for (int b = 0; b < NUM_BINS - 1; ++b) {
                        if (bins[b].cnt > 0) {
                            lc += bins[b].cnt;
                            lMin = {std::min(lMin.x, bins[b].bMin.x), std::min(lMin.y, bins[b].bMin.y), std::min(lMin.z, bins[b].bMin.z)};
                            lMax = {std::max(lMax.x, bins[b].bMax.x), std::max(lMax.y, bins[b].bMax.y), std::max(lMax.z, bins[b].bMax.z)};
                        }
                        leftCnt[b] = lc;
                        leftArea[b] = lc > 0 ? surfArea(lMin, lMax) : 0.0f;
                    }
                    Vec3 rMin(1e30f,1e30f,1e30f), rMax(-1e30f,-1e30f,-1e30f);
                    int rc = 0;
                    for (int b = NUM_BINS - 1; b >= 1; --b) {
                        if (bins[b].cnt > 0) {
                            rc += bins[b].cnt;
                            rMin = {std::min(rMin.x, bins[b].bMin.x), std::min(rMin.y, bins[b].bMin.y), std::min(rMin.z, bins[b].bMin.z)};
                            rMax = {std::max(rMax.x, bins[b].bMax.x), std::max(rMax.y, bins[b].bMax.y), std::max(rMax.z, bins[b].bMax.z)};
                        }
                        rightCnt[b - 1] = rc;
                        rightArea[b - 1] = rc > 0 ? surfArea(rMin, rMax) : 0.0f;
                    }
                    for (int b = 0; b < NUM_BINS - 1; ++b) {
                        if (leftCnt[b] == 0 || rightCnt[b] == 0) continue;
                        float cost = leftArea[b] * float(leftCnt[b]) + rightArea[b] * float(rightCnt[b]);
                        if (cost < bestCost) {
                            bestCost = cost;
                            bestAxis = axis;
                            bestSplit = c0 + axLen * (float(b + 1) / float(NUM_BINS));
                            foundSah = true;
                        }
                    }
                }
            }
            int mid = first + count / 2;
            bool validSplit = false;
            if (foundSah) {
                auto it = std::partition(prims.begin() + first, prims.begin() + first + count,
                    [&](const PrimInfo& p) { return comp(p.centroid, bestAxis) < bestSplit; });
                int partMid = int(it - prims.begin());
                if (partMid > first && partMid < first + count) {
                    mid = partMid;
                    validSplit = true;
                }
            }
            if (!validSplit) {
                mid = first + count / 2;
                std::nth_element(prims.begin() + first, prims.begin() + mid, prims.begin() + first + count,
                    [&](const PrimInfo& a, const PrimInfo& b) { return comp(a.centroid, bestAxis) < comp(b.centroid, bestAxis); });
            }
            self(self, first, mid - first, depth + 1);
            int rightIdx = self(self, mid, first + count - mid, depth + 1);
            nodes[idx].aabbMin_leftFirst = Vec4(bMin, float(rightIdx));
            nodes[idx].aabbMax_primCount = Vec4(bMax, 0.0f);
            return idx;
        };
        build(build, 0, n, 0);
        for (int i = 0; i < n; ++i) {
            objs[i] = prims[i].obj;
            if (motions && i < int(motions->size())) (*motions)[i] = prims[i].motion;
            if (objIds && i < int(objIds->size())) (*objIds)[i] = prims[i].objId;
        }
    }

    void packGpuLights(std::vector<GpuLight>& outLights) const {
        std::lock_guard<std::mutex> lock(mtx);
        outLights.clear();
        for (const auto& l : lights) {
            GpuLight gl{};
            gl.pos_radius = Vec4(l.position, l.radius);
            gl.color_intensity = Vec4(l.color, l.intensity);
            gl.dir_type = Vec4(normalize(l.direction), float(lightTypeToInt(l.type)));
            gl.extra = {std::cos(l.innerAngleDeg * 0.01745329f), std::cos(l.outerAngleDeg * 0.01745329f), 0.0f, 0.0f};
            outLights.push_back(gl);
        }
    }

    const ObjectDef* findObjectByIdLocked(uint32_t id) const {
        if (id == 0) return nullptr;
        for (const auto& o : objects) {
            if (o.id == id) return &o;
        }
        return nullptr;
    }

    bool isObjectEffectivelyVisibleLocked(const ObjectDef& o) const {
        if (!o.visible) return false;
        uint32_t pid = o.parentId;
        for (int depth = 0; depth < 16 && pid != 0; ++depth) {
            const ObjectDef* parent = findObjectByIdLocked(pid);
            if (!parent) break;
            if (!parent->visible) return false;
            if (parent->id == o.id) break;
            pid = parent->parentId;
        }
        return true;
    }

    void computeWorldTransformLocked(const ObjectDef& o, Vec3& outPos, Vec3& outRot, Vec3& outSize) const {
        outPos = o.position;
        outRot = o.rotation;
        outSize = o.size;
        uint32_t pid = o.parentId;
        for (int depth = 0; depth < 16 && pid != 0; ++depth) {
            const ObjectDef* p = findObjectByIdLocked(pid);
            if (!p || p->id == o.id) break;
            Vec3 pSc = p->size;
            int pType = primTypeToInt(p->type);
            if (p->isGroupAnchor) pSc = p->size;
            else if (pType == 1) pSc = {p->size.x, p->size.x, p->size.x};
            else if (pType == 2) pSc = {p->size.x, p->size.y, p->size.x};
            else if (pType == 0) pSc = {1.0f, 1.0f, 1.0f}; // box size is half-extents, not child scale
            Mat4 pm = Mat4::trs(p->position, p->rotation, pSc);
            Vec3 np(
                pm.m[0] * outPos.x + pm.m[4] * outPos.y + pm.m[8]  * outPos.z + pm.m[12],
                pm.m[1] * outPos.x + pm.m[5] * outPos.y + pm.m[9]  * outPos.z + pm.m[13],
                pm.m[2] * outPos.x + pm.m[6] * outPos.y + pm.m[10] * outPos.z + pm.m[14]
            );
            outPos = np;
            outRot = {outRot.x + p->rotation.x, outRot.y + p->rotation.y, outRot.z + p->rotation.z};
            outSize = {outSize.x * pSc.x, outSize.y * pSc.y, outSize.z * pSc.z};
            pid = p->parentId;
        }
    }

    bool raycast(const Vec3& origin, const Vec3& dirIn, float maxDist, uint32_t layerMask, RaycastHit& outHit) const {
        float dirLen = length(dirIn);
        if (dirLen < 1e-6f || maxDist <= 0.0f) return false;
        Vec3 dir = dirIn / dirLen;
        std::lock_guard<std::mutex> lock(mtx);
        bool hitAny = false;
        float bestT = maxDist;
        uint32_t bestId = 0;
        Vec3 bestNrm{0, 1, 0};

        auto xformPt = [](const Mat4& m, const Vec3& v) -> Vec3 {
            return Vec3(
                m.m[0] * v.x + m.m[4] * v.y + m.m[8]  * v.z + m.m[12],
                m.m[1] * v.x + m.m[5] * v.y + m.m[9]  * v.z + m.m[13],
                m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z + m.m[14]
            );
        };
        auto xformDir = [](const Mat4& m, const Vec3& v) -> Vec3 {
            return Vec3(
                m.m[0] * v.x + m.m[4] * v.y + m.m[8]  * v.z,
                m.m[1] * v.x + m.m[5] * v.y + m.m[9]  * v.z,
                m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z
            );
        };

        for (const auto& o : objects) {
            if (o.isGroupAnchor || !isObjectEffectivelyVisibleLocked(o)) continue;
            if ((o.layerMask & layerMask) == 0u) continue;
            int pType = primTypeToInt(o.type);
            Vec3 wPos, wRot, wSize;
            computeWorldTransformLocked(o, wPos, wRot, wSize);
            Vec3 sc = wSize;
            if (pType == 1) sc = {wSize.x, wSize.x, wSize.x};
            else if (pType == 2) sc = {wSize.x, wSize.y, wSize.x};
            else if (pType == 0) sc = {std::max(wSize.x, 1e-4f), std::max(wSize.y, 1e-4f), std::max(wSize.z, 1e-4f)};

            Mat4 model = Mat4::trs(wPos, wRot, sc);
            Mat4 invM = Mat4::inverse(model);
            Vec3 lo = xformPt(invM, origin);
            Vec3 ld = xformDir(invM, dir);

            float localT = -1.0f;
            Vec3 localN{0, 1, 0};

            if (pType == 1) {
                // Unit sphere in local space
                float a = dot(ld, ld);
                float b = dot(lo, ld);
                float c = dot(lo, lo) - 1.0f;
                float disc = b * b - a * c;
                if (disc >= 0.0f && a > 1e-12f) {
                    float s = std::sqrt(disc);
                    float t0 = (-b - s) / a;
                    float t1 = (-b + s) / a;
                    float t = (t0 > 1e-4f) ? t0 : ((t1 > 1e-4f) ? t1 : -1.0f);
                    if (t > 1e-4f && t < bestT) {
                        localT = t;
                        localN = normalize(lo + ld * t);
                    }
                }
            } else if (pType == 3 && o.meshSlot >= 0 && o.meshSlot < int(meshAssets.size())) {
                // Fast local AABB test then Möller-Trumbore over triangles
                const auto& ma = meshAssets[o.meshSlot];
                float tmin = 1e-4f, tmax = bestT;
                bool aabbOk = true;
                for (int ax = 0; ax < 3; ++ax) {
                    float oAx = (ax == 0) ? lo.x : (ax == 1 ? lo.y : lo.z);
                    float dAx = (ax == 0) ? ld.x : (ax == 1 ? ld.y : ld.z);
                    float mn  = (ax == 0) ? ma.aabbMin.x : (ax == 1 ? ma.aabbMin.y : ma.aabbMin.z);
                    float mx  = (ax == 0) ? ma.aabbMax.x : (ax == 1 ? ma.aabbMax.y : ma.aabbMax.z);
                    if (std::fabs(dAx) < 1e-8f) {
                        if (oAx < mn || oAx > mx) { aabbOk = false; break; }
                    } else {
                        float invD = 1.0f / dAx;
                        float t1 = (mn - oAx) * invD;
                        float t2 = (mx - oAx) * invD;
                        if (t1 > t2) std::swap(t1, t2);
                        tmin = std::max(tmin, t1);
                        tmax = std::min(tmax, t2);
                        if (tmin > tmax) { aabbOk = false; break; }
                    }
                }
                if (aabbOk) {
                    uint32_t startTri = ma.triOffset;
                    uint32_t endTri = ma.triOffset + ma.triCount;
                    for (uint32_t ti = startTri; ti < endTri; ++ti) {
                        size_t base = size_t(ti) * 3;
                        if (base + 2 >= meshIndices.size()) break;
                        uint32_t i0 = meshIndices[base], i1 = meshIndices[base + 1], i2 = meshIndices[base + 2];
                        Vec3 v0(meshVerts[i0].x, meshVerts[i0].y, meshVerts[i0].z);
                        Vec3 v1(meshVerts[i1].x, meshVerts[i1].y, meshVerts[i1].z);
                        Vec3 v2(meshVerts[i2].x, meshVerts[i2].y, meshVerts[i2].z);
                        Vec3 e1 = v1 - v0, e2 = v2 - v0;
                        Vec3 h = cross(ld, e2);
                        float a = dot(e1, h);
                        if (std::fabs(a) < 1e-7f) continue;
                        float f = 1.0f / a;
                        Vec3 s = lo - v0;
                        float u = f * dot(s, h);
                        if (u < 0.0f || u > 1.0f) continue;
                        Vec3 q = cross(s, e1);
                        float v = f * dot(ld, q);
                        if (v < 0.0f || u + v > 1.0f) continue;
                        float t = f * dot(e2, q);
                        if (t > 1e-4f && t < bestT && (localT < 0.0f || t < localT)) {
                            localT = t;
                            Vec3 fn = normalize(cross(e1, e2));
                            if (dot(fn, ld) > 0.0f) fn = fn * -1.0f;
                            localN = fn;
                        }
                    }
                }
            } else {
                // Unit box [-1, 1]^3 in local space (covers box and cylinder bounding volume)
                float tmin = 1e-4f, tmax = bestT;
                int hitAxis = -1;
                float hitSign = 1.0f;
                bool ok = true;
                for (int ax = 0; ax < 3; ++ax) {
                    float oAx = (ax == 0) ? lo.x : (ax == 1 ? lo.y : lo.z);
                    float dAx = (ax == 0) ? ld.x : (ax == 1 ? ld.y : ld.z);
                    if (std::fabs(dAx) < 1e-8f) {
                        if (oAx < -1.0f || oAx > 1.0f) { ok = false; break; }
                    } else {
                        float invD = 1.0f / dAx;
                        float t1 = (-1.0f - oAx) * invD;
                        float t2 = ( 1.0f - oAx) * invD;
                        float sgn = -1.0f;
                        if (t1 > t2) { std::swap(t1, t2); sgn = 1.0f; }
                        if (t1 > tmin) { tmin = t1; hitAxis = ax; hitSign = sgn; }
                        tmax = std::min(tmax, t2);
                        if (tmin > tmax) { ok = false; break; }
                    }
                }
                if (ok && hitAxis >= 0 && tmin < bestT) {
                    localT = tmin;
                    localN = Vec3(hitAxis == 0 ? hitSign : 0.0f,
                                  hitAxis == 1 ? hitSign : 0.0f,
                                  hitAxis == 2 ? hitSign : 0.0f);
                }
            }

            if (localT > 1e-4f && localT < bestT) {
                bestT = localT;
                bestId = o.id;
                // Transform normal via inverse-transpose (transpose of upper-left 3x3 of invM)
                Vec3 wn(
                    invM.m[0] * localN.x + invM.m[1] * localN.y + invM.m[2]  * localN.z,
                    invM.m[4] * localN.x + invM.m[5] * localN.y + invM.m[6]  * localN.z,
                    invM.m[8] * localN.x + invM.m[9] * localN.y + invM.m[10] * localN.z
                );
                bestNrm = (length(wn) > 1e-6f) ? normalize(wn) : Vec3(0, 1, 0);
                hitAny = true;
            }
        }

        if (!hitAny) return false;
        outHit.objectId = bestId;
        outHit.distance = bestT;
        outHit.position = origin + dir * bestT;
        outHit.normal = bestNrm;
        return true;
    }

    Json toJson(bool includeChunkObjects = false) const {
        std::lock_guard<std::mutex> lock(mtx);
        Json root = Json::object();
        root["title"] = Json(title);
        if (!loadedIncludes.empty() && !includeChunkObjects) {
            Json jinc = Json::array();
            for (const auto& inc : loadedIncludes) jinc.push(Json(inc));
            root["includes"] = jinc;
        }

        Json jc = Json::object();
        jc["position"] = vec3ToJson(camera.position);
        jc["yaw"] = Json(camera.yaw);
        jc["pitch"] = Json(camera.pitch);
        jc["roll"] = Json(camera.roll);
        jc["fov"] = Json(camera.fovDeg);
        root["camera"] = jc;

        Json je = Json::object();
        je["hdri"] = Json(env.hdriPath);
        je["hdriExposure"] = Json(env.hdriExposure);
        je["hdriYaw"] = Json(env.hdriYaw);
        je["skyMode"] = Json(env.skyMode == 1 ? "procedural" : "hdri");
        je["sunElevation"] = Json(env.sunElevation);
        je["sunAzimuth"] = Json(env.sunAzimuth);
        je["turbidity"] = Json(env.turbidity);
        je["sunDir"] = vec3ToJson(env.sunDir);
        je["sunIntensity"] = Json(env.sunIntensity);
        je["sunColor"] = vec3ToJson(env.sunColor);
        je["giStrength"] = Json(env.giStrength);
        je["reflStrength"] = Json(env.reflStrength);
        je["sunSpecScale"] = Json(env.sunSpecScale);
        je["exposure"] = Json(env.exposure);
        je["bloomStrength"] = Json(env.bloomStrength);
        je["hazeDensity"] = Json(env.hazeDensity);
        je["toneMapMode"] = Json(env.toneMapMode);
        if (!env.lutName.empty()) je["lutName"] = Json(env.lutName);
        je["lutIntensity"] = Json(env.lutIntensity);
        je["infiniteGround"] = Json(env.infiniteGround);
        je["groundMaterial"] = Json(env.groundMaterial);
        root["environment"] = je;

        Json jmats = Json::array();
        for (size_t i = 0; i < materials.size(); ++i) {
            const auto& m = materials[i];
            if (i == 0 && m.name == "default") continue;
            if (m.name.rfind("gltf_", 0) == 0) continue;
            Json jm = Json::object();
            jm["name"] = Json(m.name);
            jm["albedo"] = vec3ToJson(m.albedo);
            jm["metallic"] = Json(m.metallic);
            jm["roughness"] = Json(m.roughness);
            if (m.clearcoat > 0.0f) jm["clearcoat"] = Json(m.clearcoat);
            if (m.transmission > 0.0f) jm["transmission"] = Json(m.transmission);
            if (m.emissiveIntensity > 0.0f) {
                jm["emissive"] = vec3ToJson(m.emissive);
                jm["emissiveIntensity"] = Json(m.emissiveIntensity);
            }
            if (m.detail != "none") jm["detail"] = Json(m.detail);
            if (!m.albedoTexture.empty()) jm["albedoTexture"] = Json(m.albedoTexture);
            jmats.push(jm);
        }
        root["materials"] = jmats;

        Json jobjs = Json::array();
        for (const auto& o : objects) {
            if (!includeChunkObjects && !o.sourceChunkPath.empty()) continue;
            // If this object belongs to a prefab anchor, skip emitting its expanded children separately
            if (o.parentId != 0) {
                const ObjectDef* p = findObjectByIdLocked(o.parentId);
                if (p && !p->prefabPath.empty()) continue;
            }
            Json jo = Json::object();
            jo["name"] = Json(o.name);
            if (!o.prefabPath.empty()) {
                jo["prefab"] = Json(o.prefabPath);
            } else {
                jo["type"] = Json(o.type);
                if (!o.meshPath.empty()) jo["mesh"] = Json(o.meshPath);
                if (!o.procSpecJson.empty()) {
                    try { jo["ops"] = Json::parse(o.procSpecJson); } catch (...) {}
                }
            }
            jo["position"] = vec3ToJson(o.position);
            jo["size"] = vec3ToJson(o.size);
            jo["rotation"] = vec3ToJson(o.rotation);
            if (o.hasMaterialOverride) jo["material"] = Json(o.material);
            if (!o.solid) jo["solid"] = Json(false);
            if (!o.visible) jo["visible"] = Json(false);
            if (o.layerMask != 0xFFFFFFFFu) jo["layerMask"] = Json(int(o.layerMask));
            if (o.maxDrawDist > 0.0f) jo["maxDrawDist"] = Json(o.maxDrawDist);
            if (o.parentId != 0) {
                if (const ObjectDef* p = findObjectByIdLocked(o.parentId)) {
                    jo["parent"] = Json(p->name);
                }
            }
            if (!o.tags.empty()) {
                Json jt = Json::array();
                for (const auto& t : o.tags) jt.push(Json(t));
                jo["tags"] = jt;
            }
            if (!o.components.empty()) {
                Json jc = Json::object();
                for (const auto& kv : o.components) {
                    try { jc[kv.first] = Json::parse(kv.second); }
                    catch (...) { jc[kv.first] = Json(kv.second); }
                }
                jo["components"] = jc;
            }
            jobjs.push(jo);
        }
        root["objects"] = jobjs;

        Json jlights = Json::array();
        for (const auto& l : lights) {
            Json jl = Json::object();
            jl["name"] = Json(l.name);
            jl["type"] = Json(l.type);
            jl["position"] = vec3ToJson(l.position);
            jl["color"] = vec3ToJson(l.color);
            jl["intensity"] = Json(l.intensity);
            jl["radius"] = Json(l.radius);
            if (l.type == "spot") {
                jl["direction"] = vec3ToJson(l.direction);
                jl["innerAngle"] = Json(l.innerAngleDeg);
                jl["outerAngle"] = Json(l.outerAngleDeg);
            }
            jlights.push(jl);
        }
        root["lights"] = jlights;

        if (!addonConfigs.empty()) {
            Json ja = Json::object();
            for (const auto& kv : addonConfigs) {
                try { ja[kv.first] = Json::parse(kv.second); }
                catch (...) { ja[kv.first] = Json::object(); }
            }
            root["addons"] = ja;
        }
        return root;
    }

    bool saveToFile(const std::string& path, std::string* errOut = nullptr) const {
        if (path.empty()) {
            if (errOut) *errOut = "Empty scene output path";
            return false;
        }
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) {
            if (errOut) *errOut = "Cannot open file for writing: " + path;
            return false;
        }
        f << toJson().dump() << "\n";
        if (!f.good()) {
            if (errOut) *errOut = "Write failed: " + path;
            return false;
        }
        return true;
    }

    void packGpuBuffers(std::vector<GpuObject>& outObjs,
                        std::vector<GpuMaterial>& outMats,
                        std::vector<GpuLight>& outLights,
                        std::vector<GpuBvhNode>& outBvh,
                        CameraDef& outCam,
                        EnvironmentDef& outEnv,
                        std::vector<Mat4>* outMotions = nullptr) {
        std::lock_guard<std::mutex> lock(mtx);
        outCam = camera;
        outEnv = env;
        outMats.clear();
        outObjs.clear();
        outLights.clear();
        if (outMotions) outMotions->clear();

        // Clamp counts strictly BEFORE buildLinearBvh() so BVH leaves never reference truncated objects/materials
        size_t matCount = std::min(materials.size(), MAX_MATERIALS);
        for (size_t i = 0; i < matCount; ++i) {
            const auto& m = materials[i];
            GpuMaterial gm{};
            gm.albedo_metallic = Vec4(m.albedo, m.metallic);
            gm.emissive_strength = Vec4(m.emissive, m.emissiveIntensity);
            int packedDetailTex = detailToInt(m.detail) + ((m.albedoTexIndex + 1) << 8);
            gm.pbr_params = {m.roughness, m.clearcoat, m.transmission, float(packedDetailTex)};
            outMats.push_back(gm);
        }
        auto findMatIdx = [&](const std::string& name) -> int {
            for (size_t i = 0; i < matCount; ++i)
                if (materials[i].name == name) return int(i);
            return 0;
        };
        bvhObjectOrder.clear();
        bvhObjectOrder.reserve(std::min(objects.size(), MAX_OBJECTS));
        bool anyMoved = false;
        for (size_t i = 0; i < objects.size() && outObjs.size() < MAX_OBJECTS; ++i) {
            auto& o = objects[i];
            if (o.isGroupAnchor || !isObjectEffectivelyVisibleLocked(o)) continue;
            Vec3 wPos, wRot, wSize;
            computeWorldTransformLocked(o, wPos, wRot, wSize);
            if (o.maxDrawDist > 0.0f && length(wPos - camera.position) > o.maxDrawDist) continue;
            int pType = primTypeToInt(o.type);
            GpuObject go{};
            go.pos_type = Vec4(wPos, float(pType));
            go.size_param = Vec4(wSize, (pType == 3) ? float(o.meshSlot) : 0.0f);
            float encodedMatId = (pType == 3 && !o.hasMaterialOverride) ? -1.0f : float(findMatIdx(o.material));
            go.rot_matId = Vec4(wRot, encodedMatId);
            if (pType == 3 && o.meshSlot >= 0 && o.meshSlot < int(meshAssets.size())) {
                const auto& ma = meshAssets[o.meshSlot];
                go.anim_flags = {float(ma.triOffset), float(ma.triCount), float(ma.vertOffset), o.solid ? 1.0f : 0.0f};
            } else {
                go.anim_flags = {0.0f, 0.0f, 0.0f, o.solid ? 1.0f : 0.0f};
            }
            outObjs.push_back(go);
            bvhObjectOrder.push_back(o.id);
            if (outMotions) {
                Mat4 motion{};
                Vec3 prevP = o.hasPrevWorldTransform ? o.prevWorldPos : (o.hasPrevTransform && o.parentId == 0 ? o.prevPosition : wPos);
                Vec3 prevR = o.hasPrevWorldTransform ? o.prevWorldRot : (o.hasPrevTransform && o.parentId == 0 ? o.prevRotation : wRot);
                Vec3 prevS = o.hasPrevWorldTransform ? o.prevWorldSize : (o.hasPrevTransform && o.parentId == 0 ? o.prevSize : wSize);
                if (wPos.x != prevP.x || wPos.y != prevP.y || wPos.z != prevP.z ||
                    wRot.x != prevR.x || wRot.y != prevR.y || wRot.z != prevR.z ||
                    wSize.x != prevS.x || wSize.y != prevS.y || wSize.z != prevS.z) {
                    Vec3 curSc = wSize, prevSc = prevS;
                    if (pType == 1) { curSc = {wSize.x, wSize.x, wSize.x}; prevSc = {prevS.x, prevS.x, prevS.x}; }
                    else if (pType == 2) { curSc = {wSize.x, wSize.y, wSize.x}; prevSc = {prevS.x, prevS.y, prevS.x}; }
                    Mat4 currM = Mat4::trs(wPos, wRot, curSc);
                    Mat4 prevM = Mat4::trs(prevP, prevR, prevSc);
                    motion = Mat4::mul(prevM, Mat4::inverse(currM));
                    anyMoved = true;
                }
                o.prevPosition = o.position;
                o.prevRotation = o.rotation;
                o.prevSize = o.size;
                o.hasPrevTransform = true;
                o.prevWorldPos = wPos;
                o.prevWorldRot = wRot;
                o.prevWorldSize = wSize;
                o.hasPrevWorldTransform = true;
                outMotions->push_back(motion);
            }
        }
        if (outMotions) hasActiveMotion = anyMoved;
        size_t lightCount = std::min(lights.size(), MAX_LIGHTS);
        for (size_t i = 0; i < lightCount; ++i) {
            const auto& l = lights[i];
            GpuLight gl{};
            gl.pos_radius = Vec4(l.position, l.radius);
            gl.color_intensity = Vec4(l.color, l.intensity);
            gl.dir_type = Vec4(normalize(l.direction), float(lightTypeToInt(l.type)));
            gl.extra = {std::cos(l.innerAngleDeg * 0.01745329f), std::cos(l.outerAngleDeg * 0.01745329f), 0.0f, 0.0f};
            outLights.push_back(gl);
        }
        buildLinearBvh(outObjs, outBvh, &meshAssets, outMotions, &bvhObjectOrder);
    }

    // Lightweight motion-vector-only refresh (resets prevFromCurr to identity after an object stops moving
    // without rebuilding the Linear BVH or TLAS).
    bool packObjMotionsOnly(std::vector<Mat4>& outMotions) {
        std::lock_guard<std::mutex> lock(mtx);
        if (!hasActiveMotion || bvhObjectOrder.empty()) return false;
        std::unordered_map<uint32_t, ObjectDef*> byId;
        byId.reserve(objects.size());
        for (auto& o : objects) byId[o.id] = &o;
        outMotions.clear();
        outMotions.reserve(bvhObjectOrder.size());
        bool anyMoved = false;
        for (uint32_t id : bvhObjectOrder) {
            Mat4 motion{};
            auto it = byId.find(id);
            if (it != byId.end()) {
                auto& o = *it->second;
                Vec3 wPos, wRot, wSize;
                computeWorldTransformLocked(o, wPos, wRot, wSize);
                int pType = primTypeToInt(o.type);
                Vec3 prevP = o.hasPrevWorldTransform ? o.prevWorldPos : o.prevPosition;
                Vec3 prevR = o.hasPrevWorldTransform ? o.prevWorldRot : o.prevRotation;
                Vec3 prevS = o.hasPrevWorldTransform ? o.prevWorldSize : o.prevSize;
                if (wPos.x != prevP.x || wPos.y != prevP.y || wPos.z != prevP.z ||
                    wRot.x != prevR.x || wRot.y != prevR.y || wRot.z != prevR.z ||
                    wSize.x != prevS.x || wSize.y != prevS.y || wSize.z != prevS.z) {
                    Vec3 curSc = wSize, prevSc = prevS;
                    if (pType == 1) { curSc = {wSize.x, wSize.x, wSize.x}; prevSc = {prevS.x, prevS.x, prevS.x}; }
                    else if (pType == 2) { curSc = {wSize.x, wSize.y, wSize.x}; prevSc = {prevS.x, prevS.y, prevS.x}; }
                    Mat4 currM = Mat4::trs(wPos, wRot, curSc);
                    Mat4 prevM = Mat4::trs(prevP, prevR, prevSc);
                    motion = Mat4::mul(prevM, Mat4::inverse(currM));
                    anyMoved = true;
                }
                o.prevPosition = o.position;
                o.prevRotation = o.rotation;
                o.prevSize = o.size;
                o.hasPrevTransform = true;
                o.prevWorldPos = wPos;
                o.prevWorldRot = wRot;
                o.prevWorldSize = wSize;
                o.hasPrevWorldTransform = true;
            }
            outMotions.push_back(motion);
        }
        hasActiveMotion = anyMoved;
        return true;
    }
};

} // namespace aether
