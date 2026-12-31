# RaySeed

### Quick Clone (`experimental` branch)
```bash
git clone -b experimental https://github.com/Gl1ch5/RaySeed.git
cd RaySeed
```

> - **Prebuilt Release (`experimental` — All-in-One Windows x64: NRD 4.18.1, DLSS-RR/SR/G, MFG Unlocker, FSR + FSR Frame Gen, XeSS 3 + XeSS Frame Gen):** [Releases → `nightly-experimental`](https://github.com/Gl1ch5/RaySeed/releases/tag/nightly-experimental) · [Stable → `latest`](https://github.com/Gl1ch5/RaySeed/releases/tag/latest)
> - **ZIP (`experimental`):** [experimental.zip](https://github.com/Gl1ch5/RaySeed/archive/refs/heads/experimental.zip)
> - **Changelog:** [CHANGELOG.md](CHANGELOG.md)

**Minimal, agent-native Vulkan 1.2+ pure path tracing starter engine — with all Windows denoiser, upscaler, and frame-generation runtimes bundled out of the box.**  
*Минималистичный стартовый движок с чистым Path Tracing на Vulkan 1.2+ для ИИ-агентов: система аддонов без правок ядра, glTF 2.0, процедурное небо Nishita, 4-слойный конвейер денойзинга/AA/FG (включая встроенные NRD, DLSS-RR/SR/G, MFG Unlocker для RTX 20/30, FSR + FG, XeSS) и экспорт готовой игры в одну команду.*

![RaySeed Path-Traced Monorail Station](docs/screenshots/showcase_monorail_station.png)

<table>
  <tr>
    <td><img src="docs/screenshots/showcase_skybridge.png" alt="RaySeed Skybridge Above Clouds" width="100%" /></td>
    <td><img src="docs/screenshots/showcase_monorail_reflections.png" alt="RaySeed Glossy Reflections &amp; Glass" width="100%" /></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/showcase_atrium_shaft.png" alt="RaySeed Vertical Atrium Global Illumination" width="100%" /></td>
    <td><img src="docs/screenshots/showcase_cloud_platform.png" alt="RaySeed Translucent Glass &amp; Cloud Platform" width="100%" /></td>
  </tr>
</table>
## Quick Start Prompt / Промпт для ИИ-агента

**Русский:**
```text
Склонируй репозиторий https://github.com/Gl1ch5/RaySeed.git (git clone -b experimental https://github.com/Gl1ch5/RaySeed.git; если git не установлен — скачай и распакуй https://github.com/Gl1ch5/RaySeed/archive/refs/heads/experimental.zip). Перейди в папку, обязательно внимательно прочитай AGENTS.md, изучи структуру engine/src/, engine/shaders/, engine/include/rayseed_api.h, addons/vignette_example/ и recipes/, после чего запусти Build.bat (он сам докачает портативный Zig C++ и glslang при необходимости и соберёт шейдеры и engine/bin/RaySeed.exe).

Правила работы над проектом (соблюдай всегда):
1. Модульность: разбивай код на небольшие, логически изолированные файлы и модули — не сваливай всю игру в один монолитный файл. Сцены, конфиги и ассеты держи в отдельной папке project/<название_игры>/.
2. Смело развивай и дорабатывай ядро: свободно модифицируй engine/src/ и engine/shaders/, если это сделает игру, графику, физику, UI или производительность лучше (игровой контент и опциональные аддоны при этом держи чисто и модульно в project/<название_игры>/ и addons/).
3. Удобство запуска: для созданной игры/сцены сразу делай понятные .bat-скрипты (например, Run_<Game>.bat и Export_<Game>.bat), чтобы пользователь мог запускать и собирать проект двойным кликом.
4. Специфика RaySeed: не ломай 4-слойный конвейер (NRD/DLSS-RR/TAA/FG), не пересобирай геометрию/TLAS без изменений, проверяй шейдеры (Rebuild_Shaders.bat) и тестируй результат через HTTP API (127.0.0.1:7777 — /api/state и скриншоты AOV).
5. Доводи всё до конца: никаких заглушек, TODO и «доделаешь сам» — каждая фича должна быть скомпилирована, проверена запуском и работать чисто.

Пока не добавляй никаких игровых механик — когда сборка успешно завершится, подтверди готовность и спроси меня, какую игру я хочу создать.
```

**English:**
```text
Clone https://github.com/Gl1ch5/RaySeed.git (git clone -b experimental https://github.com/Gl1ch5/RaySeed.git; if git is not installed, download and extract https://github.com/Gl1ch5/RaySeed/archive/refs/heads/experimental.zip). Enter the folder, make sure to read AGENTS.md carefully, review engine/src/, engine/shaders/, engine/include/rayseed_api.h, addons/vignette_example/, and recipes/, then run Build.bat (it automatically downloads portable Zig C++ and glslang if missing and compiles the shaders and engine/bin/RaySeed.exe).

Project rules (follow strictly):
1. Keep code modular: split logic into small, focused files and modules — never dump the entire game into one monolithic file. Keep scenes, configs, and assets inside project/<game_name>/.
2. Freely evolve and extend the engine core: feel free to modify engine/src/ and engine/shaders/ whenever it improves gameplay, visuals, physics, UI, or performance (while keeping game scenes, assets, and optional addons cleanly modular under project/<game_name>/ and addons/).
3. Convenient launchers: always create ready-to-use .bat scripts for the user's game/scene (e.g., Run_<Game>.bat and Export_<Game>.bat) so the project can be launched and exported with a double-click.
4. RaySeed-specific hygiene: preserve the 4-layer pipeline (NRD/DLSS-RR/TAA/FG), avoid unnecessary TLAS/geometry rebuilds, verify shader compilation (Rebuild_Shaders.bat), and validate visually via the HTTP API (127.0.0.1:7777 — /api/state and AOV screenshots).
5. Finish every task completely: no placeholders, half-wired controls, or uncompiled code — every feature must build cleanly and be verified before handoff.

Do not add any extra game features yet — once the build succeeds, confirm everything is ready and ask me what game I want to build.
```

![RaySeed UE5-Style Prototype Arena](docs/screenshots/ue5_prototype_arena.png)
![RaySeed Noclip Starter Platform](docs/screenshots/starter_platform.png)

## Key Features / Основные возможности

### English Summary
- **All-in-One Bundled Windows Runtimes & MFG Unlocker:** Both the repository and `RaySeed-win64.zip` include precompiled **NVIDIA NRD 4.18.1**, **NVIDIA Streamline v2.14.16** (`DLSS-RR`, `DLSS-SR`, `DLSS-G`, `Reflex`), **Universal MFG Unlocker v1.8.2** (`MFGUnlocker.dll` — unlocks native NVIDIA DLSS-G / Multi-Frame Generation 2×–6× on RTX 20/30/40/50 directly from **Studio Controls** with one-click `Apply & Restart RaySeed`), **AMD FidelityFX SDK v2.4.0 Vulkan** (`FSR` + `FSR FG`), and **Intel XeSS v3.0.2**. Zero manual SDK downloads needed on Windows.
- **Three.js-style Addon System (`engine/include/rayseed_api.h`, `addons/`):** Stable versioned C ABI (`RaySeedAPI`, `api_version = 1`, opaque `uint32_t` object IDs, `on_update`, `on_imgui`, `on_http_command`, `register_pass` with automatic barriers). Auto-discovered and cached by `Build.bat`; includes `addons/vignette_example/` and `recipes/` (`miniaudio_3d`, `jolt_physics`, `fluid_smoke`).
- **glTF 2.0 / `.glb` Meshes & Object Motion Vectors:** `cgltf.h` triangle mesh loader with BLAS/TLAS + SW-BVH support and per-object `prevModel` -> `objPrevFromCurr` motion vectors for sharp DLSS-RR on moving objects.
- **Procedural Physical Sky (Nishita) & 3D LUT Selector:** Switch between HDRI and real-time Rayleigh+Mie sky (`sunElevation`, `sunAzimuth`, `turbidity`) and pick `.cube` 3D LUTs in Studio Controls or `setEnv`. Includes `engine/assets/pbr/build_pbr_pack.py` (honest 5 Poly Haven PBR layers).
- **Performance & Audit Fixes:** Split `geometryDirty` vs `resetHistory` (no TLAS/BVH rebuild on camera movement), skip `pipeAutoExp` when disabled, single-clear hidden CPU HUD, plus all 11 P0/P1 audit fixes (pre-BVH limits, SAH depth `<= 32`, independent BRDF `uLobe`, Vulkan NDC `[0,1]`, planar depth, per-image `semRenderDone`, honest `wallDt`/`simDt`, `requestId` screenshots, opt-in telemetry).
- **Agent-Native HTTP API (`127.0.0.1:7777`):** Extended `setEnv`, deterministic `step`, `injectInput`, named AOV screenshots (`?pass=final|normals|albedo|roughness|depth|motion`), `setMfgUnlocker`, and full `/api/state`.
- **Standalone Game Export (`Export.bat` + `RAYSEED_SHIPPING`):** One-command shipping build into `dist/<name>/` (and optional `--zip`) with embedded `.ico`/`.png` icon, custom window title from `game.json`, bundled runtimes, and all dev tools stripped.

### Кратко на русском
- **Все бинарники для Windows и MFG Unlocker уже в комплекте:** и в репозитории, и в релизном архиве `RaySeed-win64.zip` сразу лежат скомпилированные **NVIDIA NRD 4.18.1**, **NVIDIA Streamline v2.14.16** (`DLSS-RR`, `DLSS-SR`, `DLSS-G`, `Reflex`), **Universal MFG Unlocker v1.8.2** (`MFGUnlocker.dll` — открывает настоящий NVIDIA DLSS-G / Multi-Frame Generation 2×–6× на RTX 20/30/40/50 прямо из **Studio Controls** по кнопке `Apply & Restart RaySeed`), **AMD FidelityFX SDK v2.4.0 Vulkan** (`FSR` + `FSR FG`) и **Intel XeSS v3.0.2**. На Windows ничего не нужно докачивать вручную.
- **Система аддонов в стиле Three.js (`engine/include/rayseed_api.h`, `addons/`):** стабильный версионированный C-контракт (`api_version = 1`, непрозрачные `uint32_t` ID, хуки `on_update`, `on_imgui`, `on_http_command`, `register_pass` с автоматическими барьерами). Автопоиск и кэширование в `Build.bat`, эталонный аддон `addons/vignette_example/` и рецепты в `recipes/`.
- **Загрузка `.glb` / `glTF 2.0` и Object Motion Vectors:** меши с BLAS/TLAS и SW-BVH, плюс матрицы `prevFromCurr` для чётких векторов движения под DLSS-RR.
- **Процедурное небо Nishita и выбор 3D LUT:** переключение `HDRI` / `Procedural (Nishita)` (`sunElevation`, `sunAzimuth`, `turbidity`) и выбор `.cube` LUT в `Studio Controls` и `setEnv`. Скрипт `engine/assets/pbr/build_pbr_pack.py` собирает 5 слоёв Poly Haven PBR.
- **Оптимизации и 11 фиксов аудита:** разделение `geometryDirty`/`resetHistory` (движение камеры не пересобирает TLAS/BVH), пропуск `pipeAutoExp` при выключенной автоэкспозиции, однократная очистка скрытого HUD, плюс все 11 фиксов P0/P1.
- **Agent-Native API (`127.0.0.1:7777`):** расширенный `setEnv`, детерминированный `step`, `injectInput`, именованные AOV-скриншоты, `setMfgUnlocker` и полный `/api/state`.
- **Экспорт готовой игры (`Export.bat` + `RAYSEED_SHIPPING`):** сборка автономной папки `dist/<name>/` (и `--zip`) со своей иконкой (`.ico`/`.png`), заголовком из `game.json`, всеми нужными DLL и вырезанным dev-функционалом.

## Quick Start / Быстрый старт
```bat
:: Run starter template / Запустить стартовый шаблон
Run.bat

:: Run UE5-style prototype arena / Запустить тестовую арену
Run.bat project/prototype_showcase/scene.json

:: Run with MFG Unlocker + DLSS-G enabled (RTX 20/30/40/50) / Запуск с MFG Unlocker + DLSS-G
scripts\windows\Run_MFG_Unlocker.bat

:: Rebuild shaders, addons and engine / Пересобрать шейдеры, аддоны и движок
Build.bat

:: Export standalone shipping game / Экспортировать готовую игру в dist/
Export.bat project/prototype_showcase --zip
```

## Quick Scripts (`scripts/windows/` & `scripts/linux/`) / Кросс-платформенные скрипты
All launchers, shader rebuilders, headless runners, and SDK helper scripts are organized in `scripts/windows/` (`.bat`, CRLF) and `scripts/linux/` (`.sh`, LF, executable). See [`scripts/README.md`](scripts/README.md) for the full bilingual table.
- **Build & Shaders:** `scripts/windows/Build_with_NRD.bat`, `Rebuild_Shaders.bat` | `scripts/linux/build.sh`, `build_with_nrd.sh`, `build_sanitize.sh`, `rebuild_shaders.sh`, `test_headless.sh`
- **Denoisers, AA & Frame Gen Modes:** `Run_NRD_REBLUR`, `Run_NRD_RELAX`, `Run_NRD_TAA`, `Run_NRD_DLAA` (Win), `Run_MFG_Unlocker` (Win), `Run_SVGF`, `Run_RAW`, `Run_SW_BVH`
- **SDK Refresh / Linux Installers:** `Download_NRD`, `Download_FSR`, `Download_XeSS`, `Download_MFG_Unlocker` / `Remove_MFG_Unlocker`, `Setup_Reflex2` *(Windows binaries are already pre-bundled in `engine/bin/` and `engine/external/nrd/`)*
- **Export & Headless:** `scripts/windows/Export_Noclip_Starter.bat`, `Export_Prototype_Showcase.bat`, `Headless_Screenshot.bat` | `scripts/linux/headless_screenshot.sh`, `run_api_server.sh`

## Controls / Управление (Dev Build)
- **LMB / RMB / Esc:** lock / release mouse (захват / отпускание мыши)
- **WASD + Space/E + Ctrl/Q/C + Shift:** noclip flight | **Wheel:** speed
- **F11 / TAB:** Studio Controls (ImGui) | **H:** HUD | **Alt+Enter:** fullscreen | **F5:** hot-reload shaders
- **F1–F4:** DLSS mode | **F6:** Reflex | **F7:** Reconstruct | **F8:** SPP | **1–8:** AOVs
- **Backspace:** MFG Unlocker overlay menu (меню оверлея MFG Unlocker, когда включён)

## Denoisers, Upscalers & Frame Generation / Денойзеры, апскейлеры и генерация кадров

Auto-selection at startup: **`DLSS_RR`** (Windows RTX) → **`NRD_REBLUR`** (compiled with `-DRAYSEED_ENABLE_NRD`, enabled by default on Windows) → **`SVGF`**.  
Switch live with **`F7`**, **Studio Controls** (ImGui), or HTTP API `{"action": "setReconstructMode", "mode": "nrd_reblur"}`.

| Mode / Режим | API ID | Platforms / Платформы | GPU / SDK | Notes / Примечания |
|---|---|---|---|---|
| **RAW** | `raw` | Windows, Linux | Any Vulkan 1.2+ | Unfiltered stochastic path tracing / Сырой path tracing без фильтрации |
| **SVGF** | `svgf` | Windows, Linux | Any Vulkan 1.2+ | Built-in temporal + A-Trous fallback, zero external SDK / Встроенный денойзер по умолчанию |
| **NRD REBLUR** | `nrd_reblur` | Windows, Linux | AMD / Intel / NVIDIA | Bundled NVIDIA NRD 4.18.1 on Windows (optional on Linux via `setup_nrd.sh`), anti-firefly + prepass blur |
| **NRD RELAX** | `nrd_relax` | Windows, Linux | AMD / Intel / NVIDIA | Bundled NVIDIA NRD 4.18.1 on Windows (optional on Linux via `setup_nrd.sh`), sharper low-latency alternative |
| **DLSS RR** | `dlss_rr` | Windows x64 | NVIDIA RTX | Streamline v2.14.16 DLSS Ray Reconstruction (bundled DLLs on Windows) |

- **4-Layer Modular Pipeline (Denoiser → Upscaler/AA → Frame Gen → Low Latency):**
  - **Layer 1 — Reconstruct / Denoiser (`--reconstruct`):** `raw`, `svgf`, `nrd_reblur`, `nrd_relax`, `dlss_rr`.
  - **Layer 2 — Upscaler / AA (`--aa`, `--aa-preset`):** `off`, built-in cross-vendor **`taa`** (Halton(2,3) jitter + closest-depth velocity dilation + YCoCg variance clipping + Reinhard HDR), **`dlss_sr`** (DLSS-SR / DLAA via bundled Streamline), **`fsr`** (bundled AMD FidelityFX SDK v2.4.0 Vulkan), **`xess`** (bundled Intel XeSS v3.0.2 Vulkan). Automatically disabled (`Handled by DLSS-RR`) when `Reconstruct == dlss_rr`.
  - **Layer 3 — Frame Generation (`--fg`, `--fg-mult 2|3|4|6`, `--mfg-unlocker` / `--no-mfg-unlocker`):**
    - **`dlss_g`** — full Streamline `sl_dlss_g.h` with `slDLSSGGetState`, pre-ImGui `kBufferTypeHUDLessColor`, and TAA/Off-compatible tagging.
    - **Universal MFG Unlocker v1.8.2 (`engine/bin/MFGUnlocker.dll`, MIT, [`dashdogy/MFG-Unlocker`](https://github.com/dashdogy/MFG-Unlocker))** — unlocks native NVIDIA DLSS-G / Multi-Frame Generation (2×–6×) on **RTX 20/30/40/50** GPUs. Toggle directly in **Studio Controls → `MFG Unlocker (RTX 20/30 DLSS-G)`** and click **`Apply & Restart RaySeed`** (saved persistently in `rayseed_mfg_unlocker.cfg`), or launch with `--mfg-unlocker` / `scripts\windows\Run_MFG_Unlocker.bat`. Press **`Backspace`** in-engine for the MFG Unlocker overlay.
    - **`fsr_fg`** — full AMD FidelityFX SDK v2.4.0 Vulkan FFX API swapchain replacement + `PrepareV2`/dispatch via bundled MIT headers in `engine/external/ffx_api/` and bundled DLLs.
    - **`xess_fg`** — real export probe; Intel XeSS-FG SDK currently supports DX12 only so Vulkan honestly reports `vulkan_unsupported_by_sdk`.
    - Always `off` (`headless`) in `--headless`.
  - **Layer 4 — Low Latency (`--latency`):** `off`, `reflex` (NVIDIA Reflex 1 / `VK_NV_low_latency2`), `antilag2` (AMD Anti-Lag 2 via `VK_AMD_anti_lag`), `latewarp` (NVIDIA Reflex 2 / Latewarp NGX probe + built-in cross-vendor `latewarp.comp` compute shader fallback; skipped on AOV passes).
  - **Honest API (`GET /api/state` & `POST /api/command`):** Reports `requested*`, `effective*`, `*FallbackReason`, `mfgUnlockerEnabled`, `mfgUnlockerLoaded`, and `caps` (including `caps.mfgUnlocker`) for all 4 layers; supports `setUpscalerMode`, `setFrameGenMode`, `setLatencyMode`, and `setMfgUnlocker`.
- **Bundled Windows Binaries (Out of the Box) / Готовые бинарники для Windows из коробки:**
  - **All runtimes included in both the repo and [`latest` (`RaySeed-win64.zip`)](https://github.com/Gl1ch5/RaySeed/releases/tag/latest):**
    - **NVIDIA NRD 4.18.1:** `engine\external\nrd\` (headers, `.hlsli`, `NRD.lib`, `NRD.dll`) + `engine\bin\NRD.dll` + NRD-compiled `.spv` shaders.
    - **NVIDIA Streamline v2.14.16:** `sl.interposer.dll`, `sl.common.dll`, `sl.dlss.dll`, `sl.dlss_d.dll`, `sl.dlss_g.dll`, `sl.pcl.dll`, `sl.reflex.dll`, `NvLowLatencyVk.dll`, `nvngx_dlss.dll`, `nvngx_dlssd.dll`, `nvngx_dlssg.dll`.
    - **Universal MFG Unlocker v1.8.2:** `engine\bin\MFGUnlocker.dll`.
    - **AMD FidelityFX SDK v2.4.0 Vulkan:** `amd_fidelityfx_loader_vk.dll`, `amd_fidelityfx_upscaler_vk.dll`, `amd_fidelityfx_framegeneration_vk.dll`.
    - **Intel XeSS v3.0.2:** `libxess.dll`, `libxess_fg.dll`, `libxell.dll`.
  - No CMake, Visual Studio, `dxc`, or manual SDK downloads required on Windows — just clone or unzip and run `Build.bat` (or `Run.bat` from the release archive).
  - **Linux (with NRD):** `./engine/tools/setup_nrd.sh` → `./engine/build_shaders.sh` → `./build.sh --nrd`
- **Linux Headless Build & Auto-Test / Сборка и автотест на Linux:**
  ```bash
  RAYSEED_NO_TELEMETRY=1 ./engine/tools/test_linux_headless.sh
  ```
