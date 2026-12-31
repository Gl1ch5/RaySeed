#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
cd "$ROOT_DIR"

export RAYSEED_NO_TELEMETRY=1

echo "================================================================="
echo "  RaySeed Linux Headless Auto-Test Suite"
echo "================================================================="

# 1. Build & validate all Vulkan 1.2 SPIR-V shaders (core + addons)
echo "[1/5] Compiling and validating shaders..."
"$ROOT_DIR/engine/build_shaders.sh"

# 2. Build RaySeed native Linux binary with ASan + UBSan
echo "[2/5] Building RaySeed with --sanitize..."
"$ROOT_DIR/build.sh" --sanitize

# 3. C11 ABI check on engine/include/rayseed_api.h
echo "[3/5] Checking C11 ABI compliance of engine/include/rayseed_api.h..."
CC_BIN="gcc"
if command -v clang >/dev/null 2>&1; then CC_BIN="clang"; fi
"$CC_BIN" -x c -std=c11 -Wall -Wextra -Werror -fsyntax-only "$ROOT_DIR/engine/include/rayseed_api.h"
echo "  OK: rayseed_api.h compiles cleanly as strict C11."

# 4. C++ unit tests (math_types, json_lite, scene + BVH, ReconstructMode)
echo "[4/5] Running C++ unit tests (math_types, json_lite, scene/BVH)..."
CXX_BIN="g++"
if command -v clang++ >/dev/null 2>&1; then CXX_BIN="clang++"; fi

TMP_DIR="$(mktemp -d /tmp/rayseed_test_XXXXXX)"
trap 'rm -rf "$TMP_DIR"' EXIT

cat > "$TMP_DIR/unit_tests.cpp" << 'EOF'
#include "math_types.hpp"
#include "json_lite.hpp"
#include "scene.hpp"
#include "event_input.hpp"
#include "html_ui.hpp"
#include "physics_world.hpp"
#include "audio_engine.hpp"
#include <cassert>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <vector>

using namespace aether;

int main() {
    // math_types: Vec3, Mat4, ReconstructMode
    Vec3 a(1.0f, 2.0f, 3.0f);
    Vec3 b(4.0f, 5.0f, 6.0f);
    assert(std::fabs(dot(a, b) - 32.0f) < 1e-5f);
    Vec3 n = normalize(Vec3(0.0f, 3.0f, 4.0f));
    assert(std::fabs(length(n) - 1.0f) < 1e-5f);

    ReconstructMode rm = ReconstructMode::Raw;
    assert(parseReconstructMode("nrd_reblur", rm) && rm == ReconstructMode::NrdReblur);
    assert(parseReconstructMode("nrd_relax", rm) && rm == ReconstructMode::NrdRelax);
    assert(parseReconstructMode("svgf", rm) && rm == ReconstructMode::Svgf);
    assert(parseReconstructMode("dlss_rr", rm) && rm == ReconstructMode::DlssRR);
    assert(parseReconstructMode("raw", rm) && rm == ReconstructMode::Raw);
    assert(!parseReconstructMode("unknown_mode", rm));

    // json_lite
    Json j = Json::parse(R"({"name":"rayseed","count":3,"ok":true,"arr":[1,2,3]})");
    assert(j.type == Json::Type::Object);
    assert(j["name"].asStr() == "rayseed");
    assert(int(j["count"].asNum()) == 3);
    assert(j["ok"].asBool() == true);
    assert(j["arr"].aval.size() == 3);

    // scene + Linear BVH packing
    Scene sc;
    std::string err;
    bool loaded = sc.loadFromFile("project/noclip_starter/scene.json", err);
    assert(loaded && err.empty());
    std::vector<GpuObject> objs;
    std::vector<GpuMaterial> mats;
    std::vector<GpuLight> lts;
    std::vector<GpuBvhNode> bvh;
    CameraDef cam{};
    EnvironmentDef env{};
    sc.packGpuBuffers(objs, mats, lts, bvh, cam, env);
    assert(!objs.empty());
    assert(!mats.empty());
    assert(!bvh.empty());

    Scene sc2;
    err.clear();
    loaded = sc2.loadFromFile("project/prototype_showcase/scene.json", err);
    assert(loaded && err.empty());
    objs.clear(); mats.clear(); lts.clear(); bvh.clear();
    sc2.packGpuBuffers(objs, mats, lts, bvh, cam, env);
    assert(!objs.empty() && !bvh.empty());

    // Audit regression tests:
    // (a) Invalid .glb spawn must be rejected before incrementing nextObjectId or objects.size()
    {
        size_t beforeCount = sc.objects.size();
        uint32_t beforeNextId = sc.nextObjectId;
        Json badSpawn = Json::parse(R"({"name":"broken_glb","mesh":"/tmp/rayseed_does_not_exist_404.glb"})");
        ObjectDef badObj;
        std::string badErr;
        bool okSpawn = sc.tryParseObjectJson(badSpawn, badObj, &badErr);
        assert(!okSpawn && !badErr.empty());
        assert(sc.objects.size() == beforeCount);
        assert(sc.nextObjectId == beforeNextId);
    }

    // (b) 2-scene glTF: loader must load ONLY active scene (scene 1), ignoring scene 0
    // (c) Non-uniform scale (2, 1, 1): transformed normal must remain orthogonal to transformed tangent (|dot(N,T)| < 0.001)
    {
        const std::string binPath = "/tmp/rayseed_audit_test.bin";
        const std::string gltfPath = "/tmp/rayseed_audit_test.gltf";
        // Single triangle on diagonal plane x + y = 0 -> local tangent T=(1,-1,0), local normal N=(1/sqrt2, 1/sqrt2, 0)
        float invSqrt2 = 0.70710678f;
        float verts[9] = {
            0.0f, 0.0f, 0.0f,
            1.0f, -1.0f, 0.0f,
            0.0f, 0.0f, 1.0f
        };
        float norms[9] = {
            invSqrt2, invSqrt2, 0.0f,
            invSqrt2, invSqrt2, 0.0f,
            invSqrt2, invSqrt2, 0.0f
        };
        std::ofstream bf(binPath, std::ios::binary);
        bf.write(reinterpret_cast<const char*>(verts), sizeof(verts));
        bf.write(reinterpret_cast<const char*>(norms), sizeof(norms));
        bf.close();

        std::ofstream gf(gltfPath);
        gf << R"({
          "asset": {"version": "2.0"},
          "scene": 1,
          "scenes": [
            {"nodes": [0]},
            {"nodes": [1]}
          ],
          "nodes": [
            {"mesh": 0, "translation": [100, 0, 0]},
            {"mesh": 0, "scale": [2, 1, 1]}
          ],
          "meshes": [
            {"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}}]}
          ],
          "buffers": [{"uri": "rayseed_audit_test.bin", "byteLength": 72}],
          "bufferViews": [
            {"buffer": 0, "byteOffset": 0, "byteLength": 36},
            {"buffer": 0, "byteOffset": 36, "byteLength": 36}
          ],
          "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, -1, 0], "max": [1, 0, 1]},
            {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"}
          ]
        })";
        gf.close();

        GltfMeshData gd;
        std::string gerr;
        bool glOk = loadGltfMeshFile(gltfPath, gd, &gerr);
        assert(glOk && gerr.empty());
        // Active scene 1 has exactly 1 triangle (3 verts), NOT 2 triangles from both scenes
        assert(gd.positions.size() == 3 && gd.indices.size() == 3);
        Vec3 p0(gd.positions[0].x, gd.positions[0].y, gd.positions[0].z);
        Vec3 p1(gd.positions[1].x, gd.positions[1].y, gd.positions[1].z);
        Vec3 n0(gd.normals[0].x, gd.normals[0].y, gd.normals[0].z);
        // Must not be at x=100 (scene 0)
        assert(std::fabs(p0.x) < 1e-4f);
        // Transformed tangent T = p1 - p0 = (2, -1, 0); transformed normal must be orthogonal to T
        Vec3 t = normalize(p1 - p0);
        assert(std::fabs(dot(n0, t)) < 0.001f);
        assert(std::fabs(length(n0) - 1.0f) < 1e-4f);
        std::remove(binPath.c_str());
        std::remove(gltfPath.c_str());
    }

    // (d) 3rd-frame motion vector reset (A -> B -> B): after stopping, packObjMotionsOnly resets prevFromCurr to identity
    {
        Scene msc;
        ObjectDef box;
        box.id = msc.nextObjectId++;
        box.name = "mover";
        box.type = "box";
        box.position = {0.0f, 0.0f, 0.0f};
        box.prevPosition = {0.0f, 0.0f, 0.0f};
        box.hasPrevTransform = true;
        msc.objects.push_back(box);

        std::vector<GpuObject> mobjs;
        std::vector<GpuMaterial> mmats;
        std::vector<GpuLight> mlts;
        std::vector<GpuBvhNode> mbvh;
        std::vector<Mat4> motions;
        CameraDef mcam{};
        EnvironmentDef menv{};

        // Frame 1 (at A): static -> identity
        msc.packGpuBuffers(mobjs, mmats, mlts, mbvh, mcam, menv, &motions);
        assert(motions.size() == 1 && !msc.hasActiveMotion);

        // Frame 2 (moves A -> B): non-identity motion, hasActiveMotion = true
        msc.objects[0].position = {3.0f, 0.0f, 0.0f};
        msc.packGpuBuffers(mobjs, mmats, mlts, mbvh, mcam, menv, &motions);
        assert(motions.size() == 1 && msc.hasActiveMotion);
        assert(std::fabs(motions[0].m[12] - (-3.0f)) < 1e-4f);

        // Frame 3 (stays at B, no BVH rebuild): packObjMotionsOnly resets motion to identity & clears hasActiveMotion
        std::vector<Mat4> motionsReset;
        bool updated = msc.packObjMotionsOnly(motionsReset);
        assert(updated && motionsReset.size() == 1 && !msc.hasActiveMotion);
        assert(std::fabs(motionsReset[0].m[12]) < 1e-5f);
        assert(std::fabs(motionsReset[0].m[0] - 1.0f) < 1e-5f);
    }

    // 4-layer AA / Upscaler / FG / Latency & SceneUBO alignment unit tests
    {
        static_assert(sizeof(SceneUBO) == 464, "SceneUBO must be 464 bytes");
        static_assert((sizeof(SceneUBO) % 16) == 0, "SceneUBO must be 16-byte aligned");
        for (uint32_t fi = 0; fi < 32; ++fi) {
            float jx = 0.0f, jy = 0.0f;
            computeHaltonJitter(fi, jx, jy);
            assert(jx >= -0.5f && jx <= 0.5f);
            assert(jy >= -0.5f && jy <= 0.5f);
        }
        UpscalerMode um = UpscalerMode::Off;
        assert(parseUpscalerMode("taa", um) && um == UpscalerMode::Taa);
        assert(parseUpscalerMode("dlss_sr", um) && um == UpscalerMode::DlssSR);
        assert(parseUpscalerMode("fsr", um) && um == UpscalerMode::Fsr);
        assert(parseUpscalerMode("xess", um) && um == UpscalerMode::XeSS);
        assert(!parseUpscalerMode("bogus_aa", um));

        UpscalerPreset up = UpscalerPreset::Quality;
        assert(parseUpscalerPreset("native", up) && up == UpscalerPreset::NativeAA);
        assert(parseUpscalerPreset("balanced", up) && up == UpscalerPreset::Balanced);
        assert(parseUpscalerPreset("performance", up) && up == UpscalerPreset::Performance);

        FrameGenMode fgm = FrameGenMode::Off;
        assert(parseFrameGenMode("dlss_g", fgm) && fgm == FrameGenMode::DlssG);
        assert(parseFrameGenMode("fsr_fg", fgm) && fgm == FrameGenMode::FsrFg);
        assert(parseFrameGenMode("xess_fg", fgm) && fgm == FrameGenMode::XeSSFg);
        assert(sanitizeFrameGenMult(2) == 2 && sanitizeFrameGenMult(3) == 3);
        assert(sanitizeFrameGenMult(4) == 4 && sanitizeFrameGenMult(6) == 6);
        assert(sanitizeFrameGenMult(5) == 4);

        LatencyMode lm = LatencyMode::Off;
        assert(parseLatencyMode("reflex", lm) && lm == LatencyMode::Reflex);
        assert(parseLatencyMode("antilag2", lm) && lm == LatencyMode::AntiLag2);
        assert(parseLatencyMode("latewarp", lm) && lm == LatencyMode::Reflex2Latewarp);
        assert(!parseLatencyMode("bogus_lat", lm));
    }

    // Universal core tests: raised caps, parent-child hierarchy, visibility, raycast, scene JSON round-trip
    {
        static_assert(MAX_OBJECTS == 2048, "MAX_OBJECTS must be 2048");
        static_assert(MAX_MATERIALS == 512, "MAX_MATERIALS must be 512");
        static_assert(MAX_LIGHTS == 256, "MAX_LIGHTS must be 256");
        static_assert(MAX_BVH_NODES == 4096, "MAX_BVH_NODES must be 4096");

        Scene usc;
        ObjectDef parent;
        parent.id = usc.nextObjectId++;
        parent.name = "rig_root";
        parent.type = "box";
        parent.position = {10.0f, 0.0f, 0.0f};
        parent.size = {1.0f, 1.0f, 1.0f};
        parent.hasPrevTransform = true;
        parent.prevPosition = parent.position;

        ObjectDef child;
        child.id = usc.nextObjectId++;
        child.name = "rig_child";
        child.type = "sphere";
        child.parentId = parent.id;
        child.position = {2.0f, 0.0f, 0.0f};
        child.size = {1.0f, 1.0f, 1.0f};
        child.layerMask = 0x2u;

        usc.objects.push_back(parent);
        usc.objects.push_back(child);

        std::vector<GpuObject> uobjs;
        std::vector<GpuMaterial> umats;
        std::vector<GpuLight> ults;
        std::vector<GpuBvhNode> ubvh;
        std::vector<Mat4> umotions;
        CameraDef ucam{};
        EnvironmentDef uenv{};

        usc.packGpuBuffers(uobjs, umats, ults, ubvh, ucam, uenv, &umotions);
        assert(uobjs.size() == 2);
        // Find child in packed objects -> world pos should be (12, 0, 0)
        bool foundChildWorld = false;
        for (const auto& go : uobjs) {
            if (int(go.pos_type.w + 0.5f) == 1) {
                assert(std::fabs(go.pos_type.x - 12.0f) < 1e-4f);
                foundChildWorld = true;
            }
        }
        assert(foundChildWorld);

        // Raycast hits child at (12, 0, 0) with radius 1 from (12, 0, 5) towards -Z
        RaycastHit rh{};
        assert(usc.raycast({12.0f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f}, 20.0f, 0x2u, rh));
        assert(rh.objectId == child.id);
        assert(std::fabs(rh.distance - 4.0f) < 1e-3f);
        // Layer mask mismatch must miss
        assert(!usc.raycast({12.0f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f}, 20.0f, 0x4u, rh));

        // Hiding parent hides both parent and child
        usc.objects[0].visible = false;
        usc.packGpuBuffers(uobjs, umats, ults, ubvh, ucam, uenv, &umotions);
        assert(uobjs.empty());
        usc.objects[0].visible = true;

        // Scene JSON round-trip preserves hierarchy
        const std::string rtPath = "/tmp/rayseed_roundtrip_test.json";
        std::string serr;
        assert(usc.saveToFile(rtPath, &serr) && serr.empty());
        Scene usc2;
        assert(usc2.loadFromFile(rtPath, serr) && serr.empty());
        assert(usc2.objects.size() == 2);
        assert(usc2.objects[1].parentId == usc2.objects[0].id);
        std::remove(rtPath.c_str());
    }

    // Wave 2 tests: Procedural 3D Modeling / Sculpting (mesh_ops) + Modular Scenes / Prefabs / Components
    {
        // (a) mesh_ops: rounded_box + bevel + subdivide + csg_subtract + sculpt + displace_noise + OBJ export
        Json opsSpec = Json::parse(R"({
            "ops": [
                {"op": "rounded_box", "size": [2.0, 2.0, 2.0], "radius": 0.2, "segments": 2},
                {"op": "csg_subtract", "ops": [{"op": "cylinder", "radius": 0.5, "height": 3.0, "segments": 12}]},
                {"op": "bevel", "amount": 0.04},
                {"op": "subdivide", "iterations": 1, "smooth": true},
                {"op": "sculpt", "brush": "inflate", "center": [0.8, 0.8, 0.0], "radius": 0.7, "strength": 0.15},
                {"op": "sculpt", "brush": "flatten", "center": [0.0, 1.0, 0.0], "radius": 0.6, "strength": 0.2},
                {"op": "displace_noise", "amplitude": 0.02, "frequency": 2.5, "octaves": 2}
            ]
        })");
        ProcMesh pm;
        std::string merr;
        assert(mesh_ops::buildProceduralMesh(opsSpec, pm, &merr) && merr.empty());
        assert(pm.positions.size() > 64 && pm.indices.size() > 192);
        for (size_t vi = 0; vi < pm.positions.size(); ++vi) {
            const auto& p = pm.positions[vi];
            const auto& n = pm.normals[vi];
            assert(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z));
            assert(std::isfinite(n.x) && std::isfinite(n.y) && std::isfinite(n.z));
        }
        const std::string objOut = "/tmp/rayseed_proc_mesh_test.obj";
        assert(mesh_ops::exportProcMeshObj(pm, objOut, &merr));
        {
            std::ifstream objF(objOut);
            assert(objF.good());
            std::string firstLine;
            std::getline(objF, firstLine);
            assert(!firstLine.empty());
        }
        std::remove(objOut.c_str());

        // (b) lathe & sweep generators
        Json latheSpec = Json::parse(R"({
            "ops": [
                {"op": "lathe", "profile": [[0.2, 0.0], [0.5, 0.4], [0.3, 1.0]], "segments": 16}
            ]
        })");
        ProcMesh pmLathe;
        assert(mesh_ops::buildProceduralMesh(latheSpec, pmLathe, &merr) && pmLathe.indices.size() >= 96);

        Json sweepSpec = Json::parse(R"({
            "ops": [
                {"op": "sweep", "path": [[0,0,0], [0,1,0], [1,2,0]], "radius": 0.15, "segments": 10}
            ]
        })");
        ProcMesh pmSweep;
        assert(mesh_ops::buildProceduralMesh(sweepSpec, pmSweep, &merr) && pmSweep.indices.size() >= 60);

        // (c) Prefabs + Modular Scene "includes" + tags + components + proc_mesh in Scene
        const std::string prefPath = "/tmp/rayseed_test_prefab.json";
        const std::string chunkPath = "/tmp/rayseed_test_chunk.json";
        const std::string mainScenePath = "/tmp/rayseed_test_modular_scene.json";
        {
            std::ofstream pf(prefPath);
            pf << R"({
                "materials": {"lamp_mat": {"albedo": [0.9, 0.85, 0.7], "roughness": 0.3}},
                "objects": [
                    {"name": "pole", "type": "proc_mesh", "material": "lamp_mat",
                     "position": [0, 1, 0], "size": [1, 1, 1],
                     "ops": [{"op": "cylinder", "radius": 0.1, "height": 2.0, "segments": 10}],
                     "tags": ["prop", "lamp"],
                     "components": {"interactable": {"kind": "switch", "power": 1}}}
                ],
                "lights": [
                    {"position": [0, 2.2, 0], "color": [1, 0.9, 0.7], "intensity": 10.0, "radius": 8.0}
                ]
            })";
        }
        {
            std::ofstream cf(chunkPath);
            cf << R"({
                "objects": [
                    {"name": "lamp_inst", "prefab": "rayseed_test_prefab.json", "position": [5, 0, -4],
                     "tags": ["street"], "components": {"zone": {"id": 7}}}
                ]
            })";
        }
        {
            std::ofstream mf(mainScenePath);
            mf << R"({
                "includes": ["rayseed_test_chunk.json"],
                "objects": [
                    {"name": "ground", "type": "box", "position": [0, -0.5, 0], "size": [20, 1, 20]}
                ]
            })";
        }
        Scene msc2;
        std::string lerr;
        assert(msc2.loadFromFile(mainScenePath, lerr) && lerr.empty());
        assert(msc2.objects.size() >= 3); // ground + prefab anchor + pole child
        assert(!msc2.lights.empty());
        auto hasTagVec = [](const std::vector<std::string>& v, const std::string& t) {
            return std::find(v.begin(), v.end(), t) != v.end();
        };
        bool foundAnchor = false, foundPole = false;
        for (const auto& o : msc2.objects) {
            if (o.name == "lamp_inst") {
                foundAnchor = true;
                assert(o.isGroupAnchor);
                assert(o.prefabPath == "rayseed_test_prefab.json");
                assert(hasTagVec(o.tags, "street"));
                assert(o.components.count("zone") == 1);
            }
            if (o.name == "lamp_inst/pole") {
                foundPole = true;
                assert(o.parentId != 0);
                assert(o.meshSlot >= 0);
                assert(hasTagVec(o.tags, "lamp"));
                assert(o.components.count("interactable") == 1);
            }
        }
        assert(foundAnchor && foundPole);
        // Verify modular toJson() preserves "includes" without duplicating chunk-owned objects,
        // while flattened toJson(true) emits the prefab reference cleanly
        std::string modularJson = msc2.toJson(false).dump();
        assert(modularJson.find("\"includes\"") != std::string::npos);
        assert(modularJson.find("rayseed_test_chunk.json") != std::string::npos);
        assert(modularJson.find("\"lamp_inst\"") == std::string::npos);
        std::string flatJson = msc2.toJson(true).dump();
        assert(flatJson.find("\"prefab\"") != std::string::npos);
        assert(flatJson.find("rayseed_test_prefab.json") != std::string::npos);
        assert(flatJson.find("\"street\"") != std::string::npos);
        std::remove(prefPath.c_str());
        std::remove(chunkPath.c_str());
        std::remove(mainScenePath.c_str());
    }

    // Wave 3 tests: EventBus, InputActionMap, distance culling (maxDrawDist)
    {
        EventBus bus;
        int hits = 0;
        uint64_t sid = bus.subscribe("door.open", [&](const BusEvent& ev) {
            if (ev.payloadJson.find("42") != std::string::npos) hits++;
        });
        uint64_t seq = bus.emit("door.open", "{\"id\":42}");
        assert(seq == 1 && hits == 1);
        auto rec = bus.recent(0, "door.open");
        assert(rec.size() == 1 && rec[0].seq == 1);
        assert(bus.unsubscribe(sid));
        bus.emit("door.open", "{\"id\":42}");
        assert(hits == 1);

        InputActionMap imap;
        imap.bindAction("vehicle", "boost", 'B');
        imap.setContext("vehicle");
        imap.beginFrame();
        imap.setKeyState('B', true);
        assert(imap.isActionDown("boost") && imap.wasActionPressed("boost"));
        imap.beginFrame();
        assert(imap.isActionDown("boost") && !imap.wasActionPressed("boost"));
        imap.setKeyState('W', true); // falls back to "default" context
        assert(imap.getAxis("move_forward", "move_backward") > 0.5f);

        Scene cullSc;
        cullSc.camera.position = {0, 0, 0};
        ObjectDef farObj;
        farObj.id = cullSc.nextObjectId++;
        farObj.name = "far_prop";
        farObj.type = "box";
        farObj.position = {0, 0, -50};
        farObj.size = {1, 1, 1};
        farObj.maxDrawDist = 20.0f;
        cullSc.objects.push_back(farObj);
        std::vector<GpuObject> cobjs; std::vector<GpuMaterial> cmats;
        std::vector<GpuLight> clts; std::vector<GpuBvhNode> cbvh;
        CameraDef ccam{}; EnvironmentDef cenv{};
        cullSc.packGpuBuffers(cobjs, cmats, clts, cbvh, ccam, cenv);
        assert(cobjs.empty());
        cullSc.objects[0].maxDrawDist = 100.0f;
        cullSc.packGpuBuffers(cobjs, cmats, clts, cbvh, ccam, cenv);
        assert(cobjs.size() == 1);
    }

    // Wave 4 & 5 tests: HTML/CSS UI engine, SimplePhysicsWorld, AudioEngine3D, glTF Linear-Blend Skinning
    {
        EventBus uiBus;
        Ps1Hud testHud;
        testHud.init(320, 180, "engine/assets/fonts");
        html_ui::HtmlUiDocument uiDoc;
        const std::string html = R"(
            <style>
              #panel { position: absolute; left: 10px; top: 10px; width: 200px; padding: 8px; background: rgba(15,15,18,0.85); border-radius: 6px; display: flex; flex-direction: column; gap: 6px; }
              .btn { width: 120px; height: 28px; background: #26262c; color: #ffffff; border-radius: 4px; }
              .btn:hover { background: #3f3f48; }
            </style>
            <div id="panel">
              <span id="hp">HP: {{hp}}</span>
              <button id="playBtn" class="btn" data-event="ui.play">START</button>
            </div>
        )";
        assert(uiDoc.loadHtml(html));
        uiDoc.setVar("hp", "95");
        uiDoc.renderToHud(testHud);
        size_t nonZeroAlpha = 0;
        for (size_t i = 3; i < testHud.rgba.size(); i += 4) {
            if (testHud.rgba[i] > 0) ++nonZeroAlpha;
        }
        assert(nonZeroAlpha > 500);
        // Click inside panel/button area and confirm EventBus receives event
        bool hitBtn = uiDoc.handlePointer(40.0f, 55.0f, true, &uiBus);
        assert(hitBtn);
        auto uiEvs = uiBus.recent(0, "ui.play");
        assert(!uiEvs.empty());

        // SimplePhysicsWorld: dynamic fall + bounce, trigger volume -> EventBus, sphereCast, moveCharacter
        SimplePhysicsWorld phys;
        phys.setGravity({0, -9.81f, 0});
        phys.setGroundPlane(true, 0.0f);
        PhysicsBodyDef ball{};
        ball.objectId = 101;
        ball.motion = BodyMotionType::Dynamic;
        ball.isSphere = true;
        ball.radius = 0.5f;
        ball.position = {0, 3.0f, 0};
        ball.restitution = 0.4f;
        phys.upsertBody(ball);

        PhysicsBodyDef trig{};
        trig.objectId = 102;
        trig.motion = BodyMotionType::Static;
        trig.isTrigger = true;
        trig.position = {0, 0.5f, 0};
        trig.halfExtents = {2.0f, 1.0f, 2.0f};
        phys.upsertBody(trig);

        for (int f = 0; f < 90; ++f) phys.step(1.0f / 60.0f, &uiBus);
        PhysicsBodyDef ballAfter{};
        assert(phys.getBody(101, ballAfter));
        assert(ballAfter.position.y >= 0.49f && ballAfter.position.y < 1.5f);
        assert(!uiBus.recent(0, "physics.trigger").empty());

        ShapeCastHit sch{};
        assert(phys.sphereCast({0, 5, 0}, {0, -1, 0}, 0.2f, 10.0f, sch, 102));
        assert(sch.objectId == 101);
        bool grounded = false;
        Vec3 moved = phys.moveCharacter(101, {0, -5.0f, 0}, 0.5f, 0.9f, grounded);
        assert(grounded && moved.y >= 0.89f);

        // AudioEngine3D: 3D right-ear panning & stereo mixdown
        AudioEngine3D audio;
        audio.setListener({0, 0, 0}, {0, 0, -1}, {1, 0, 0});
        audio.registerSynthTone("ping", 440.0f, 0.1f);
        uint32_t vid = audio.play3D("ping", {5.0f, 0.0f, 0.0f}, 1.0f, "sfx", false, 1.0f, 40.0f);
        assert(vid > 0);
        std::vector<float> stereo(1024 * 2, 0.0f);
        audio.mixFrames(stereo.data(), 1024);
        double eL = 0.0, eR = 0.0;
        for (size_t i = 0; i < 1024; ++i) {
            eL += std::fabs(stereo[i * 2]);
            eR += std::fabs(stereo[i * 2 + 1]);
        }
        assert(eR > eL && eR > 1.0);

        // glTF Linear-Blend Skinning
        GltfMeshData sm;
        sm.positions.push_back(Vec4(1, 0, 0, 0));
        sm.normals.push_back(Vec4(0, 1, 0, 0));
        GltfJointData jd;
        jd.name = "root";
        jd.inverseBindMatrix = Mat4{};
        sm.joints.push_back(jd);
        GltfSkinVertex sv;
        sv.joints[0] = 0; sv.weights[0] = 1.0f;
        sm.skinVerts.push_back(sv);
        Mat4 moveJ{};
        moveJ.m[13] = 5.0f;
        std::vector<Vec4> outP, outN;
        evaluateLinearBlendSkinning(sm, {moveJ}, outP, outN);
        assert(std::fabs(outP[0].y - 5.0f) < 1e-4f);
    }

    std::cout << "  OK: All C++ unit tests passed (objects=" << objs.size()
              << ", bvh_nodes=" << bvh.size() << ").\n";
    return 0;
}
EOF

"$CXX_BIN" -std=c++17 -O1 -g -fsanitize=address,undefined \
    -I"$ROOT_DIR/engine/src" -I"$ROOT_DIR/engine/include" -I"$ROOT_DIR/engine/external" \
    "$TMP_DIR/unit_tests.cpp" -o "$TMP_DIR/unit_tests"
"$TMP_DIR/unit_tests"

# 5. Headless Vulkan render tests (Lavapipe or any installed Vulkan ICD)
echo "[5/5] Checking Vulkan ICD for headless render tests..."
HAS_ICD=0
if [ -n "${VK_ICD_FILENAMES:-}" ] && [ -f "${VK_ICD_FILENAMES%%:*}" ]; then
    HAS_ICD=1
elif compgen -G "/usr/share/vulkan/icd.d/*.json" >/dev/null 2>&1 || compgen -G "/etc/vulkan/icd.d/*.json" >/dev/null 2>&1; then
    HAS_ICD=1
fi

if [ "$HAS_ICD" -eq 0 ]; then
    echo "  SKIP: No Vulkan ICD found (install mesa-vulkan-drivers for Lavapipe)."
    exit 0
fi

verify_bmp() {
    local bmp_path="$1"
    python3 - "$bmp_path" << 'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1])
if not p.is_file():
    sys.exit(f"FAIL: BMP missing: {p}")
data = p.read_bytes()
if len(data) < 54 or data[:2] != b"BM":
    sys.exit(f"FAIL: Invalid BMP header in {p} ({len(data)} bytes)")
w = int.from_bytes(data[18:22], "little")
h = int.from_bytes(data[22:26], "little")
pixels = data[54:]
if len(pixels) < w * h * 3:
    sys.exit(f"FAIL: Truncated BMP pixel data in {p}")
nonzero = sum(1 for b in pixels if b > 0)
if nonzero == 0:
    sys.exit(f"FAIL: Rendered BMP is completely black: {p}")
avg = sum(pixels) / len(pixels)
print(f"  OK: {p.name} ({w}x{h}, {len(data)} bytes, nonzero={100.0*nonzero/len(pixels):.1f}%, avg={avg:.1f})")
PY
}

run_scene_test() {
    local name="$1"
    local scene_path="$2"
    local out_bmp="$TMP_DIR/${name}.bmp"
    local log_file="$TMP_DIR/${name}.log"
    echo "  Rendering $name (320x180, 2 frames, --headless --sw --validation)..."
    # Disable LSan during Lavapipe driver runs (Mesa/LLVM keeps static TLS allocations on exit)
    ASAN_OPTIONS=detect_leaks=0 "$ROOT_DIR/engine/bin/RaySeed" \
        --headless --sw --validation \
        --width 320 --height 180 --frames 2 \
        --scene "$scene_path" --out "$out_bmp" >"$log_file" 2>&1
    if grep -qi "Validation Error" "$log_file"; then
        echo "FAIL: Vulkan Validation Error detected in $name:"
        cat "$log_file"
        exit 1
    fi
    verify_bmp "$out_bmp"
}

run_scene_test "noclip_starter" "project/noclip_starter/scene.json"
run_scene_test "prototype_showcase" "project/prototype_showcase/scene.json"

# 5b. TAA + Latewarp shader pass test (Lavapipe + Validation)
echo "  Rendering TAA + Latewarp shader test (160x90, 3 frames)..."
TAA_BMP="$TMP_DIR/taa_latewarp.bmp"
TAA_LOG="$TMP_DIR/taa_latewarp.log"
ASAN_OPTIONS=detect_leaks=0 "$ROOT_DIR/engine/bin/RaySeed" \
    --headless --sw --validation \
    --width 160 --height 90 --frames 3 \
    --reconstruct svgf --aa taa --latency latewarp \
    --scene "project/noclip_starter/scene.json" --out "$TAA_BMP" >"$TAA_LOG" 2>&1
if grep -qi "Validation Error" "$TAA_LOG"; then
    echo "FAIL: Vulkan Validation Error in TAA + Latewarp test:"
    cat "$TAA_LOG"
    exit 1
fi
grep -q "aa=taa" "$TAA_LOG"
grep -q "latency=latewarp_shader" "$TAA_LOG"
verify_bmp "$TAA_BMP"

# 5c. HTTP API honesty (fallback without DLLs) + AOV invariance (albedo identical with TAA+Latewarp ON vs OFF)
echo "  Verifying HTTP API 4-layer honesty & AOV invariance..."
python3 - "$ROOT_DIR" << 'PYAPI'
import json, os, signal, subprocess, sys, time, urllib.request
root_dir = sys.argv[1]
env = os.environ.copy()
env["RAYSEED_NO_TELEMETRY"] = "1"
env["RAYSEED_PORT"] = "17781"
env["ASAN_OPTIONS"] = "detect_leaks=0"

def get_json(path):
    with urllib.request.urlopen(f"http://127.0.0.1:17781{path}", timeout=10) as r:
        return json.loads(r.read().decode())

def get_bytes(path):
    with urllib.request.urlopen(f"http://127.0.0.1:17781{path}", timeout=15) as r:
        return r.read()

def post_cmd(payload):
    req = urllib.request.Request(
        "http://127.0.0.1:17781/api/command",
        data=json.dumps(payload).encode(),
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=10) as r:
        return json.loads(r.read().decode())

proc = subprocess.Popen(
    [os.path.join(root_dir, "engine/bin/RaySeed"), "--headless", "--sw", "--paused",
     "--width", "160", "--height", "90", "--frames", "0",
     "--reconstruct", "svgf", "--aa", "fsr", "--fg", "dlss_g", "--fg-mult", "4", "--latency", "latewarp",
     "--scene", "project/noclip_starter/scene.json"],
    cwd=root_dir, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
)
try:
    st = None
    for _ in range(40):
        time.sleep(0.25)
        try:
            st = get_json("/api/state")
            break
        except Exception:
            pass
    assert st is not None, "AgentServer did not respond"
    assert st["requestedUpscalerMode"] == "fsr", st
    assert st["effectiveUpscalerMode"] == "taa", st
    assert st["upscalerFallbackReason"] == "missing_dll", st
    assert st["requestedFrameGenMode"] == "dlss_g", st
    assert st["effectiveFrameGenMode"] == "off", st
    assert st["frameGenFallbackReason"] == "headless", st
    assert st["requestedLatencyMode"] == "latewarp", st
    assert st["effectiveLatencyMode"] == "latewarp_shader", st
    assert st["caps"]["taa"] is True and st["caps"]["latewarpShader"] is True, st["caps"]

    # Step 1 frame and capture albedo AOV with TAA+Latewarp ON
    assert post_cmd({"action": "setUpscalerMode", "mode": "taa"}).get("ok") is True
    assert post_cmd({"action": "setLatencyMode", "mode": "latewarp"}).get("ok") is True
    assert post_cmd({"action": "step", "dt": 0.016, "frames": 1}).get("ok") is True
    albedo_on = get_bytes("/api/screenshot?pass=albedo")
    assert albedo_on[:2] == b"BM"

    # Switch TAA+Latewarp OFF and capture albedo AOV -> must be bit-for-bit identical
    assert post_cmd({"action": "setUpscalerMode", "mode": "off"}).get("ok") is True
    assert post_cmd({"action": "setLatencyMode", "mode": "off"}).get("ok") is True
    assert post_cmd({"action": "step", "dt": 0.016, "frames": 1}).get("ok") is True
    albedo_off = get_bytes("/api/screenshot?pass=albedo")
    assert albedo_on == albedo_off, "FAIL: Albedo AOV differed between TAA+Latewarp ON vs OFF!"

    # Verify new universal HTTP API commands: spawn + setParent + raycast + setVisible + saveScene
    sp1 = post_cmd({"action": "spawn", "name": "api_parent", "type": "box", "position": [0, 2, -6], "size": [1, 1, 1]})
    assert sp1.get("ok") is True and sp1.get("id", 0) > 0, sp1
    sp2 = post_cmd({"action": "spawn", "name": "api_child", "type": "sphere", "position": [3, 0, 0], "size": [0.5, 0.5, 0.5]})
    assert sp2.get("ok") is True and sp2.get("id", 0) > 0, sp2
    assert post_cmd({"action": "setParent", "id": sp2["id"], "parentId": sp1["id"]}).get("ok") is True
    rc = post_cmd({"action": "raycast", "origin": [3, 2, 0], "dir": [0, 0, -1], "maxDist": 50})
    assert rc.get("ok") is True and rc.get("hit") is True and rc.get("objectId") == sp2["id"], rc
    assert post_cmd({"action": "setVisible", "id": sp1["id"], "visible": False}).get("ok") is True
    rc_hidden = post_cmd({"action": "raycast", "origin": [3, 2, 0], "dir": [0, 0, -1], "maxDist": 50})
    assert rc_hidden.get("ok") is True and rc_hidden.get("hit") is False, rc_hidden
    save_tmp = "/tmp/rayseed_api_save_test.json"
    assert post_cmd({"action": "saveScene", "path": save_tmp}).get("ok") is True
    assert os.path.isfile(save_tmp)
    os.remove(save_tmp)

    # Verify Wave 2 HTTP API: proc_mesh + sculpt/bevel + setComponent + addTag + exportProcMesh + spawnPrefab
    pm_resp = post_cmd({
        "action": "spawn",
        "name": "api_sculpted",
        "type": "proc_mesh",
        "position": [0, 1, -4],
        "size": [1, 1, 1],
        "ops": [
            {"op": "rounded_box", "size": [1.0, 1.0, 1.0], "radius": 0.12, "segments": 2},
            {"op": "bevel", "amount": 0.03},
            {"op": "sculpt", "brush": "inflate", "center": [0.4, 0.4, 0.0], "radius": 0.5, "strength": 0.1}
        ]
    })
    assert pm_resp.get("ok") is True and pm_resp.get("id", 0) > 0, pm_resp
    assert post_cmd({"action": "addTag", "id": pm_resp["id"], "tag": "hero_prop"}).get("ok") is True
    assert post_cmd({"action": "setComponent", "id": pm_resp["id"], "component": "health", "data": {"hp": 100}}).get("ok") is True
    obj_tmp = "/tmp/rayseed_api_proc.obj"
    assert post_cmd({"action": "exportProcMesh", "id": pm_resp["id"], "path": obj_tmp}).get("ok") is True
    assert os.path.isfile(obj_tmp) and os.path.getsize(obj_tmp) > 100
    os.remove(obj_tmp)

    prefab_tmp = "/tmp/rayseed_api_prefab.json"
    with open(prefab_tmp, "w") as pf:
        json.dump({
            "objects": [
                {"name": "base", "type": "box", "position": [0, 0, 0], "size": [1, 0.5, 1]},
                {"name": "top", "type": "sphere", "position": [0, 0.8, 0], "size": [0.4, 0.4, 0.4]}
            ]
        }, pf)
    pf_resp = post_cmd({"action": "spawnPrefab", "name": "api_pf", "prefab": prefab_tmp, "position": [-3, 0, -5]})
    assert pf_resp.get("ok") is True and pf_resp.get("id", 0) > 0, pf_resp
    os.remove(prefab_tmp)

    objs_list = get_json("/api/objects?full=1")
    objs_arr = objs_list if isinstance(objs_list, list) else objs_list.get("objects", [])
    by_name = {o["name"]: o for o in objs_arr}
    assert "api_sculpted" in by_name and "api_pf" in by_name and "api_pf/top" in by_name, list(by_name.keys())
    assert by_name["api_sculpted"].get("components", {}).get("health", {}).get("hp") == 100, by_name["api_sculpted"]

    # Verify Wave 3 HTTP API: EventBus, InputActionMap & VRAM telemetry
    assert post_cmd({"action": "emitEvent", "topic": "quest.start", "payload": {"id": 7}}).get("ok") is True
    evs = get_json("/api/events?topic=quest.start")
    assert isinstance(evs, list) and len(evs) >= 1 and evs[-1]["payload"]["id"] == 7, evs
    assert post_cmd({"action": "setInputContext", "context": "vehicle"}).get("ok") is True
    assert post_cmd({"action": "bindAction", "context": "vehicle", "name": "handbrake", "key": 32}).get("ok") is True
    inp = get_json("/api/input")
    assert inp.get("activeContext") == "vehicle", inp
    st2 = get_json("/api/state")
    assert st2.get("vramAllocatedMb", 0) > 0 and st2.get("inputContext") == "vehicle", st2

    # Verify Wave 4 & 5 HTTP API: HTML/CSS UI, Universal Physics, 3D Audio
    assert post_cmd({
        "action": "setUiHtml",
        "html": "<style>#hud{position:absolute;left:8px;top:8px;width:160px;padding:6px;background:rgba(12,12,14,0.8);}</style><div id='hud'>SCORE {{score}}</div>"
    }).get("ok") is True
    assert post_cmd({"action": "setUiVar", "key": "score", "value": "420"}).get("ok") is True
    ui_info = get_json("/api/ui")
    assert ui_info.get("loaded") is True, ui_info
    assert post_cmd({"action": "clearUi"}).get("ok") is True

    assert post_cmd({"action": "setPhysicsGravity", "gravity": [0, -9.81, 0], "groundPlane": True, "groundY": 0.0}).get("ok") is True
    assert post_cmd({"action": "addRigidBody", "objectId": sp1["id"], "motion": "dynamic", "mass": 2.0, "position": [0, 4, -6]}).get("ok") is True
    assert post_cmd({"action": "applyImpulse", "objectId": sp1["id"], "impulse": [0, 5, 0]}).get("ok") is True

    snd = post_cmd({"action": "playSound", "clip": "test_beep", "synthFreq": 520.0, "synthDuration": 0.2, "spatial": True, "position": [2, 0, -2]})
    assert snd.get("ok") is True and snd.get("voiceId", 0) > 0, snd
    assert post_cmd({"action": "setAudioVolume", "group": "sfx", "volume": 0.8}).get("ok") is True
    aud = get_json("/api/audio")
    assert aud.get("activeVoices", 0) >= 1, aud
    print("  OK: 4-layer fallback honesty, albedo AOV invariance & universal + Wave 2/3/4/5 HTTP API verified!")
finally:
    proc.send_signal(signal.SIGTERM)
    assert proc.wait(timeout=10) == 0
PYAPI

echo "================================================================="
echo "  ALL LINUX HEADLESS TESTS PASSED!"
echo "================================================================="

