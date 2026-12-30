# Changelog

All notable changes to **RaySeed** (`main`) are documented here.

## [Main Release] — 2026-12-30

### Added
- Bundled prebuilt Windows **NVIDIA NRD 4.18.1** SDK (`engine/external/nrd/` + `engine/bin/NRD.dll` + NRD-compiled `.spv` shaders) and all Windows Frame Generation / Upscaler runtime DLLs directly in the repository and `RaySeed-win64.zip` release archive:
  - **NVIDIA Streamline v2.14.16:** `sl.dlss_g.dll`, `nvngx_dlssg.dll`, `NvLowLatencyVk.dll` (alongside existing `DLSS-RR`/`DLSS-SR`/`Reflex` DLLs).
  - **AMD FidelityFX SDK v2.4.0 Vulkan:** `amd_fidelityfx_loader_vk.dll`, `amd_fidelityfx_upscaler_vk.dll`, `amd_fidelityfx_framegeneration_vk.dll`.
  - **Universal MFG Unlocker v1.8.2 (`dashdogy/MFG-Unlocker`):** bundled `engine/bin/MFGUnlocker.dll` with built-in Studio Controls toggle (`MFG Unlocker (RTX 20/30 DLSS-G)` + one-click `Apply & Restart RaySeed`), persistent `rayseed_mfg_unlocker.cfg`, CLI flags `--mfg-unlocker` / `--no-mfg-unlocker`, HTTP API `setMfgUnlocker`, and `scripts/windows/Run_MFG_Unlocker.bat` (loads strictly before `sl.interposer.dll` when enabled).
  - **Intel XeSS v3.0.2:** `libxess.dll`, `libxess_fg.dll`, `libxell.dll`.

### Fixed
- Enabled `shaderStorageImageReadWithoutFormat` and `shaderStorageImageWriteWithoutFormat` device features in `engine/src/vk_renderer.hpp` when supported by the GPU, fixing `VUID-VkShaderModuleCreateInfo-pCode-08740` Vulkan validation errors with NVIDIA NRD 4.18.1 embedded SPIR-V shaders.

### Changed
- Promoted the `experimental` branch to `main` as the primary branch of RaySeed.
- Updated `.github/workflows/ci.yml` to run on `main` (and `experimental`) and publish `RaySeed-win64.zip` + `NRD-4.18.1-win64.zip` to the `latest` GitHub Release.
- Updated `README.md`, `AGENTS.md`, `engine/tools/setup_nrd.ps1`, and telemetry scripts to target `main` and `latest`.

## [4-Layer Pipeline & Frame Generation] — 2026-12-26

### Added
- **Real Vulkan Frame Generation Pipelines (DLSS-G + AMD FSR FG + Honest XeSS-FG Probe):**
  - **NVIDIA DLSS-G (`engine/external/streamline/include/sl_dlss_g.h`, `engine/src/streamline_bridge.hpp`, `vk_renderer.hpp`):** Bundled official MIT `sl_dlss_g.h`; added `slDLSSGGetState` querying real `numFramesToGenerateMax` (`dlssGMaxMult`); auto-enables Reflex when DLSS-G is active; populates full `DLSSGOptions` (formats/dimensions/backbuffer count); added `tagFrameForDlssG()` supplying pre-ImGui `kBufferTypeHUDLessColor` plus camera constants, depth, and motion vectors so DLSS-G works both with DLSS-RR/SR and with TAA/Off.
  - **AMD FSR Frame Generation Vulkan (`engine/external/ffx_api/`, `engine/src/fg_bridge.hpp`, `vk_renderer.hpp`):** Bundled official MIT FidelityFX SDK Vulkan C headers (zero link-time dependency, dynamic `LoadLibraryA`/`dlopen` of `amd_fidelityfx_*_vk.dll`/`.so`). Implemented full Vulkan FG lifecycle: FFX replacement swapchain (`ffxCreateContextDescFrameGenerationSwapChainVK`, routed acquire/present/images/destroy), FG effect context (`ffxCreateContextDescFrameGeneration` + `Hudless` + legacy 3.1.4 fallback), per-frame `ffxConfigure` + `ffxDispatch` (`PrepareV2` + `PrepareV1` fallback) and `fsrFgDispatchCallback`.
  - **Intel XeSS-FG (`engine/src/fg_bridge.hpp`):** Replaced placeholder symbols with real `libxess_fg` export probing; honestly reports `vulkan_unsupported_by_sdk` when `libxess_fg.dll` is present because Intel XeSS 2.x/3.x SDK only ships XeFG for DirectX 12 (`xefg_swapchain_d3d12.h`).

- **4-Layer Modular AA / Upscaling / Frame Generation / Low-Latency Pipeline:**
  - **Built-in Cross-Vendor TAA (`engine/shaders/taa.comp`):** Halton(2,3) subpixel jitter (`SceneUBO` extended to 464 bytes, 16-byte aligned), 3×3 closest-depth velocity dilation, YCoCg variance clipping (`gamma = 1.15`), Reinhard HDR compression, and velocity-adaptive history blend. Works on any Vulkan 1.2+ GPU including Lavapipe.
  - **DLSS-SR / DLAA & DLSS-G Frame Generation (`engine/src/streamline_bridge.hpp`):** Streamline `kFeatureDLSS` and `kFeatureDLSS_G` (2x/3x/4x/6x) integration with zero extra headers required for core build; automatically disabled in `--headless` (`fallbackReason = "headless"`).
  - **Cross-Vendor Optional Bridges (`upscaler_bridge.hpp`, `fg_bridge.hpp`, `latency_bridge.hpp`):** Dynamic `LoadLibraryA` / `dlopen` loading for AMD FSR, Intel XeSS, FSR FG, XeSS FG, NVIDIA Reflex 1, AMD Anti-Lag 2 (`VK_AMD_anti_lag`), and NVIDIA Reflex 2 / Latewarp (`nvngx_latewarp.dll` + built-in `engine/shaders/latewarp.comp` shader fallback, skipped on AOVs).
  - **Honest 4-Layer HTTP API, CLI & ImGui UI:** Added CLI flags `--aa`, `--aa-preset`, `--fg`, `--fg-mult`, `--latency`; HTTP commands `setUpscalerMode`, `setFrameGenMode`, `setLatencyMode`; `GET /api/state` reports `requested*`, `effective*`, `*FallbackReason`, and `caps` for all 4 layers; removed duplicate `NRD Mode` dropdown in Studio Controls; added Obsidian Mono v2.3 HUD scrim & glyph drop-shadow (`hud_overlay.hpp`).
- **Cross-Platform `scripts/windows/` & `scripts/linux/` Layout + Optional SDK Installers:**
  - Moved all 13 Windows `.bat` scripts into `scripts/windows/` (CRLF, updated `%~dp0..\..`) and added 7 new `.bat` wrappers (`Download_FSR.bat`, `Download_XeSS.bat`, `Download_MFG_Unlocker.bat`, `Remove_MFG_Unlocker.bat`, `Setup_Reflex2.bat`, `Run_NRD_TAA.bat`, `Run_NRD_DLAA.bat`).
  - Added 20 executable Linux `.sh` scripts in `scripts/linux/` (LF, `chmod +x`, `ROOT_DIR`-relative) plus SDK installers in `engine/tools/` (`setup_fsr.ps1`, `setup_xess.ps1`, `setup_mfg_unlocker.ps1`, `setup_reflex2.ps1`, `setup_sdk_linux.sh`) and bilingual `scripts/README.md`.
- **Expanded Linux Headless Tests & CI:** Added C++ unit tests (`SceneUBO` alignment, Halton jitter, 4-layer parsers), Lavapipe TAA+Latewarp validation render, HTTP API fallback honesty check, and albedo AOV invariance test (`test_linux_headless.sh`, `ci.yml`).

## [Prebuilt NRD 4.18.1 & Quick Scripts] — 2026-12-25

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
