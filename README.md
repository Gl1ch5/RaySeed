# RaySeed — Hybrid RTX (`hybrid-rtx-cyberpunk`)

> **IMPORTANT / ВАЖНО:** You are on the **`hybrid-rtx-cyberpunk`** branch (branched from `experimental` @ `3a83fe1`), adding a full **Hybrid RTX** rendering pipeline alongside Pure Path Tracing (`--pipeline pt|hybrid`): hardware raster G-Buffer, toroidal `16×8×16` DDGI, RT Soft Shadows (**NRD `SIGMA_SHADOW`** + fallback), RT Reflections, RTAO, and **NVIDIA NRD 4.18.1** (`ReBLUR` / `RELAX` / `SIGMA_SHADOW`) integration. The stable baseline remains on `main`, and the pure PT nightly branch is `experimental`.
>
> - **Branch:** [`hybrid-rtx-cyberpunk`](https://github.com/Gl1ch5/RaySeed/tree/hybrid-rtx-cyberpunk)
> - **Clone:** `git clone -b hybrid-rtx-cyberpunk https://github.com/Gl1ch5/RaySeed.git`
> - **ZIP:** [hybrid-rtx-cyberpunk.zip](https://github.com/Gl1ch5/RaySeed/archive/refs/heads/hybrid-rtx-cyberpunk.zip)
> - **Changelog:** [CHANGELOG.md](CHANGELOG.md)

**Minimal, agent-native Vulkan 1.2+ Hybrid RTX & Pure Path Tracing starter engine.**  
*Минималистичный стартовый движок на Vulkan 1.2+ с переключаемым пайплайном Hybrid RTX (растровый G-Buffer + DDGI + RT-тени/отражения + NRD ReBLUR/SIGMA) и чистым Path Tracing для ИИ-агентов.*


> **New branch `hybrid-rtxgi-nrd` (2027-01-02):** Official `NVIDIA-RTX/Donut` + `NVRHI` + `NVIDIAGameWorks/RTXGI-DDGI` + `NVIDIA-RTX/NRD` (`SIGMA_SHADOW` + `REBLUR_DIFFUSE_OCCLUSION` + `REBLUR_SPECULAR`) + `Streamline` + Khronos PBR Neutral scaffold in `engine/donut_core/` with cached SDK build scripts (`scripts/linux/build_donut.sh`, `scripts/windows/Build_Donut.bat`) and `.github/workflows/ci-rtxgi-nrd.yml`.

## Quick Start Prompt (`hybrid-rtx-cyberpunk`) / Промпт для ИИ-агента

**Русский:**
```text
Склонируй ветку hybrid-rtx-cyberpunk репозитория https://github.com/Gl1ch5/RaySeed.git (git clone -b hybrid-rtx-cyberpunk https://github.com/Gl1ch5/RaySeed.git; если git не установлен — скачай и распакуй https://github.com/Gl1ch5/RaySeed/archive/refs/heads/hybrid-rtx-cyberpunk.zip). Перейди в папку, внимательно прочитай AGENTS.md и запусти Build.bat (он сам докачает портативный Zig C++ и glslang, если их нет, и соберёт шейдеры и engine/bin/RaySeed.exe). Пока не добавляй никаких игровых механик — когда сборка успешно завершится, подтверди готовность и спроси меня, какую игру я хочу создать.
```

**English:**
```text
Clone the hybrid-rtx-cyberpunk branch of https://github.com/Gl1ch5/RaySeed.git (git clone -b hybrid-rtx-cyberpunk https://github.com/Gl1ch5/RaySeed.git; if git is not installed, download and extract https://github.com/Gl1ch5/RaySeed/archive/refs/heads/hybrid-rtx-cyberpunk.zip). Enter the folder, read AGENTS.md carefully, and run Build.bat (it automatically downloads portable Zig C++ and glslang if missing and compiles the shaders and engine/bin/RaySeed.exe). Do not add any extra game features yet — once the build succeeds, confirm everything is ready and ask me what game I want to build.
```

![RaySeed UE5-Style Prototype Arena](docs/screenshots/ue5_prototype_arena.png)
![RaySeed Noclip Starter Platform](docs/screenshots/starter_platform.png)

## What's New in `hybrid-rtx-cyberpunk` / Что нового в ветке `hybrid-rtx-cyberpunk`

### English Summary
- **Hardware Raster G-Buffer (`VkGraphicsPipeline`):** `engine/src/hybrid_raster_mesh.hpp`, `engine/shaders/hybrid_gbuffer.{vert,frag}`, and `hybrid_gbuf_resolve.comp` with mathematical AOV parity against Pure Path Tracing (`normals` 48.3 dB, `albedo` 55.4 dB, `roughness` 46.9 dB, `depth` 62.9 dB, `motion` 99.9 dB PSNR).
- **Toroidal DDGI (`16×8×16`):** `hybrid_ddgi_{common.glsl,trace.comp,update.comp,border.comp}` with scrolling probe volume, `8×8` (+1px border) Irradiance atlas, `16×16` (+1px border) Distance/Visibility atlas with Chebyshev visibility test, and both HW-RT (`rayQuery`) and SW-BVH support.
- **RT Soft Shadows, RT Reflections, Diffuse GI, Emissive & RTAO:** `hybrid_shadows.comp`, `hybrid_rt_lighting.comp`, `hybrid_denoise.comp`, and `hybrid_composite.comp`, plus `engine/src/nrd_bridge.hpp` (`NRD SIGMA_SHADOW` + `ReBLUR` / `RELAX` 4.18.1) and `engine/shaders/nrd_pack.glsl`. Includes Vulkan 1.2 `shaderStorageImageRead/WriteWithoutFormat` enablement for zero-error NRD 4.18.1 SPIR-V validation.
- **CLI, HTTP API `:7777` & ImGui Controls:**
  - CLI flags: `--pipeline pt|hybrid`, `--hybrid-gi medium|ultra|psycho`, `--hybrid-reflections on|off|full`, `--hybrid-shadows on|off`, `--hybrid-rtao on|off`.
  - HTTP API: `setPipeline`, `setHybridConfig`, hybrid AOV passes (`?pass=ddgi|rtao|rt_shadows|hybrid_diffuse|hybrid_specular`), and `/api/state` reporting `pipeline`, `hybridConfig`, `nrdSupported`, and per-pass `gpuPassTimingsMs`.
- **Hybrid Launchers & Automated Test Suite:** `scripts/linux/{run_hybrid_nrd.sh,run_hybrid_svgf.sh,test_hybrid_headless.sh}` and `scripts/windows/{Run_Hybrid_NRD.bat,Run_Hybrid_SVGF.bat,Test_Hybrid_Headless.bat}`.

### Кратко на русском
- **Аппаратный растровый G-Buffer (`VkGraphicsPipeline`):** `engine/src/hybrid_raster_mesh.hpp`, `engine/shaders/hybrid_gbuffer.{vert,frag}`, `hybrid_gbuf_resolve.comp` — математический паритет с `pt` по всем AOV (`normals` 48.3 dB, `albedo` 55.4 dB, `roughness` 46.9 dB, `depth` 62.9 dB, `motion` 99.9 dB PSNR).
- **DDGI (`16×8×16`) с тороидальным скроллингом:** `hybrid_ddgi_{common.glsl,trace.comp,update.comp,border.comp}` — атласы `Irradiance` (`8×8` + 1px бордер) и `Distance/Visibility` (`16×16` + 1px бордер, тест Чебышёва), поддержка `HW-RT` и `SW-BVH`.
- **RT Soft Shadows (`NRD SIGMA_SHADOW` + fallback), RT Reflections, Diffuse GI + Emissive + RTAO, Denoise & Composite:** `hybrid_shadows.comp`, `hybrid_rt_lighting.comp`, `hybrid_denoise.comp`, `hybrid_composite.comp`, расширенный `engine/src/nrd_bridge.hpp` (NRD 4.18.1 `ReBLUR` + `SIGMA_SHADOW`) и `engine/shaders/nrd_pack.glsl`. Включены `shaderStorageImageRead/WriteWithoutFormat` для чистого прохождения Vulkan Validation Layers с NRD 4.18.1 SPIR-V.
- **CLI, HTTP API `:7777` и ImGui:**
  - CLI: `--pipeline pt|hybrid`, `--hybrid-gi medium|ultra|psycho`, `--hybrid-reflections on|off|full`, `--hybrid-shadows on|off`, `--hybrid-rtao on|off`.
  - HTTP API: `setPipeline`, `setHybridConfig`, проходы `?pass=ddgi|rtao|rt_shadows|hybrid_diffuse|hybrid_specular`, а также `pipeline`, `hybridConfig`, `nrdSupported` и покадровые `gpuPassTimingsMs` в `/api/state`.
- **Скрипты запуска и автотесты:** `scripts/linux/{run_hybrid_nrd.sh,run_hybrid_svgf.sh,test_hybrid_headless.sh}` и `scripts/windows/{Run_Hybrid_NRD.bat,Run_Hybrid_SVGF.bat,Test_Hybrid_Headless.bat}`.

## Inherited from `experimental` / Унаследовано из `experimental`
- **Three.js-style Addon System (`engine/include/rayseed_api.h`, `addons/`):** versioned C11 ABI (`api_version = 1`), `on_update`, `on_imgui`, `on_http_command`, `register_pass`, auto-discovered by `Build.bat` / `build.sh`, with `addons/vignette_example/` and `recipes/`.
- **glTF 2.0 / `.glb` Meshes & Object Motion Vectors:** `cgltf.h` mesh loader with BLAS/TLAS + SW-BVH and per-object `prevModel` → `objPrevFromCurr` motion vectors.
- **Procedural Physical Sky (Nishita) & 3D LUT Selector:** live HDRI / Nishita sky switching (`sunElevation`, `sunAzimuth`, `turbidity`), `.cube` 3D LUTs, and `engine/assets/pbr/build_pbr_pack.py`.
- **Standalone Game Export (`Export.bat` + `RAYSEED_SHIPPING`):** one-command shipping build into `dist/<name>/` (with optional `--zip`).

## Quick Start / Быстрый старт

### Windows
```bat
:: Hybrid RTX with NVIDIA NRD (ReBLUR + SIGMA_SHADOW) / Гибридный RTX с NRD
scripts\windows\Run_Hybrid_NRD.bat

:: Hybrid RTX with built-in SVGF (no external SDK) / Гибридный RTX со встроенным SVGF
scripts\windows\Run_Hybrid_SVGF.bat

:: Automated Hybrid RTX headless parity & DDGI test / Автотест Hybrid RTX
scripts\windows\Test_Hybrid_Headless.bat

:: Pure Path Tracing (starter / prototype arena) / Чистый Path Tracing
Run.bat
Run.bat project/prototype_showcase/scene.json

:: Rebuild shaders, addons and engine / Пересобрать шейдеры, аддоны и движок
Build.bat
```

### Linux (NRD 4.18.1 + Headless Tests)
```bash
# 1. Build NVIDIA NRD 4.18.1 (requires CMake >= 3.30 and dxc)
./engine/tools/setup_nrd.sh

# 2. Recompile SPIR-V shaders with NRD.hlsli (NRD_GLSL: ENABLED) & build binary
./engine/build_shaders.sh
./build.sh --nrd --release

# 3. Run Hybrid RTX (NRD ReBLUR + SIGMA_SHADOW) or SVGF
./scripts/linux/run_hybrid_nrd.sh
./scripts/linux/run_hybrid_svgf.sh

# 4. Run automated headless test suites (Lavapipe + Validation + ASan/UBSan)
./scripts/linux/test_hybrid_headless.sh
RAYSEED_NO_TELEMETRY=1 ./engine/tools/test_linux_headless.sh
```

## Hybrid RTX CLI & HTTP API Reference / Справочник CLI и HTTP API

| Option / Action | Values | Description / Описание |
|---|---|---|
| `--pipeline` / `setPipeline` | `pt`, `hybrid` | Switch between Pure Path Tracing and Hybrid RTX / Переключение между PT и Hybrid RTX |
| `--hybrid-gi` / `setHybridConfig.gi` | `medium`, `ultra`, `psycho` | DDGI probe rays & GI quality preset / Пресет качества DDGI и GI |
| `--hybrid-reflections` / `setHybridConfig.reflections` | `on`, `off`, `full` | Ray-traced reflections mode / Режим RT-отражений |
| `--hybrid-shadows` / `setHybridConfig.shadows` | `on`, `off` (`true`/`false`) | RT Soft Shadows (NRD `SIGMA_SHADOW` + fallback) / Мягкие RT-тени |
| `--hybrid-rtao` / `setHybridConfig.rtao` | `on`, `off` (`true`/`false`) | Ray-traced ambient occlusion / RT ambient occlusion |
| `GET /api/screenshot?pass=...` | `final`, `normals`, `albedo`, `roughness`, `depth`, `motion`, `ddgi`, `rtao`, `rt_shadows`, `hybrid_diffuse`, `hybrid_specular` | Capture final frame or any PT/Hybrid AOV pass / Скриншот финального кадра или AOV-прохода |

## Quick Scripts (`scripts/windows/` & `scripts/linux/`) / Кросс-платформенные скрипты
All launchers, shader rebuilders, headless runners, and optional SDK helpers are organized in `scripts/windows/` (`.bat`, CRLF) and `scripts/linux/` (`.sh`, LF, executable). See [`scripts/README.md`](scripts/README.md) for the full bilingual table.
- **Hybrid RTX:** `scripts/windows/Run_Hybrid_NRD.bat`, `Run_Hybrid_SVGF.bat`, `Test_Hybrid_Headless.bat` | `scripts/linux/run_hybrid_nrd.sh`, `run_hybrid_svgf.sh`, `test_hybrid_headless.sh`
- **Build & Shaders:** `scripts/windows/Build_with_NRD.bat`, `Rebuild_Shaders.bat` | `scripts/linux/build.sh`, `build_with_nrd.sh`, `build_sanitize.sh`, `rebuild_shaders.sh`, `test_headless.sh`
- **Denoisers & AA Modes:** `Run_NRD_REBLUR`, `Run_NRD_RELAX`, `Run_NRD_TAA`, `Run_NRD_DLAA` (Win), `Run_SVGF`, `Run_RAW`, `Run_SW_BVH`
- **Optional SDK Installers (git-ignored):** `Download_NRD`, `Download_FSR`, `Download_XeSS`, `Download_MFG_Unlocker` / `Remove_MFG_Unlocker`, `Setup_Reflex2`
- **Export & Headless:** `scripts/windows/Export_Noclip_Starter.bat`, `Export_Prototype_Showcase.bat`, `Headless_Screenshot.bat` | `scripts/linux/headless_screenshot.sh`, `run_api_server.sh`

## Controls / Управление (Dev Build)
- **LMB / RMB / Esc:** lock / release mouse (захват / отпускание мыши)
- **WASD + Space/E + Ctrl/Q/C + Shift:** noclip flight | **Wheel:** speed
- **F11 / TAB:** Studio Controls (ImGui — includes Hybrid RTX pipeline, GI preset, reflections, shadows, RTAO) | **H:** HUD | **Alt+Enter:** fullscreen | **F5:** hot-reload shaders
- **F1–F4:** DLSS mode | **F6:** Reflex | **F7:** Reconstruct | **F8:** SPP | **1–8:** AOVs

## Denoisers & Upscalers / Денойзеры и апскейлеры

Auto-selection at startup: **`DLSS_RR`** (Windows RTX) → **`NRD_REBLUR`** (if compiled with `-DRAYSEED_ENABLE_NRD`) → **`SVGF`**.  
Switch live with **`F7`**, **Studio Controls** (ImGui), or HTTP API `{"action": "setReconstructMode", "mode": "nrd_reblur"}`.

| Mode / Режим | API ID | Platforms / Платформы | GPU / SDK | Notes / Примечания |
|---|---|---|---|---|
| **RAW** | `raw` | Windows, Linux | Any Vulkan 1.2+ | Unfiltered stochastic path tracing / Сырой рендер без фильтрации |
| **SVGF** | `svgf` | Windows, Linux | Any Vulkan 1.2+ | Built-in temporal + A-Trous fallback, zero external SDK / Встроенный денойзер по умолчанию |
| **NRD REBLUR** | `nrd_reblur` | Windows, Linux | AMD / Intel / NVIDIA | Optional NVIDIA NRD 4.18.1 (`-DRAYSEED_ENABLE_NRD`), diffuse/specular + `SIGMA_SHADOW` in Hybrid mode |
| **NRD RELAX** | `nrd_relax` | Windows, Linux | AMD / Intel / NVIDIA | Optional NVIDIA NRD 4.18.1 (`-DRAYSEED_ENABLE_NRD`), sharper low-latency alternative |
| **DLSS RR** | `dlss_rr` | Windows x64 | NVIDIA RTX | Streamline DLSS Ray Reconstruction (bundled DLLs on Windows) |

- **4-Layer Modular Pipeline (Denoiser → Upscaler/AA → Frame Gen → Low Latency):**
  - **Layer 1 — Reconstruct / Denoiser (`--reconstruct`):** `raw`, `svgf`, `nrd_reblur`, `nrd_relax`, `dlss_rr` (plus `SIGMA_SHADOW` in Hybrid mode when NRD is linked).
  - **Layer 2 — Upscaler / AA (`--aa`, `--aa-preset`):** `off`, built-in cross-vendor **`taa`**, **`dlss_sr`** (DLSS-SR / DLAA via Streamline), optional **`fsr`** (AMD FSR Vulkan), optional **`xess`** (Intel XeSS Vulkan).
  - **Layer 3 — Frame Generation (`--fg`, `--fg-mult 2|3|4|6`):** `off`, `dlss_g`, `fsr_fg`, and `xess_fg` (DX12-only SDK probe on Vulkan). Always `off` (`headless`) in `--headless`.
  - **Layer 4 — Low Latency (`--latency`):** `off`, `reflex` (`VK_NV_low_latency2`), `antilag2` (`VK_AMD_anti_lag`), `latewarp` (NGX probe + built-in `latewarp.comp` fallback).
  - **Honest API (`GET /api/state` & `POST /api/command`):** Reports `pipeline`, `hybridConfig`, `gpuPassTimingsMs`, `nrdSupported`, `requested*`, `effective*`, `*FallbackReason`, and `caps` for all 4 layers.
