# RaySeed

> - **Prebuilt Release (Windows x64 + NRD 4.18.1):** [Releases → `latest`](https://github.com/Gl1ch5/RaySeed/releases/tag/latest)
> - **Clone:** `git clone https://github.com/Gl1ch5/RaySeed.git`
> - **ZIP:** [main.zip](https://github.com/Gl1ch5/RaySeed/archive/refs/heads/main.zip)
> - **Changelog:** [CHANGELOG.md](CHANGELOG.md)

**Minimal, agent-native Vulkan 1.2+ pure path tracing starter engine.**  
*Минималистичный стартовый движок с чистым Path Tracing на Vulkan 1.2+ для ИИ-агентов: система аддонов без правок ядра, glTF 2.0, процедурное небо Nishita, 4-слойный конвейер денойзинга/AA/FG и экспорт готовой игры в одну команду.*

## Quick Start Prompt / Промпт для ИИ-агента

**Русский:**
```text
Склонируй репозиторий https://github.com/Gl1ch5/RaySeed.git (git clone https://github.com/Gl1ch5/RaySeed.git; если git не установлен — скачай и распакуй https://github.com/Gl1ch5/RaySeed/archive/refs/heads/main.zip). Перейди в папку, внимательно прочитай AGENTS.md и запусти Build.bat (он сам докачает портативный Zig C++ и glslang, если их нет, и соберёт шейдеры и engine/bin/RaySeed.exe). Пока не добавляй никаких игровых механик — когда сборка успешно завершится, подтверди готовность и спроси меня, какую игру я хочу создать.
```

**English:**
```text
Clone https://github.com/Gl1ch5/RaySeed.git (git clone https://github.com/Gl1ch5/RaySeed.git; if git is not installed, download and extract https://github.com/Gl1ch5/RaySeed/archive/refs/heads/main.zip). Enter the folder, read AGENTS.md carefully, and run Build.bat (it automatically downloads portable Zig C++ and glslang if missing and compiles the shaders and engine/bin/RaySeed.exe). Do not add any extra game features yet — once the build succeeds, confirm everything is ready and ask me what game I want to build.
```

![RaySeed UE5-Style Prototype Arena](docs/screenshots/ue5_prototype_arena.png)
![RaySeed Noclip Starter Platform](docs/screenshots/starter_platform.png)

## Key Features / Основные возможности

### English Summary
- **Three.js-style Addon System (`engine/include/rayseed_api.h`, `addons/`):** Stable versioned C ABI (`RaySeedAPI`, `api_version = 1`, opaque `uint32_t` object IDs, `on_update`, `on_imgui`, `on_http_command`, `register_pass` with automatic barriers). Auto-discovered and cached by `Build.bat`; includes `addons/vignette_example/` and `recipes/` (`miniaudio_3d`, `jolt_physics`, `fluid_smoke`).
- **glTF 2.0 / `.glb` Meshes & Object Motion Vectors:** `cgltf.h` triangle mesh loader with BLAS/TLAS + SW-BVH support and per-object `prevModel` -> `objPrevFromCurr` motion vectors for sharp DLSS-RR on moving objects.
- **Procedural Physical Sky (Nishita) & 3D LUT Selector:** Switch between HDRI and real-time Rayleigh+Mie sky (`sunElevation`, `sunAzimuth`, `turbidity`) and pick `.cube` 3D LUTs in Studio Controls or `setEnv`. Includes `engine/assets/pbr/build_pbr_pack.py` (honest 5 Poly Haven PBR layers).
- **Performance & Audit Fixes:** Split `geometryDirty` vs `resetHistory` (no TLAS/BVH rebuild on camera movement), skip `pipeAutoExp` when disabled, single-clear hidden CPU HUD, plus all 11 P0/P1 audit fixes (pre-BVH limits, SAH depth `<= 32`, independent BRDF `uLobe`, Vulkan NDC `[0,1]`, planar depth, per-image `semRenderDone`, honest `wallDt`/`simDt`, `requestId` screenshots, opt-in telemetry).
- **Agent-Native HTTP API (`127.0.0.1:7777`):** Extended `setEnv`, deterministic `step`, `injectInput`, named AOV screenshots (`?pass=final|normals|albedo|roughness|depth|motion`), and full `/api/state`.
- **Standalone Game Export (`Export.bat` + `RAYSEED_SHIPPING`):** One-command shipping build into `dist/<name>/` (and optional `--zip`) with embedded `.ico`/`.png` icon, custom window title from `game.json`, and all dev tools stripped.

### Кратко на русском
- **Система аддонов в стиле Three.js (`engine/include/rayseed_api.h`, `addons/`):** стабильный версионированный C-контракт (`api_version = 1`, непрозрачные `uint32_t` ID, хуки `on_update`, `on_imgui`, `on_http_command`, `register_pass` с автоматическими барьерами). Автопоиск и кэширование в `Build.bat`, эталонный аддон `addons/vignette_example/` и рецепты в `recipes/`.
- **Загрузка `.glb` / `glTF 2.0` и Object Motion Vectors:** меши с BLAS/TLAS и SW-BVH, плюс матрицы `prevFromCurr` для чётких векторов движения под DLSS-RR.
- **Процедурное небо Nishita и выбор 3D LUT:** переключение `HDRI` / `Procedural (Nishita)` (`sunElevation`, `sunAzimuth`, `turbidity`) и выбор `.cube` LUT в `Studio Controls` и `setEnv`. Скрипт `engine/assets/pbr/build_pbr_pack.py` собирает 5 слоёв Poly Haven PBR.
- **Оптимизации и 11 фиксов аудита:** разделение `geometryDirty`/`resetHistory` (движение камеры не пересобирает TLAS/BVH), пропуск `pipeAutoExp` при выключенной автоэкспозиции, однократная очистка скрытого HUD, plus все 11 фиксов P0/P1.
- **Agent-Native API (`127.0.0.1:7777`):** расширенный `setEnv`, детерминированный `step`, `injectInput`, именованные AOV-скриншоты и полный `/api/state`.
- **Экспорт готовой игры (`Export.bat` + `RAYSEED_SHIPPING`):** сборка автономной папки `dist/<name>/` (и `--zip`) со своей иконкой (`.ico`/`.png`), заголовком из `game.json` и вырезанным dev-функционалом.

## Quick Start / Быстрый старт
```bat
:: Run starter template / Запустить стартовый шаблон
Run.bat

:: Run UE5-style prototype arena / Запустить тестовую арену
Run.bat project/prototype_showcase/scene.json

:: Rebuild shaders, addons and engine / Пересобрать шейдеры, аддоны и движок
Build.bat

:: Export standalone shipping game / Экспортировать готовую игру в dist/
Export.bat project/prototype_showcase --zip
```

## Quick Scripts (`scripts/windows/` & `scripts/linux/`) / Кросс-платформенные скрипты
All launchers, shader rebuilders, headless runners, and optional SDK helpers are organized in `scripts/windows/` (`.bat`, CRLF) and `scripts/linux/` (`.sh`, LF, executable). See [`scripts/README.md`](scripts/README.md) for the full bilingual table.
- **Build & Shaders:** `scripts/windows/Build_with_NRD.bat`, `Rebuild_Shaders.bat` | `scripts/linux/build.sh`, `build_with_nrd.sh`, `build_sanitize.sh`, `rebuild_shaders.sh`, `test_headless.sh`
- **Denoisers & AA Modes:** `Run_NRD_REBLUR`, `Run_NRD_RELAX`, `Run_NRD_TAA`, `Run_NRD_DLAA` (Win), `Run_SVGF`, `Run_RAW`, `Run_SW_BVH`
- **Optional SDK Installers (git-ignored):** `Download_NRD`, `Download_FSR`, `Download_XeSS`, `Download_MFG_Unlocker` / `Remove_MFG_Unlocker`, `Setup_Reflex2`
- **Export & Headless:** `scripts/windows/Export_Noclip_Starter.bat`, `Export_Prototype_Showcase.bat`, `Headless_Screenshot.bat` | `scripts/linux/headless_screenshot.sh`, `run_api_server.sh`

## Controls / Управление (Dev Build)
- **LMB / RMB / Esc:** lock / release mouse (захват / отпускание мыши)
- **WASD + Space/E + Ctrl/Q/C + Shift:** noclip flight | **Wheel:** speed
- **F11 / TAB:** Studio Controls (ImGui) | **H:** HUD | **Alt+Enter:** fullscreen | **F5:** hot-reload shaders
- **F1–F4:** DLSS mode | **F6:** Reflex | **F7:** Reconstruct | **F8:** SPP | **1–8:** AOVs

## Denoisers & Upscalers / Денойзеры и апскейлеры

Auto-selection at startup: **`DLSS_RR`** (Windows RTX) → **`NRD_REBLUR`** (if compiled with `-DRAYSEED_ENABLE_NRD`) → **`SVGF`**.  
Switch live with **`F7`**, **Studio Controls** (ImGui), or HTTP API `{"action": "setReconstructMode", "mode": "nrd_reblur"}`.

| Mode / Режим | API ID | Platforms / Платформы | GPU / SDK | Notes / Примечания |
|---|---|---|---|---|
| **RAW** | `raw` | Windows, Linux | Any Vulkan 1.2+ | Unfiltered stochastic path tracing / Сырой path tracing без фильтрации |
| **SVGF** | `svgf` | Windows, Linux | Any Vulkan 1.2+ | Built-in temporal + A-Trous fallback, zero external SDK / Встроенный денойзер по умолчанию |
| **NRD REBLUR** | `nrd_reblur` | Windows, Linux | AMD / Intel / NVIDIA | Optional NVIDIA NRD (`-DRAYSEED_ENABLE_NRD`), anti-firefly + prepass blur |
| **NRD RELAX** | `nrd_relax` | Windows, Linux | AMD / Intel / NVIDIA | Optional NVIDIA NRD (`-DRAYSEED_ENABLE_NRD`), sharper low-latency alternative |
| **DLSS RR** | `dlss_rr` | Windows x64 | NVIDIA RTX | Streamline DLSS Ray Reconstruction (bundled DLLs on Windows) |

- **4-Layer Modular Pipeline (Denoiser → Upscaler/AA → Frame Gen → Low Latency):**
  - **Layer 1 — Reconstruct / Denoiser (`--reconstruct`):** `raw`, `svgf`, `nrd_reblur`, `nrd_relax`, `dlss_rr`.
  - **Layer 2 — Upscaler / AA (`--aa`, `--aa-preset`):** `off`, built-in cross-vendor **`taa`** (Halton(2,3) jitter + closest-depth velocity dilation + YCoCg variance clipping + Reinhard HDR), **`dlss_sr`** (DLSS-SR / DLAA via Streamline), optional **`fsr`** (AMD FSR Vulkan), optional **`xess`** (Intel XeSS Vulkan). Automatically disabled (`Handled by DLSS-RR`) when `Reconstruct == dlss_rr`.
  - **Layer 3 — Frame Generation (`--fg`, `--fg-mult 2|3|4|6`):** `off`, `dlss_g` (full Streamline `sl_dlss_g.h` with `slDLSSGGetState`, pre-ImGui `kBufferTypeHUDLessColor`, and TAA/Off-compatible tagging), `fsr_fg` (full AMD FidelityFX SDK Vulkan FFX API swapchain replacement + `PrepareV2`/dispatch via bundled MIT headers in `engine/external/ffx_api/`, dynamic DLL/SO loading), and `xess_fg` (real export probe; Intel XeSS-FG SDK currently supports DX12 only so Vulkan honestly reports `vulkan_unsupported_by_sdk`). Always `off` (`headless`) in `--headless`.
  - **Layer 4 — Low Latency (`--latency`):** `off`, `reflex` (NVIDIA Reflex 1 / `VK_NV_low_latency2`), `antilag2` (AMD Anti-Lag 2 via `VK_AMD_anti_lag`), `latewarp` (NVIDIA Reflex 2 / Latewarp NGX probe + built-in cross-vendor `latewarp.comp` compute shader fallback; skipped on AOV passes).
  - **Honest API (`GET /api/state` & `POST /api/command`):** Reports `requested*`, `effective*`, `*FallbackReason`, and `caps` for all 4 layers; supports `setUpscalerMode`, `setFrameGenMode`, `setLatencyMode`.
- **Bundled Windows Binaries (Out of the Box) / Готовые бинарники для Windows из коробки:**
  - **All runtimes included in both the repo and [`latest` (`RaySeed-win64.zip`)](https://github.com/Gl1ch5/RaySeed/releases/tag/latest):** precompiled **NVIDIA NRD 4.18.1** (`engine\external\nrd\` + `engine\bin\NRD.dll` + NRD-compiled `.spv` shaders), **NVIDIA Streamline v2.14.16** (`DLSS-RR`, `DLSS-SR`, `DLSS-G` Frame Gen, `Reflex` / `NvLowLatencyVk.dll`), **Universal MFG Unlocker v1.8.2** (`engine\bin\MFGUnlocker.dll` — unlocks DLSS-G / Multi-Frame Generation up to 6× on RTX 20/30/40/50; toggle directly in **Studio Controls → MFG Unlocker (RTX 20/30 DLSS-G)** or launch with `--mfg-unlocker` / `scripts\windows\Run_MFG_Unlocker.bat`), **AMD FidelityFX SDK v2.4.0 Vulkan** (`FSR` Upscaler + `FSR` Frame Generation), and **Intel XeSS v3.0.2** (`libxess.dll`, `libxess_fg.dll`, `libxell.dll`). No CMake, Visual Studio, `dxc`, or manual SDK downloads required on Windows — just clone or unzip and run `Build.bat` (or `Run.bat` from the release archive).
  - **Linux:** `./engine/tools/setup_nrd.sh` → `./engine/build_shaders.sh` → `./build.sh --nrd`
- **Linux Headless Build & Auto-Test / Сборка и автотест на Linux:**
  ```bash
  RAYSEED_NO_TELEMETRY=1 ./engine/tools/test_linux_headless.sh
  ```
