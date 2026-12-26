# Changelog (`experimental`)

All notable changes to the `experimental` branch of **RaySeed** are documented here.

## [Unreleased / nightly-experimental] — 2026-12-25

### Added
- **Prebuilt Windows NVIDIA NRD 4.18.1 in GitHub Actions CI & Releases:**
  - `windows-build` job in `.github/workflows/ci.yml` builds and caches NVIDIA NRD 4.18.1 (`8f54396289`) using SPIR-V-enabled `DirectXShaderCompiler` (`dxc.exe`), compiles shaders with official `NRD.hlsli` (`NRD_GLSL: ENABLED`), links `RaySeed.exe` with `-DRAYSEED_ENABLE_NRD`, verifies `Export.bat` with `NRD.dll`, and automatically publishes both `RaySeed-nightly-experimental-win64.zip` and `NRD-4.18.1-win64.zip` to the `nightly-experimental` GitHub Release.
  - `engine/tools/setup_nrd.ps1` downloads prebuilt `NRD-4.18.1-win64.zip` by default (no CMake, Visual Studio, or `dxc` required locally); `-FromSource` preserves local source builds.
  - `Build.bat --nrd` auto-downloads prebuilt NRD before invoking `Build_Shaders.bat` and copies `NRD.dll` to `engine/bin/`.
- **Quick Windows Launchers (`scripts/`):**
  - Added 13 double-click `.bat` scripts (`Download_NRD.bat`, `Build_with_NRD.bat`, `Rebuild_Shaders.bat`, `Run_Noclip_Starter.bat`, `Run_Prototype_Showcase.bat`, `Run_NRD_REBLUR.bat`, `Run_NRD_RELAX.bat`, `Run_SVGF.bat`, `Run_RAW.bat`, `Run_SW_BVH.bat`, `Export_Noclip_Starter.bat`, `Export_Prototype_Showcase.bat`, `Headless_Screenshot.bat`) plus `scripts/README.md`.

### Fixed
- **NRD 4.18.1 GLSL Packing (`engine/shaders/nrd_pack.glsl`):** Updated to NRD 4.18.1 functions (`REBLUR_FrontEnd_CompressHitDist`, `REBLUR_FrontEnd_PackRadianceAndCompressedHitDist`, `REBLUR_BackEnd_UnpackRadiance`) and added `set -o pipefail` in Linux NRD CI so shader errors are never masked by `tee`.
- **Shipping Export (`Export.bat` / `engine/src/main.cpp`):** Safe stringification of `RAYSEED_GAME_TITLE` when PowerShell strips macro quotes.
- **P1/P2 Audit Fixes (`7106c22`, `0a926fe`):**
  - Pinned NRD 4.18.1 by exact commit SHA (`8f54396289a53da32c52e979c9d87ea596d25503`) in `setup_nrd.sh` / `setup_nrd.ps1`; accounted for clearcoat in NRD specular demodulation; fixed `NRD.hlsli` / `NRDConfig.hlsli` discovery in shader build scripts.
  - glTF 2.0 loader: reject broken/missing `.glb` before object insertion, traverse only the active scene hierarchy, transform normals via inverse-transpose matrix, and read per-primitive material IDs in SW and HW branches.
  - Reset per-object motion vectors (`objMotionBuf`) to identity on the frame after an object stops moving even when `geometryDirty == false`.
  - Thread-safe main-thread queue for addon HTTP commands (`on_http_command`) and skipping decorative `RS_STAGE_POST_TONEMAP` hooks on diagnostic AOV passes.
  - Honest `requestedReconstructMode` / `effectiveReconstructMode` / `fallbackReason` in `/api/state`, deterministic `--paused` / `simTime`, `colorGradingDirty`, and C++ unit tests.

## [Linux Headless & Unified Denoiser] — 2026-12-25 (`ed0bb44`)

### Added
- **Cross-platform Linux Port & `--headless` Mode:** POSIX sockets in `agent_server.hpp`, `dlopen("libvulkan.so.1")` in `vk_loader.hpp`, offscreen Vulkan rendering to BMP without window/swapchain, `build.sh`, `engine/build_shaders.sh`, and `engine/tools/test_linux_headless.sh` (ASan/UBSan + Lavapipe + Validation).
- **Unified Denoiser Interface & Optional SDKs:** Runtime switching between `RAW`, `SVGF`, `NRD_REBLUR`, `NRD_RELAX`, and `DLSS_RR` (`F7`, ImGui, HTTP API, `--reconstruct`); optional AMD FSR dynamic loader hook (`upscaler_bridge.hpp`).

## [Addon System, glTF 2.0, Nishita Sky & Export] — 2026-12-25 (`eb9d116`)

### Added
- Three.js-style C11 ABI addon system (`engine/include/rayseed_api.h`, `addons/vignette_example/`, `recipes/`).
- glTF 2.0 / `.glb` mesh loader (`cgltf.h`) with BLAS/TLAS + SW-BVH and object motion vectors.
- Procedural Nishita physical sky, 3D `.cube` LUT selector, and 5-layer Poly Haven PBR pack generator.
- One-command standalone shipping export (`Export.bat` + `-DRAYSEED_SHIPPING`).
