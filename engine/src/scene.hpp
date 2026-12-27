#pragma once
#include "json_lite.hpp"
#include "math_types.hpp"
#include "gltf_loader.hpp"
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace aether {

inline constexpr size_t MAX_OBJECTS   = 256;
inline constexpr size_t MAX_MATERIALS = 128;
inline constexpr size_t MAX_LIGHTS    = 64;
inline constexpr size_t MAX_BVH_NODES = 512;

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
    };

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
    mutable std::mutex mtx;

    static int primTypeToInt(const std::string& s) {
        if (s == "sphere") return 1;
        if (s == "cylinder") return 2;
        if (s == "mesh") return 3;
        return 0;
    }

    int ensureMeshLoaded(const std::string& path) {
        if (path.empty()) return -1;
        for (size_t i = 0; i < meshAssets.size(); ++i) {
            if (meshAssets[i].path == path) return int(i);
        }
        if (meshAssets.size() >= 32) return -1;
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
        if (!o.meshPath.empty() || o.type == "mesh") {
            if (o.meshPath.empty()) {
                if (errOut) *errOut = "mesh object requires non-empty 'mesh' path";
                return false;
            }
            int slot = ensureMeshLoaded(o.meshPath);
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
        o.size = jsonToVec3(jo["size"], o.type == "mesh" ? Vec3(1, 1, 1) : o.size);
        o.rotation = jsonToVec3(jo["rotation"], o.rotation);
        o.prevPosition = o.position;
        o.prevSize = o.size;
        o.prevRotation = o.rotation;
        o.hasPrevTransform = true;
        std::string matStr = jo.has("material") ? jo["material"].asStr("") : "";
        o.hasMaterialOverride = !matStr.empty();
        o.material = o.hasMaterialOverride ? matStr : "default";
        o.solid = jo["solid"].asBool(true);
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
        if (s == "glass" || s == "pool_tile") return 7;
        if (s == "water")         return 9;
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

        if (root.has("camera")) {
            const auto& c = root["camera"];
            camera.position = jsonToVec3(c["position"], camera.position);
            camera.yaw = c["yaw"].asFloat(camera.yaw);
            camera.pitch = c["pitch"].asFloat(camera.pitch);
            camera.roll = c["roll"].asFloat(0.0f);
            camera.fovDeg = c["fov"].asFloat(70.0f);
        }
        if (root.has("environment")) {
            const auto& e = root["environment"];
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
            env.infiniteGround = e["infiniteGround"].asBool(false);
            env.groundMaterial = e["groundMaterial"].asStr("proto_light");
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
        addonConfigs.clear();
        if (root.has("addons") && root["addons"].isObject()) {
            for (const auto& kv : root["addons"].oval) {
                addonConfigs[kv.first] = kv.second.dump();
            }
        }
        meshAssets.clear();
        meshVerts.clear();
        meshNormals.clear();
        meshUvs.clear();
        meshIndices.clear();
        meshesDirty = true;

        materials.clear();
        MaterialDef defMat; defMat.name = "default"; defMat.detail = "proto_light";
        materials.push_back(defMat);
        if (root["materials"].isArray()) {
            for (const auto& jm : root["materials"].aval) {
                MaterialDef m;
                m.name = jm["name"].asStr("mat");
                m.albedo = jsonToVec3(jm["albedo"], m.albedo);
                m.metallic = jm["metallic"].asFloat(0.0f);
                m.roughness = jm["roughness"].asFloat(0.75f);
                m.clearcoat = jm["clearcoat"].asFloat(0.0f);
                m.transmission = jm["transmission"].asFloat(0.0f);
                m.emissive = jsonToVec3(jm["emissive"], {0, 0, 0});
                m.emissiveIntensity = jm["emissiveIntensity"].asFloat(0.0f);
                m.detail = jm["detail"].asStr("none");
                materials.push_back(m);
            }
        }

        objects.clear();
        if (root["objects"].isArray()) {
            for (const auto& jo : root["objects"].aval) {
                ObjectDef o;
                std::string oerr;
                if (tryParseObjectJson(jo, o, &oerr)) {
                    objects.push_back(std::move(o));
                } else {
                    std::cerr << "[RaySeed] Skipping invalid scene object: " << oerr << "\n";
                }
            }
        }

        lights.clear();
        if (root["lights"].isArray()) {
            for (const auto& jl : root["lights"].aval) {
                LightDef l;
                l.name = jl["name"].asStr("light");
                l.type = jl["type"].asStr("point");
                l.position = jsonToVec3(jl["position"], l.position);
                l.color = jsonToVec3(jl["color"], l.color);
                l.intensity = jl["intensity"].asFloat(10.0f);
                l.radius = jl["radius"].asFloat(18.0f);
                l.direction = normalize(jsonToVec3(jl["direction"], {0, -1, 0}));
                l.innerAngleDeg = jl["innerAngle"].asFloat(20.0f);
                l.outerAngleDeg = jl["outerAngle"].asFloat(38.0f);
                lights.push_back(l);
            }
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
            gm.pbr_params = {m.roughness, m.clearcoat, m.transmission, float(detailToInt(m.detail))};
            outMats.push_back(gm);
        }
        auto findMatIdx = [&](const std::string& name) -> int {
            for (size_t i = 0; i < matCount; ++i)
                if (materials[i].name == name) return int(i);
            return 0;
        };
        size_t objCount = std::min(objects.size(), MAX_OBJECTS);
        bvhObjectOrder.clear();
        bvhObjectOrder.reserve(objCount);
        bool anyMoved = false;
        for (size_t i = 0; i < objCount; ++i) {
            auto& o = objects[i];
            int pType = primTypeToInt(o.type);
            GpuObject go{};
            go.pos_type = Vec4(o.position, float(pType));
            go.size_param = Vec4(o.size, (pType == 3) ? float(o.meshSlot) : 0.0f);
            float encodedMatId = (pType == 3 && !o.hasMaterialOverride) ? -1.0f : float(findMatIdx(o.material));
            go.rot_matId = Vec4(o.rotation, encodedMatId);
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
                if (o.hasPrevTransform &&
                    (o.position.x != o.prevPosition.x || o.position.y != o.prevPosition.y || o.position.z != o.prevPosition.z ||
                     o.rotation.x != o.prevRotation.x || o.rotation.y != o.prevRotation.y || o.rotation.z != o.prevRotation.z ||
                     o.size.x     != o.prevSize.x     || o.size.y     != o.prevSize.y     || o.size.z     != o.prevSize.z)) {
                    Vec3 curSc = o.size, prevSc = o.prevSize;
                    if (pType == 1) { curSc = {o.size.x, o.size.x, o.size.x}; prevSc = {o.prevSize.x, o.prevSize.x, o.prevSize.x}; }
                    else if (pType == 2) { curSc = {o.size.x, o.size.y, o.size.x}; prevSc = {o.prevSize.x, o.prevSize.y, o.prevSize.x}; }
                    Mat4 currM = Mat4::trs(o.position, o.rotation, curSc);
                    Mat4 prevM = Mat4::trs(o.prevPosition, o.prevRotation, prevSc);
                    motion = Mat4::mul(prevM, Mat4::inverse(currM));
                    anyMoved = true;
                }
                o.prevPosition = o.position;
                o.prevRotation = o.rotation;
                o.prevSize = o.size;
                o.hasPrevTransform = true;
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
                int pType = primTypeToInt(o.type);
                if (o.hasPrevTransform &&
                    (o.position.x != o.prevPosition.x || o.position.y != o.prevPosition.y || o.position.z != o.prevPosition.z ||
                     o.rotation.x != o.prevRotation.x || o.rotation.y != o.prevRotation.y || o.rotation.z != o.prevRotation.z ||
                     o.size.x     != o.prevSize.x     || o.size.y     != o.prevSize.y     || o.size.z     != o.prevSize.z)) {
                    Vec3 curSc = o.size, prevSc = o.prevSize;
                    if (pType == 1) { curSc = {o.size.x, o.size.x, o.size.x}; prevSc = {o.prevSize.x, o.prevSize.x, o.prevSize.x}; }
                    else if (pType == 2) { curSc = {o.size.x, o.size.y, o.size.x}; prevSc = {o.prevSize.x, o.prevSize.y, o.prevSize.x}; }
                    Mat4 currM = Mat4::trs(o.position, o.rotation, curSc);
                    Mat4 prevM = Mat4::trs(o.prevPosition, o.prevRotation, prevSc);
                    motion = Mat4::mul(prevM, Mat4::inverse(currM));
                    anyMoved = true;
                }
                o.prevPosition = o.position;
                o.prevRotation = o.rotation;
                o.prevSize = o.size;
                o.hasPrevTransform = true;
            }
            outMotions.push_back(motion);
        }
        hasActiveMotion = anyMoved;
        return true;
    }
};

} // namespace aether
