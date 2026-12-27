# RaySeed — Low-Spec Hybrid (`low-spec-hybrid`)

> **IMPORTANT / ВАЖНО:** You are on the **`low-spec-hybrid`** branch — a dedicated low-spec edition of RaySeed combining **Baked Multi-Bounce Path Tracing GI** with **Hardware Rasterized G-Buffer + Real-Time Hybrid Shading** for ultra-weak PCs (Intel HD/UHD Graphics, AMD Vega iGPU, GT 710/1030, GTX 750 Ti). The pure path tracing branches remain on `experimental` and `main`.
>
> - **Clone:** `git clone -b low-spec-hybrid https://github.com/Gl1ch5/RaySeed.git`
> - **ZIP:** [low-spec-hybrid.zip](https://github.com/Gl1ch5/RaySeed/archive/refs/heads/low-spec-hybrid.zip)
> - **Changelog:** [CHANGELOG.md](CHANGELOG.md)

**Path-traced lighting quality at high FPS on very weak PCs.**  
*Запекание многоотскокового Path Tracing GI + аппаратная растеризация G-буфера + гибридный рендер (SSAO, SSR, мягкие тени, встроенный апскейлинг с CAS-шарпенингом) на Vulkan 1.2+ без внешних SDK и DLL.*

## Quick Start Prompt (`low-spec-hybrid`) / Промпт для ИИ-агента (`low-spec-hybrid`)

**Русский:**
```text
Склонируй ветку low-spec-hybrid репозитория https://github.com/Gl1ch5/RaySeed.git (git clone -b low-spec-hybrid https://github.com/Gl1ch5/RaySeed.git; если git не установлен — скачай и распакуй https://github.com/Gl1ch5/RaySeed/archive/refs/heads/low-spec-hybrid.zip). Перейди в папку, внимательно прочитай AGENTS.md и запусти Build.bat (он сам докачает портативный Zig C++ и glslang, если их нет, и соберёт шейдеры и engine/bin/RaySeed.exe). Пока не добавляй никаких игровых механик — когда сборка успешно завершится, подтверди готовность и спроси меня, какую игру я хочу создать.
```

**English:**
```text
Clone the low-spec-hybrid branch of https://github.com/Gl1ch5/RaySeed.git (git clone -b low-spec-hybrid https://github.com/Gl1ch5/RaySeed.git; if git is not installed, download and extract https://github.com/Gl1ch5/RaySeed/archive/refs/heads/low-spec-hybrid.zip). Enter the folder, read AGENTS.md carefully, and run Build.bat (it automatically downloads portable Zig C++ and glslang if missing and compiles the shaders and engine/bin/RaySeed.exe). Do not add any extra game features yet — once the build succeeds, confirm everything is ready and ask me what game I want to build.
```

![RaySeed UE5-Style Prototype Arena](docs/screenshots/ue5_prototype_arena.png)
![RaySeed Noclip Starter Platform](docs/screenshots/starter_platform.png)

## What's New in `low-spec-hybrid` / Что нового в ветке `low-spec-hybrid`

### English Summary
- **GPU Multi-Bounce Path-Traced GI Probe Baker (`engine/shaders/gi_bake.comp`, `gi_probe.glsl`):**
  - Auto-fitted `16 × 8 × 16` (**2,048 probes**, **128 KB** total in `binding 19`) 3D L1 Spherical Harmonics + Chebyshev Visibility probe volume.
  - Progressively traces 64 multi-bounce PT rays per probe per pass (up to 16 passes = 1,024 PT rays/probe) with Fibonacci sphere sampling, backface inside-wall rejection, and Chebyshev distance moments to prevent light leaking.
  - **Instant `.rsgi` Disk Cache:** Save and auto-load baked probe volumes alongside any scene (`scene.rsgi`, 128 KB) with scene-hash validation — zero startup bake wait for players.
- **Hardware Rasterized G-Buffer (`gbuffer_raster.vert`, `gbuffer_raster.frag`):**
  - Full 6-MRT Vulkan graphics pipeline (`gAlbedoMetal`, `gNormalRough`, `gWorldPosDepth`, `gEmissiveCoat`, `gDepth`, `gMotionVec`) + `D32_SFLOAT` hardware depth buffer with early-Z.
  - Automatically tessellates `box`, `sphere`, `cylinder`, `glTF/GLB mesh`, and `infiniteGround` primitives — **zero primary SW-BVH rays per pixel** while staying pixel-for-pixel aligned with TAA jitter and motion vectors.
- **Ultra-Fast Hybrid Real-Time Shading (`engine/shaders/hybrid_shade.comp`):**
  - **0 GI rays per frame:** O(1) trilinear L1 SH probe lookup with normal/view bias and Chebyshev visibility weighting.
  - Direct Sun (with TAA-jittered soft penumbra shadows) + top-4 distance-culled local lights with GGX PBR specular.
  - Fast **6-tap Screen-Space Contact AO (SSAO)** for crisp corner and contact shadows.
  - Fast **16-step Screen-Space Reflections (SSR)** for smooth, metallic, and clearcoat surfaces with seamless fallback to baked directional SH probes and sky HDRI.
- **Built-In Low-Spec Resolution Scaling + CAS Sharpening (`postprocess.comp`):**
  - Works with zero external DLLs/SDKs (`Native AA 100%`, `Quality 67%`, `Balanced 59%`, `Performance 50%`) using bilinear reconstruction and lightweight 5-tap AMD-CAS-style Contrast-Adaptive Sharpening.
  - Skips writing 6 unused DLSS-RR/NRD guide buffers in `gbuffer.comp` when running compute fallback in Hybrid mode.
- **Live Toggle & Studio Controls (ImGui):**
  - Switch live between **`Baked PT + Hybrid`** and **`Pure Path Tracing`** (`F9` or Studio Controls), re-bake GI (`B`), save `.rsgi` cache, and toggle Hardware Raster G-Buffer / SSAO / SSR / Soft Sun / CAS in real time.

### Кратко на русском
- **GPU-запекание многоотскокового Path Tracing GI (`engine/shaders/gi_bake.comp`, `gi_probe.glsl`):**
  - 3D-сетка `16 × 8 × 16` (**2048 зондов**, всего **128 КБ** в `binding 19`), автоматически подгоняемая под сцену (`fitGiGridToScene`).
  - Прогрессивная трассировка путей (64 луча/зонд за проход × до 16 проходов = 1024 PT-луча/зонд) с проекцией в **L1 Spherical Harmonics**, отсечением зондов внутри стен и тестом **Chebyshev** против протечек света.
  - **Мгновенный кэш `.rsgi` на диске:** сохранение и автозагрузка запечённого света рядом со сценой (`scene.rsgi`, 128 КБ) с проверкой хэша сцены.
- **Аппаратная растеризация G-буфера (`gbuffer_raster.vert`, `gbuffer_raster.frag`):**
  - 6-MRT графический пайплайн Vulkan + аппаратный Z-буфер `D32_SFLOAT` (early-Z) с автоматической тесселяцией всех примитивов (`box`, `sphere`, `cylinder`, `glTF/GLB mesh`, `infiniteGround`).
  - **0 первичных BVH-лучей на пиксель** при полном попиксельном совпадении с TAA-джиттером и векторами движения.
- **Быстрый гибридный рендер (`engine/shaders/hybrid_shade.comp`):**
  - **0 лучей на GI в кадре** — трилинейная выборка запечённого PT GI из SH-зондов.
  - Прямой свет (солнце с мягкой полутенью через TAA + до 4 ближайших локальных источников с GGX PBR).
  - Быстрый **6-tap Screen-Space Contact AO (SSAO)** и **16-step Screen-Space Reflections (SSR)** с плавным фолбеком в направленные SH-зонды и HDRI-небо.
- **Встроенный апскейлинг + CAS-шарпенинг без внешних DLL:**
  - Пресеты разрешения (`Native AA 100%`, `Quality 67%`, `Balanced 59%`, `Performance 50%`) работают прямо со встроенным `TAA (Built-in)` и 5-tap CAS-шарпенингом в `postprocess.comp`.
- **Управление в Studio Controls (ImGui) и горячие клавиши:**
  - Мгновенное переключение **`Baked PT + Hybrid`** ↔ **`Pure Path Tracing`** (`F9`), перезапекание GI (`B`), сохранение `.rsgi` и отдельные тумблеры Raster G-Buffer / SSAO / SSR / Soft Sun / CAS.

## Quick Start / Быстрый старт
```bat
:: Run starter template (Baked PT + Hybrid by default) / Запустить стартовый шаблон
Run.bat

:: Run UE5-style prototype arena (uses cached scene.rsgi) / Запустить тестовую арену
Run.bat project/prototype_showcase/scene.json

:: Rebuild shaders, addons and engine / Пересобрать шейдеры, аддоны и движок
Build.bat

:: Export standalone shipping game / Экспортировать готовую игру в dist/
Export.bat project/prototype_showcase --zip
```

## Low-Spec CLI & HTTP API Options / Флаги CLI и HTTP API
```bash
# Default: Baked PT + Hybrid with Hardware Raster G-Buffer
./engine/bin/RaySeed --scene project/prototype_showcase/scene.json

# Ultra-weak PC preset (50% internal resolution + CAS sharpening + Raster G-Buffer)
./engine/bin/RaySeed --mode hybrid --raster-gbuffer 1 --aa-preset performance --scene project/prototype_showcase/scene.json

# Bake 16 passes (1024 PT rays/probe) and save scene.rsgi cache
./engine/bin/RaySeed --headless --sw --mode hybrid --bake-passes 16 --save-gi --frames 16 --scene project/prototype_showcase/scene.json

# Switch to Pure Path Tracing reference mode
./engine/bin/RaySeed --mode pathtrace --scene project/prototype_showcase/scene.json
```

**HTTP API (`http://127.0.0.1:7777`):**
- `POST /api/command` → `{"action":"setRenderMode","mode":"hybrid"}` (`"hybrid"` | `"pathtrace"`)
- `POST /api/command` → `{"action":"bakeGI","passes":16,"save":true}`
- `POST /api/command` → `{"action":"setHybridOptions","rasterGBuffer":true}`
- `GET /api/state` → includes `renderMode`, `rasterGBuffer`, `giBaked`, `giBakePassesDone`, `giBakeTargetPasses`, `giProbeCount`.

## Controls / Управление (Dev Build)
- **LMB / RMB / Esc:** lock / release mouse (захват / отпускание мыши)
- **WASD + Space/E + Ctrl/Q/C + Shift:** noclip flight | **Wheel:** speed
- **F11 / TAB:** Studio Controls (ImGui) | **H:** HUD | **Alt+Enter:** fullscreen | **F5:** hot-reload shaders
- **F9:** Toggle `Baked PT + Hybrid` ↔ `Pure Path Tracing` | **B:** Re-bake PT GI probes
- **F1–F4:** Upscaler preset | **F6:** Reflex | **F7:** Reconstruct | **F8:** SPP | **1–8:** AOVs

## Headless Linux Build & Benchmark / Сборка и замер на Linux
```bash
./engine/build_shaders.sh
./build.sh
./engine/bin/RaySeed --headless --sw --mode hybrid --raster-gbuffer 1 --aa-preset performance \
  --width 640 --height 360 --frames 4 --scene project/prototype_showcase/scene.json --out /tmp/frame.bmp
```

*Includes all `experimental` features: Three.js-style C ABI Addon System (`addons/`), glTF 2.0 / `.glb` meshes, Procedural Nishita Sky, 3D LUTs, Poly Haven PBR pack, 4-layer optional SDK pipeline (NRD / DLSS / FSR / XeSS / Reflex / Latewarp), and `Export.bat` standalone shipping builds.*
