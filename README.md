# RaySeed — Experimental (Nightly)

> **IMPORTANT / ВАЖНО:** You are on the **`experimental`** branch (latest renderer upgrades, Three.js-style addon system, glTF 2.0, procedural Nishita sky, and standalone game export). The stable baseline remains untouched on `main`.
>
> - **Pre-release (Windows x64):** [Releases → `nightly-experimental`](https://github.com/Gl1ch5/RaySeed/releases/tag/nightly-experimental)
> - **Clone:** `git clone -b experimental https://github.com/Gl1ch5/RaySeed.git`
> - **ZIP:** [experimental.zip](https://github.com/Gl1ch5/RaySeed/archive/refs/heads/experimental.zip)

**Minimal, agent-native Vulkan 1.2+ pure path tracing starter engine.**  
*Минималистичный стартовый движок с чистым Path Tracing на Vulkan 1.2+ для ИИ-агентов: система аддонов без правок ядра, glTF 2.0, процедурное небо Nishita и экспорт готовой игры в одну команду.*

![RaySeed UE5-Style Prototype Arena](docs/screenshots/ue5_prototype_arena.png)
![RaySeed Noclip Starter Platform](docs/screenshots/starter_platform.png)

## What's New in `experimental` / Что нового в ветке `experimental`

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

## Controls / Управление (Dev Build)
- **LMB / RMB / Esc:** lock / release mouse (захват / отпускание мыши)
- **WASD + Space/E + Ctrl/Q/C + Shift:** noclip flight | **Wheel:** speed
- **F11 / TAB:** Studio Controls (ImGui) | **H:** HUD | **Alt+Enter:** fullscreen | **F5:** hot-reload shaders
- **F1–F4:** DLSS mode | **F6:** Reflex | **F7:** Reconstruct | **F8:** SPP | **1–8:** AOVs
