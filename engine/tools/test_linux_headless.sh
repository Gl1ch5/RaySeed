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
    print("  OK: 4-layer fallback honesty, albedo AOV invariance & universal HTTP API verified!")
finally:
    proc.send_signal(signal.SIGTERM)
    assert proc.wait(timeout=10) == 0
PYAPI

echo "================================================================="
echo "  ALL LINUX HEADLESS TESTS PASSED!"
echo "================================================================="

