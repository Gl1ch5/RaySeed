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
- **Per-Texel Multi-Bounce Baked Path-Traced Lightmap (`engine/shaders/lm_bake.comp`):**
  - Automatically UV2-unwraps and shelf-packs all static scene surfaces (`box` faces, `sphere`, `cylinder`, and active ground) into a **`512×512 RGBA16F` Lightmap Atlas (2 MB VRAM)** with 2 px seamless gutter dilation.
  - Bakes true multi-bounce indirect diffuse GI (vivid color bleeding, deep crevice occlusion, sky visibility, emissive bounce) directly per surface texel — **0 GI rays/frame at runtime** (single hardware bilinear lookup).
- **Per-Object & Anchor 360° Parallax-Corrected Baked Path-Traced Reflection Atlas (`engine/shaders/refl_bake.comp`):**
  - Assigns dedicated `128×128` 360° octahedral multi-bounce PT reflection tiles inside a **`512×512 RGBA16F` Atlas (4×4 = 16 tiles, 2 MB VRAM)** to reflective/glossy objects (automatically skipping `selfObjId` during ray tracing) plus scene-wide local anchors.
  - Stores `(radiance.rgb, firstHitDistance)` per texel so `hybrid_shade.comp` applies **2-step parallax correction** as the camera moves, blended seamlessly with **20-step SSR** — **0 reflection rays/frame at runtime**.
- **3D L1 SH Probe Volume Fallback (`engine/shaders/gi_bake.comp`, `gi_probe.glsl`):**
  - Auto-fitted `24 × 10 × 24` (**5,760 probes**, **368 KB**) 3D L1 Spherical Harmonics + Chebyshev Visibility volume for dynamic/moving objects and distant ground skirts.
  - **Instant `.rsgi` + `.rslm` Disk Cache:** Save and auto-load baked probes, lightmap, and reflection atlas alongside any scene with scene-hash validation — zero startup bake wait for players.
- **Hardware Rasterized G-Buffer (`gbuffer_raster.vert`, `gbuffer_raster.frag`):**
  - Full 7-MRT Vulkan graphics pipeline (`gAlbedoMetal`, `gNormalRough`, `gWorldPosDepth`, `gEmissiveCoat`, `gDepth`, `gMotionVec`, `gLightmapUv`) + `D32_SFLOAT` hardware depth buffer with early-Z — **0 primary rays per pixel**.
- **Ultra-Fast Hybrid Real-Time Shading (`engine/shaders/hybrid_shade.comp`):**
  - Combines O(1) Baked PT Lightmap + Baked Parallax-Corrected PT Reflections + 20-step SSR + subtle micro-contact SSAO + TAA-jittered soft sun shadows + top-4 local lights with GGX PBR specular.
- **Built-In Low-Spec Resolution Scaling + CAS Sharpening (`postprocess.comp`):**
  - Works with zero external DLLs/SDKs (`Native AA 100%`, `Quality 67%`, `Balanced 59%`, `Performance 50%`) using bilinear reconstruction and lightweight 5-tap AMD-CAS-style Contrast-Adaptive Sharpening.
  - Skips writing 6 unused DLSS-RR/NRD guide buffers in `gbuffer.comp` when running compute fallback in Hybrid mode.
- **Live Toggle & Studio Controls (ImGui):**
  - Switch live between **`Baked PT + Hybrid`** and **`Pure Path Tracing`** (`F9` or Studio Controls), re-bake GI (`B`), save `.rsgi` cache, and toggle Hardware Raster G-Buffer / SSAO / SSR / Soft Sun / CAS in real time.

### Кратко на русском
- **Попиксельный многоотскоковый Baked Path-Traced Lightmap (`engine/shaders/lm_bake.comp`):**
  - Автоматическая UV2-развёртка и упаковка (shelf-packing) всех статических поверхностей сцены (`box`, `sphere`, `cylinder` и активная земля) в **`512×512 RGBA16F` атлас (2 МБ VRAM)** с 2 px бесшовным отступом (gutter dilation).
  - Запекает честные многоотскоковые цветные переотражения (color bleeding), глубокие тени в щелях и видимость неба прямо в тексели — **0 GI-лучей в кадре** (1 аппаратная билинейная выборка).
- **По-объектный 360° атлас запечённых PT-отражений с параллаксом (`engine/shaders/refl_bake.comp`):**
  - Каждому отражающему/глянцевому объекту автоматически выделяется персональный `128×128` 360° октаэдральный тайл в **`512×512 RGBA16F` атласе (4×4 = 16 тайлов, 2 МБ VRAM)** — при запекании трассировщик пропускает `selfObjId` и честно просчитывает окружающий мир через Path Tracing, сохраняя `(radiance.rgb, firstHitDistance)`.
  - При движении камеры `hybrid_shade.comp` применяет **2-ступенчатую параллакс-коррекцию** по глубине хита и смешивает результат с **20-step SSR** — **0 лучей отражений в кадре**.
- **3D-сетка L1 SH-зондов (`engine/shaders/gi_bake.comp`, `gi_probe.glsl`):**
  - Автоматически подгоняемый объём `24 × 10 × 24` (**5760 зондов**, **368 КБ**) как бесшовный фолбек для динамических/движущихся объектов и дальней земли.
  - **Мгновенный кэш `.rsgi` + `.rslm` на диске:** сохранение и автозагрузка зондов, лайтмапа и атласа отражений с проверкой хэша сцены.
- **Аппаратная растеризация G-буфера (`gbuffer_raster.vert`, `gbuffer_raster.frag`):**
  - 7-MRT графический пайплайн Vulkan (`gLightmapUv` 7-м таргетом) + аппаратный Z-буфер `D32_SFLOAT` — **0 первичных лучей на пиксель**.
- **Быстрый гибридный рендер (`engine/shaders/hybrid_shade.comp`):**
  - Сочетает O(1) Baked PT Lightmap + Baked Parallax-Corrected PT Reflections + 20-step SSR + мягкие тени солнца (TAA) + до 4 локальных источников с GGX PBR.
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
