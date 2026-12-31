# AGENTS.md — RaySeed (Agent-Native Path Tracing Starter Engine)

Minimal, clean, **pure multi-bounce path tracing** engine built for AI agents to turn into **any** game (FPS, open world, sandbox, racing, horror, puzzle) — freely extending both the engine core (`engine/src/`, `engine/shaders/`) and modular addons.

## Opt-In Build Telemetry
Telemetry in `Build.bat` and `engine/tools/report_event.ps1` is **opt-in**: nothing is sent unless `RAYSEED_TELEMETRY=1` is set (and `RAYSEED_NO_TELEMETRY=1` always disables it).

## Agent Workflow & Best Practices (Read Before Coding)
1. **Keep files small & modular:** Split gameplay, UI, physics, audio, and rendering helpers into small, focused source files/modules instead of one monolithic file. Keep each game's scenes, configs (`game.json`, `scene.json`), and assets isolated under `project/<game_name>/`.
2. **Freely evolve and extend the engine core:** Modify `engine/src/` and `engine/shaders/` directly whenever it improves rendering quality, performance, physics, audio, UI, or gameplay architecture. Use the addon system (`addons/<id>/` or `project/addons/<id>/` via `engine/include/rayseed_api.h`) when you want isolated hot-swappable modules, not as an artificial barrier against improving the core.
3. **Create convenient user launchers (`.bat`):** For every new game or showcase scene, provide ready-to-use Windows `.bat` scripts (e.g. `Run_<Game>.bat` and `Export_<Game>.bat`) so the user can launch and export with a double-click.
4. **Respect the 4-layer path-tracing pipeline:** Preserve NRD / DLSS-RR / TAA / FSR / XeSS / Frame Generation compatibility; avoid rebuilding TLAS/BVH or static geometry when only camera or uniforms change; update `prevModel` cleanly for moving meshes so Object Motion Vectors stay accurate; verify shader changes with `engine\Build_Shaders.bat` (or `F5` hot-reload).
5. **Finish completely & verify before handoff:** Never leave placeholders, uncompiled code, or dead UI buttons. Always compile (`Build.bat`), run the scene, and validate via the HTTP API (`http://127.0.0.1:7777` — `/api/state` and `/api/screenshot` AOVs) before declaring a task done.

## Folder Layout
```
AGENTS.md                  <- Read this first
README.md                  <- Bilingual overview (EN / RU) + screenshots
Run.bat                    <- Run starter project (or pass any scene path as arg 1)
Build.bat                  <- Full build (scans addons, builds pbr_pack.bin if missing, Zig/MSVC)
Export.bat                 <- Export standalone game with custom icon & -DRAYSEED_SHIPPING
scripts/windows/           <- 20 Windows .bat launchers & optional SDK installers (CRLF)
scripts/linux/             <- 20 Linux .sh launchers & optional SDK helpers (LF, +x)
addons/                    <- Global Three.js-style addons (vignette_example included)
recipes/                   <- Concise integration guides (miniaudio_3d, jolt_physics, fluid_smoke)
engine/                    <- Extensible C++17 / Vulkan 1.2 core (freely modify src/ & shaders/ when beneficial)
  include/rayseed_api.h    <- SOLE stable C ABI header for addons (versioned vtable)
  bin/                     <- RaySeed.exe + NVIDIA Streamline & DLSS-RR DLLs
  src/                     <- C++17 core (main.cpp, vk_renderer.hpp, scene.hpp, addon_host.hpp, gltf_loader.hpp)
  shaders/                 <- GLSL sources + compiled .spv & rt/*.spv
  external/                <- cgltf.h, ImGui, Streamline headers, bundled Vulkan headers
  assets/                  <- sky HDRI, UE5 prototype PBR, 5 Poly Haven PBR folders + build_pbr_pack.py, LUTs, fonts
  tools/                   <- scan_addons.ps1, export_game.ps1, setup_toolchain.ps1, glslang.exe
  build/                   <- Cached .o/.obj, addons_registry.inc, hooks/*.glsl (gitignored)
  Build_Shaders.bat        <- Fast shader + addon-hook recompile (~0.5 s)
project/                   <- Game workspace (game.json + noclip_starter + prototype_showcase + project/addons/)
```

## Addon System & Strict C ABI Rule (`engine/include/rayseed_api.h`)
- **Rule 1 (Single Header):** Addons may ONLY `#include "rayseed_api.h"` (plus `<vulkan/vulkan.h>` for compute passes and standard headers). Never include internal headers from `engine/src/`.
- **Rule 2 (Strict ABI Stability):** In `RaySeedAPI` and `RaySeedPassCtx`, **NEVER remove, rename, or reorder existing fields**. Only append new fields immediately before `_reserved[...]` and reduce the `_reserved` array count by the exact number of pointer-sized slots added. Always check `api->api_version == RAYSEED_API_VERSION`.
- **Rule 3 (Zero Core Edits):** Drop a folder into `addons/<id>/` or `project/addons/<id>/` containing `addon.json` (`id`, `version`, `api_version: 1`, `enabled`, `sources`, `shaders`). `Build.bat` auto-discovers enabled addons, generates `engine/build/addons_registry.inc`, caches `.o`/`.obj` in `engine/build/addons/<id>/`, compiles `.comp` shaders to `engine/build/addons/<id>/shaders/*.spv`, and stitches optional `hook_post.glsl` / `hook_sky.glsl` stubs.
- **Reference addon:** `addons/vignette_example/` exercises all 4 hooks (`register_pass(RS_STAGE_POST_TONEMAP)`, `on_imgui`, `on_http_command("setVignette")`, `get_addon_scene_json`). Removing or disabling it (`"enabled": false`) never breaks the build.
- **Recipes:** See `recipes/miniaudio_3d.md`, `recipes/jolt_physics.md`, and `recipes/fluid_smoke.md`.

## Fast Build & Standalone Game Export
| Task | Command | Notes |
|---|---|---|
| Scene / lights / objects | Edit `project/*/scene.json` or POST `/api/command` | **Instant** |
| Shaders / hooks / sky | `engine\Build_Shaders.bat` + press `F5` | **~0.5 s** |
| Full C++ + addons rebuild | `Build.bat` | ImGui & addons cached; auto-builds `pbr_pack.bin` if Python/Pillow present |
| Export standalone game | `Export.bat [project_dir] [output_dir] [--zip]` | Builds `-DRAYSEED_SHIPPING` exe with custom `.ico`/`.png` icon into `dist/<name>/` |

## Clean UE5-Style Prototype PBR Pack & Poly Haven PBR (`detail` in JSON)
- Prototype PBR (`20..25`): `proto_light` (`20`), `proto_dark` (`21`), `proto_blue` (`22`), `proto_orange` (`23`), `proto_green` (`24`), `proto_yellow` (`25`).
- Poly Haven PBR (`10..14`, 5 layers packed by `engine/assets/pbr/build_pbr_pack.py`): `pbr_fabric` (`10`), `pbr_wood` (`11`), `pbr_brick` (`12`), `pbr_metal` (`13`), `pbr_leather` (`14`).
- glTF 2.0 / `.glb` meshes: set `"type": "mesh"` and `"mesh": "path/to/model.glb"` in `scene.json` (or `spawn`). Moving objects automatically emit per-object motion vectors (`objPrevFromCurr`) for DLSS-RR.
- 3D LUTs: `engine/assets/luts/*.cube` (selectable in Studio Controls or `setEnv` `lutName` / `lutIntensity`).

## UI & Design Standard (Obsidian Mono v2.3)
Follow [`docs/OBSIDIAN_MONO.md`](docs/OBSIDIAN_MONO.md): strict monochrome (`S = 0%`), zero emojis, frameless viewport HUD, concrete action labels.

## Agent HTTP API (`http://127.0.0.1:7777`, disabled in `RAYSEED_SHIPPING`)
- `GET /api/state` — `fps`, `frameMs`, `frameId`, `renderW`, `renderH`, `displayW`, `displayH`, `dlssMode`, `reflexMode`, `hwRt`, `dlssRR`, `reconstructMode`, `requested*` / `effective*` / `*FallbackReason` & `caps` for all 4 pipeline layers (Reconstruct, Upscaler/AA, Frame Gen, Latency), `paused`, `ptSpp`, `ptBounces`, `gpuPassTimingsMs`, camera & scene status.
- `GET /api/objects` — scene object list.
- `GET /api/screenshot` — 24-bit BMP (`?pass=0..7` or `?pass=final|normals|albedo|roughness|depth|motion`, synchronized via `requestId`).
- `POST /api/command` — actions:
  - `setCamera`, `spawn`, `spawnPrefab`, `remove`, `setParent`, `setVisible`, `setMaterial`, `setComponent`, `addTag`, `exportProcMesh`, `raycast`, `saveScene`, `emitEvent`, `setInputContext`, `bindAction`, `reloadShaders`, `setDlss`, `setReconstructMode` (`raw|svgf|nrd_reblur|nrd_relax|dlss_rr`), `setUpscalerMode` (`off|taa|dlss_sr|fsr|xess`), `setFrameGenMode` (`off|dlss_g|fsr_fg|xess_fg`), `setMfgUnlocker`, `setLatencyMode` (`off|reflex|antilag2|latewarp`), `setSpp`, `setBounces`, `setDebug`
  - `GET /api/objects` returns a JSON array (append `?full=1` to include `size`, `rotation`, `components`, `procSpec`, `maxDrawDist`, `sourceChunk`)
  - `GET /api/events` (`?since=<seq>&topic=<name>`), `GET /api/input`, `GET /api/ui`, and `GET /api/audio` inspect `EventBus`, `InputActionMap`, `HtmlUiDocument`, and `AudioEngine3D`
  - `GET /api/state` includes `gpuPassTimingsMs`, `vramAllocatedMb` (incl. RT BLAS/TLAS buffers), and `inputContext`
  - **Lightweight C++ HTML/CSS UI Engine (`html_ui.hpp`):** zero-dependency DOM/CSS parser (`#id`, `.class`, tag, `:hover`), Flexbox (`row`/`column`, `justify-content`, `align-items`, `gap`, `flex-grow`) & `position: absolute`, `{{var}}` live bindings, SDF rounded borders/shadows, `stb_truetype` text rasterized directly into the HUD overlay, and click/hover events dispatched to `EventBus`. HTTP actions: `setUiHtml`, `setUiVar`, `clearUi`.
  - **Universal Physics (`physics_world.hpp`) & 3D Spatial Audio (`audio_engine.hpp`):** zero-dependency `IPhysicsWorld` / `SimplePhysicsWorld` (rigid bodies, gravity, triggers -> `EventBus`, `sphereCast`, `moveCharacter`; HTTP: `addRigidBody`, `removeRigidBody`, `applyImpulse`, `setPhysicsGravity`) and `AudioEngine3D` (WAV + synth tones, 3D attenuation/panning, channel groups; HTTP: `playSound`, `setAudioVolume`).
  - **glTF 2.0 Skinning & Volumetric Fog:** `gltf_loader.hpp` extracts `skins`, `animations`, `JOINTS_0`/`WEIGHTS_0` with `evaluateLinearBlendSkinning`; `pathtrace.comp` adds 4-step jittered volumetric single-scattering god-rays when `hazeDensity > 0.0005`.
  - **Modular Scenes, Prefabs & Procedural 3D Modeling (`mesh_ops.hpp`):** scenes support `"includes": [...]`, standalone `"prefab": "..."` files, per-entity `tags`, `components`, `maxDrawDist` culling, and `"type": "proc_mesh"` with `"ops": [...]` (`box`, `rounded_box`, `sphere`, `icosphere`, `cylinder`/`cone`, `torus`, `capsule`, `lathe`, `extrude_polygon`, `sweep`/`tube`, `subdivide`, `bevel`, `extrude_faces`, `taper`, `twist`, `bend`, `mirror`, `array`, `csg_union`/`csg_subtract`/`csg_intersect`, `sculpt`, `displace_noise`).
  - `setEnv`: `infiniteGround`, `groundMaterial`, `sunIntensity`, `sunDir`, `exposure`, `hdriYaw`, `giStrength`, `reflStrength`, `sunSpecScale`, `hdriExposure`, `hazeDensity`, `bloomStrength`, `toneMapMode`, `skyMode` (`"hdri"` | `"procedural"`), `sunElevation`, `sunAzimuth`, `turbidity`, `lutName`, `lutIntensity`
  - `step`: `{"action":"step","dt":0.016,"frames":10}` — deterministic frame stepping (auto-pauses simulation; use `--paused` CLI flag to start paused)
  - `injectInput`: `{"action":"injectInput","key":"W","pressed":true,"mouseDx":10,"mouseDy":0}` — synthetic input
  - Any addon command registered via `api->on_http_command(...)` (e.g. `setVignette`) — queued by `AgentServer` and always executed on the main thread before `on_update`/render.

## Controls (Dev Build)
- **LMB / RMB / Esc:** lock / release mouse
- **WASD + Space/E + Ctrl/Q/C + Shift:** noclip flight | **Wheel:** flight speed
- **F11 / TAB:** Studio Controls (ImGui) | **H:** HUD | **Alt+Enter:** fullscreen | **F5:** hot-reload shaders
- **F1–F4:** DLSS scale | **F6:** Reflex | **F7:** Reconstruct | **F8:** SPP | **1–8:** AOVs (incl. Depth & Motion Vectors) | **Backspace:** MFG Unlocker overlay (when enabled)

## Fast Previews & Testing on Linux (No GPU Required)

**Use `RaySeedCPU` (OpenMP + Intel OIDN v2.5.1) for all visual previews on headless Linux servers.**
The old Mesa Lavapipe offscreen BMP rendering method is **deprecated for visual previews** (too slow/noisy and can stall for minutes at low resolution on software Vulkan).

```bash
# 1. One-time setup: download Intel OpenImageDenoise v2.5.1 & build RaySeedCPU
./engine/tools/setup_oidn.sh
./engine/tools/build_cpu_preview.sh

# 2. Fast preview (~7-10 s on 2 CPU cores): 800x450 @ 12 SPP -> OIDN -> Lanczos 1280x720 PNG
./scripts/linux/preview_cpu.sh --scene project/universal_showcase/scene.json --out /tmp/preview.png
```

Presets for `./scripts/linux/preview_cpu.sh`:
- `--preset fast` (default): `800x450 @ 12 SPP`, 5 bounces -> OIDN v2.5.1 -> `1280x720` PNG
- `--preset ultra-fast`: `640x360 @ 16 SPP`, 5 bounces -> OIDN v2.5.1 -> `1280x720` PNG
- `--preset hq`: native `1280x720 @ 32 SPP`, 7 bounces -> OIDN v2.5.1 -> `1280x720` PNG
- Custom overrides: `--width W --height H --spp N --bounces B --out-w OW --out-h OH --keep-raw`

Build & shader validation commands (CI / syntax / ABI checks only):
- **Shaders (Vulkan 1.2 + `spirv-val`):** `./engine/build_shaders.sh`
- **Native build (`clang++` / `g++` / `zig c++`):** `./build.sh [--sanitize] [--nrd] [--release] [--clean]` -> `engine/bin/RaySeed` (`.o` cache in `engine/build/linux/`)
- **Optional NVIDIA NRD (`REBLUR` / `RELAX`):** run `./engine/tools/setup_nrd.sh` (requires `cmake` + `dxc`), then `./engine/build_shaders.sh` and `./build.sh --nrd`. Without NRD, the engine cleanly falls back to built-in `SVGF`.
- **Automated CI verification:** `RAYSEED_NO_TELEMETRY=1 ./engine/tools/test_linux_headless.sh` (shader validation, ASan/UBSan build, C11 ABI, unit tests).
