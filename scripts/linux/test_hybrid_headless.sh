#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
cd "$ROOT_DIR"

export RAYSEED_NO_TELEMETRY=1
BIN="${RAYSEED_BIN:-$ROOT_DIR/engine/bin/RaySeed}"
SCENE="${RAYSEED_SCENE:-project/prototype_showcase/scene.json}"
PORT="${RAYSEED_TEST_PORT:-17781}"

if [[ ! -x "$BIN" ]]; then
    echo "[HybridTest] Binary not found: $BIN — building..."
    /usr/bin/bash "$ROOT_DIR/build.sh"
fi

python3 - "$BIN" "$SCENE" "$PORT" << 'PYEOF'
import sys, os, time, json, math, struct, signal, subprocess, urllib.request

BIN, SCENE, PORT = sys.argv[1], sys.argv[2], int(sys.argv[3])
BASE = f"http://127.0.0.1:{PORT}"

def http_get(path):
    with urllib.request.urlopen(BASE + path, timeout=20) as r:
        return r.read()

def http_post(path, obj):
    data = json.dumps(obj).encode("utf-8")
    req = urllib.request.Request(BASE + path, data=data, headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=60) as r:
        return json.loads(r.read().decode("utf-8"))

def parse_bmp(data):
    assert data[:2] == b"BM", "Invalid BMP header"
    w = struct.unpack_from("<i", data, 18)[0]
    h = struct.unpack_from("<i", data, 22)[0]
    top_down = h < 0
    h = abs(h)
    off = struct.unpack_from("<I", data, 10)[0]
    stride = ((w * 3 + 3) // 4) * 4
    px = []
    for y in range(h):
        sy = y if top_down else (h - 1 - y)
        row = data[off + sy * stride : off + sy * stride + w * 3]
        for x in range(w):
            b, g, r = row[x*3], row[x*3+1], row[x*3+2]
            px.append((r, g, b))
    return w, h, px

def compare_images(a, b):
    n = len(a)
    sq_err = 0.0
    abs_err = 0.0
    within4 = 0
    for (r1,g1,b1), (r2,g2,b2) in zip(a, b):
        dr, dg, db = abs(r1-r2), abs(g1-g2), abs(b1-b2)
        if max(dr, dg, db) <= 4: within4 += 1
        abs_err += (dr + dg + db) / 3.0
        sq_err += (dr*dr + dg*dg + db*db) / 3.0
    mae = abs_err / n
    rmse = math.sqrt(sq_err / n)
    psnr = 99.9 if rmse < 1e-6 else 20.0 * math.log10(255.0 / rmse)
    return mae, rmse, psnr, 100.0 * within4 / n

def img_stats(w, h, px):
    lums = [0.2126*r + 0.7152*g + 0.0722*b for r,g,b in px]
    mean = sum(lums) / len(lums)
    std = math.sqrt(sum((v - mean)**2 for v in lums) / len(lums))
    nonblack = 100.0 * sum(1 for v in lums if v > 3.0) / len(lums)
    lap_sq = 0.0
    cnt = 0
    for y in range(1, h-1):
        for x in range(1, w-1):
            c = lums[y*w + x]
            nb = 0.25 * (lums[y*w + x-1] + lums[y*w + x+1] + lums[(y-1)*w + x] + lums[(y+1)*w + x])
            d = c - nb
            lap_sq += d * d
            cnt += 1
    hf = math.sqrt(lap_sq / max(cnt, 1))
    return mean, std, nonblack, hf

env = os.environ.copy()
env["RAYSEED_NO_TELEMETRY"] = "1"
env["RAYSEED_PORT"] = str(PORT)

proc = subprocess.Popen(
    [BIN, "--headless", "--sw", "--validation", "--paused", "--frames", "0",
     "--width", "320", "--height", "180", "--aa", "none", "--scene", SCENE],
    env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
)

try:
    for _ in range(60):
        try:
            json.loads(http_get("/api/state").decode())
            break
        except Exception:
            time.sleep(0.2)
    else:
        raise RuntimeError("RaySeed HTTP API failed to start")

    # 1. G-Buffer AOV Parity
    def grab_aovs(mode):
        http_post("/api/command", {"action": "setPipeline", "mode": mode})
        http_post("/api/command", {"action": "setCamera", "position": [0.0, 3.2, 10.5], "yaw": 0.0, "pitch": -0.18, "fov": 70.0})
        http_post("/api/command", {"action": "step", "frames": 2, "dt": 0.016})
        out = {}
        for p in ["normals", "albedo", "roughness", "depth"]:
            _, _, out[p] = parse_bmp(http_get(f"/api/screenshot?pass={p}"))
        http_post("/api/command", {"action": "injectInput", "mouseDx": 25.0, "mouseDy": 5.0})
        http_post("/api/command", {"action": "step", "frames": 1, "dt": 0.016})
        _, _, out["motion"] = parse_bmp(http_get("/api/screenshot?pass=motion"))
        return out

    pt_aovs = grab_aovs("pt")
    hyb_aovs = grab_aovs("hybrid")
    print("[1/4] G-Buffer AOV Parity (PT vs Hybrid):")
    for p in ["normals", "albedo", "roughness", "depth", "motion"]:
        mae, rmse, psnr, w4 = compare_images(pt_aovs[p], hyb_aovs[p])
        print(f"  {p:10s}: MAE={mae:6.3f} RMSE={rmse:6.3f} PSNR={psnr:5.2f} dB within_4={w4:6.2f}%")
        assert psnr >= 35.0, f"AOV {p} parity too low: PSNR={psnr}"
        assert w4 >= 98.0, f"AOV {p} within_4 too low: {w4}%"

    # 2. DDGI Warmup & Hybrid AOVs
    http_post("/api/command", {"action": "setCamera", "position": [0.0, 3.2, 10.5], "yaw": 0.0, "pitch": -0.18, "fov": 70.0})
    http_post("/api/command", {"action": "setHybridConfig", "gi": "psycho", "reflections": "on", "shadows": True, "rtao": True})
    http_post("/api/command", {"action": "setReconstructMode", "mode": "svgf"})
    http_post("/api/command", {"action": "step", "frames": 32, "dt": 0.016})
    print("[2/4] DDGI Warmup (32 frames) & Hybrid AOVs:")
    for p in ["ddgi", "rtao", "rt_shadows", "hybrid_diffuse", "hybrid_specular", "final"]:
        w, h, px = parse_bmp(http_get(f"/api/screenshot?pass={p}"))
        mean, std, nb, hf = img_stats(w, h, px)
        print(f"  {p:15s}: mean={mean:6.2f} std={std:5.2f} nonblack={nb:5.1f}% hf_noise={hf:6.3f}")
        assert mean > 5.0 and nb > 30.0, f"Hybrid AOV {p} unexpectedly dark"

    # 3. Denoising Noise Variance (raw vs svgf vs nrd_reblur)
    print("[3/4] Denoising Noise Reduction:")
    hf_map = {}
    for rec in ["raw", "svgf", "nrd_reblur"]:
        http_post("/api/command", {"action": "setReconstructMode", "mode": rec})
        http_post("/api/command", {"action": "step", "frames": 10, "dt": 0.016})
        w, h, px_f = parse_bmp(http_get("/api/screenshot?pass=final"))
        _, _, px_d = parse_bmp(http_get("/api/screenshot?pass=hybrid_diffuse"))
        mf, _, _, hff = img_stats(w, h, px_f)
        md, _, _, hfd = img_stats(w, h, px_d)
        hf_map[rec] = (hff, hfd)
        print(f"  {rec:10s}: final(mean={mf:6.2f}, hf={hff:6.3f})  diffuse(mean={md:6.2f}, hf={hfd:6.3f})")
    assert hf_map["svgf"][1] < hf_map["raw"][1] * 0.5, "SVGF did not significantly reduce diffuse noise"
    assert hf_map["nrd_reblur"][1] < hf_map["raw"][1] * 0.5, "NRD/fallback did not significantly reduce diffuse noise"

    # 4. Presets, Sky Switch, Dynamic Spawn & GPU Pass Timings
    print("[4/4] Presets, Sky Switch, Spawn & GPU Timings:")
    http_post("/api/command", {"action": "setReconstructMode", "mode": "svgf"})
    for preset in ["medium", "ultra", "psycho"]:
        http_post("/api/command", {"action": "setHybridConfig", "gi": preset, "reflections": "on", "shadows": True, "rtao": True})
        http_post("/api/command", {"action": "step", "frames": 6, "dt": 0.016})
        st = json.loads(http_get("/api/state").decode())
        t = st["gpuPassTimingsMs"]
        assert st["pipeline"] == "hybrid" and st["hybridConfig"]["giPreset"] == preset
        for k in ["gbuffer", "ddgiUpdate", "rtShadows", "rtLighting", "denoise", "composite", "postprocess", "total"]:
            assert 0.0 <= t[k] < 60000.0, f"Invalid GPU timing {k}={t[k]}"
        print(f"  hybrid/{preset:6s}: gbuf={t['gbuffer']:5.2f} ddgi={t['ddgiUpdate']:6.2f} shad={t['rtShadows']:5.2f} rt={t['rtLighting']:6.2f} den={t['denoise']:5.2f} comp={t['composite']:5.2f} post={t['postprocess']:5.2f} tot={t['total']:6.2f} ms")

    http_post("/api/command", {"action": "setEnv", "skyMode": "nishita", "sunElevation": 28.0, "sunAzimuth": 135.0})
    http_post("/api/command", {"action": "step", "frames": 4, "dt": 0.016})
    sp = http_post("/api/command", {"action": "spawn", "name": "dyn_sphere", "type": "sphere", "position": [0.0, 2.0, 2.0], "scale": [0.7, 0.7, 0.7], "material": "metal"})
    assert sp.get("ok"), f"Spawn failed: {sp}"
    http_post("/api/command", {"action": "step", "frames": 3, "dt": 0.016})

    http_post("/api/command", {"action": "setPipeline", "mode": "pt"})
    http_post("/api/command", {"action": "step", "frames": 4, "dt": 0.016})
    st_pt = json.loads(http_get("/api/state").decode())
    t = st_pt["gpuPassTimingsMs"]
    assert st_pt["pipeline"] == "pt"
    print(f"  pt/svgf      : gbuf={t['GBuffer']:5.2f} pt={t['PathTrace']:6.2f} rec={t['Reconstruct']:5.2f} post={t['PostProcess']:5.2f} tot={t['Total']:6.2f} ms")
finally:
    proc.send_signal(signal.SIGTERM)
    out, _ = proc.communicate(timeout=15)
    bad = [l for l in out.splitlines() if ("VUID" in l or "VALIDATION ERROR" in l.upper() or "DEVICE_LOST" in l)]
    if bad:
        print("VALIDATION ERRORS DETECTED:")
        for l in bad: print("  ", l)
        sys.exit(1)

print("[HybridTest] ALL HYBRID RTX HEADLESS TESTS PASSED!")
PYEOF
