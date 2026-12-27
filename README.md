# RaySeed — Android Vulkan + HW Ray-Traced DDGI (`android-ddgi-mobile`)

> **IMPORTANT / ВАЖНО:** You are on the **`android-ddgi-mobile`** branch — the dedicated mobile Vulkan 1.2 + Hardware Ray Tracing (`VK_KHR_ray_query`) DDGI engine for Android (tuned for **Snapdragon / Adreno 840** with automatic SW-BVH fallback).
>
> - **Releases (Signed Android APK):** [Releases → `v2.0.1-android-ddgi`](https://github.com/Gl1ch5/RaySeed/releases/tag/v2.0.1-android-ddgi)
> - **Clone:** `git clone -b android-ddgi-mobile https://github.com/Gl1ch5/RaySeed.git`
> - **ZIP:** [android-ddgi-mobile.zip](https://github.com/Gl1ch5/RaySeed/archive/refs/heads/android-ddgi-mobile.zip)

**Real-time mobile Vulkan 1.2 Compute + Hardware Ray-Traced DDGI starter engine for Android (`arm64-v8a`).**  
*Отдельный мобильный движок на базе C++17, Vulkan 1.2 Compute и аппаратного рейтрейсинга (`VK_KHR_ray_query`, `VK_KHR_acceleration_structure`) с Ray-Traced DDGI v2, ReSTIR DI, SGSR 2 и сенсорным управлением для Android.*

---

## Architecture & Rendering Pipeline / Архитектура рендера

### 1. Reconstruction, Denoising & Upscaling / Реконструкция, денойзинг и апскейлинг
- **Motion Vectors + G-Buffer AOVs + Halton(2,3) Camera Jitter** (`engine/shaders/gbuffer.comp`) — subpixel jitter, linear depth, world normals, roughness, and screen-space motion vectors.
- **Demodulated Split Diffuse/Specular Denoiser** (`engine/shaders/mobile_denoise.comp`) — albedo demodulation, separate temporal accumulation for Diffuse and Specular with YCoCg variance clamping, and edge-stopping À-Trous wavelet filtering at 1 spp.
- **Snapdragon Game Super Resolution 2 Compute (SGSR 2)** (`engine/shaders/sgsr2_upscale.comp`) — closest-depth motion-vector dilation, Lanczos-2 upsampling, 5-tap Catmull-Rom display-resolution history (`RGBA16F`), YCoCg clamping, and RCAS edge sharpening.
- **Spatiotemporal Blue Noise (STBN)** (`engine/shaders/common.glsl`) — replaces white-noise RNG for cleaner temporal convergence.

### 2. Advanced Ray-Traced Lighting (`VK_KHR_ray_query`) / Продвинутый свет и трассировка
- **NEE + MIS + Soft Ray-Traced Sun Shadows** — explicit STBN-jittered sun disk shadow rays combined with BRDF sampling.
- **ReSTIR DI** (`engine/shaders/ddgi_shade.comp`) — Weighted Reservoir Sampling + 8×8 shared-memory spatial reuse (3 taps) to evaluate multiple dynamic lights at 1 shadow ray/pixel.
- **DDGI v2** (`engine/shaders/ddgi_trace.comp`, `engine/shaders/ddgi_common.glsl`) — real-time irradiance probe grid with **Probe Relocation**, **Probe Classification**, and tightened Chebyshev visibility to prevent light leaking and preserve rich color bleeding.
- **PBR Materials** — VNDF GGX Importance Sampling + Kulla-Conty Multiscattering, **Clear Coat** lacquer layer, **Anisotropic** brushed metal highlights, dielectric refraction (glass IOR 1.52, water IOR 1.333), and short-ray **RTAO** contact shadows.

### 3. Sky, Atmosphere & Volumetric Light / Небо, атмосфера и объёмный свет
- **HDRI Environment Importance Sampling** using Poly Haven HDR skies from `engine/assets/sky/`.
- **Analytic Aerial Perspective (Rayleigh + Mie)** + **Volumetric Fog / God Rays** (4-step STBN-jittered single-scattering ray march with shadow rays).

### 4. Post-Processing & Physical Camera / Постобработка и камера
- **Tonemapping:** **AgX** (default), **ACES**, **Khronos PBR Neutral**, and **Reinhard** (`engine/shaders/postprocess.comp`).
- **Bundled `.cube` 3D LUTs** (`engine/assets/luts/`): `Neutral_33`, `Kodak_2383_Warm_33`, `Cinematic_TealOrange_33`, `Nordic_Cool_33` sampled via Vulkan hardware 3D textures.
- **Compute Histogram Auto-Exposure** (`engine/shaders/auto_exposure.comp`), physical **Dual-Ring Soft-Knee PBR Bloom**, subtle **Chromatic Aberration**, **Vignette**, and **Blue-Noise Triangular Dithering**.

### 5. Adreno 840 Low-Level Optimizations / Оптимизации под Adreno 840
- **FP16 (`mediump`) ALU math** across DDGI, shading, denoiser, and SGSR 2 passes.
- **Ray Coherence Sorting** — 8×8 wave64 reflection direction octant binning in shared memory.
- **BVH Acceleration Flags** — `gl_RayFlagsTerminateOnFirstHitEXT` for shadow/RTAO rays and `VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR`.
- **Dynamic Resolution Scaling (`AUTO 120`)** — targets `8.33 ms` (120 FPS) with hysteresis across 5 render tiers (`640` → `1280`).

---

## Included Demo Scene / Демо-сцена: Вилла с бассейном

`project/noclip_starter/scene.json` ships with an architectural **Modern Villa + Swimming Pool** courtyard:
- Open villa doorway with an ajar oak door for flying directly inside in noclip mode.
- Panoramic tempered glass windows (IOR 1.52 refraction + Fresnel reflections) and slatted oak pergola casting volumetric **God Rays**.
- Terracotta bounce wall, warm interior LED bars, clear-coat crimson orb, and brushed-gold pedestal.
- Swimming pool with turquoise mosaic ceramic tiles, animated ripple water surface (IOR 1.333, Beer-Lambert absorption, underwater caustics), underwater cyan LEDs, chrome sphere, and 7 dynamic ReSTIR lights.

---

## Touch Controls & In-App Settings / Управление и настройки

- **Left virtual joystick:** WASD noclip flight (analog speed).
- **Right side drag:** Touch camera look (yaw / pitch).
- **Right `UP` / `DN` buttons:** Vertical fly up / down.
- **Auto-rotation:** Full portrait and landscape screen rotation support with automatic Vulkan swapchain & HUD layout adaptation.
- **Top `SETTINGS` button:** Opens the live in-app overlay menu:

| Setting | Options / Значения |
|---|---|
| `RENDER RES` | `AUTO 120` (DRS), `720p`, `960p`, `1280p`, `NATIVE` |
| `TONEMAP` | `AgX`, `ACES`, `KHRONOS`, `REINHARD` |
| `3D LUT` | `OFF`, `NEUTRAL`, `KODAK 2383`, `TEAL-ORG`, `NORDIC` |
| `VOL FOG` | `ON` / `OFF` (Aerial perspective + God Rays) |
| `AUTO EXP` | `ON` / `OFF` (Compute histogram auto-exposure) |
| `FLY SPEED` | `3.5`, `6.5`, `12.0`, `20.0` m/s |
| `LOOK SENS` | `0.5x`, `1.0x`, `1.5x`, `2.0x` |
| `CAMERA FOV` | `60°`, `75°`, `90°`, `105°` |
| `SUN ANGLE` | `DAY`, `NOON`, `GOLDEN`, `LOW` |
| `SHOW HUD` | `ON` / `OFF` |

---

## Building the Android APK / Сборка APK

### Prerequisites / Требования (Linux / WSL)
- Android NDK `r25c+` (`ANDROID_NDK_HOME`)
- Android SDK `android.jar` API 30+ (`ANDROID_SDK_ROOT`)
- `glslangValidator`, `spirv-val`, `aapt`, `zipalign`, `apksigner`

### Build Command / Команда сборки
```bash
export ANDROID_SDK_ROOT=/path/to/android_sdk
export ANDROID_NDK_HOME=/path/to/android_sdk/android-ndk-r25c

bash android/build_apk.sh ./RaySeed_Noclip_DDGI.apk
```

The script automatically:
1. Compiles and validates all 28 Vulkan 1.2 SPIR-V shaders (14 SW-BVH + 14 HW-RT `VK_KHR_ray_query`) via `engine/build_shaders.sh`.
2. Compiles `librayseed.so` (`aarch64-linux-android30`, C++17, `-O3`) from `engine/src/android_main.cpp`.
3. Bundles shaders, `scene.json`, HDRI sky, PBR textures, fonts, and `.cube` 3D LUTs into the APK, aligns with `zipalign`, and signs with `apksigner`.

---

## Key Android Files / Ключевые файлы ветки

- `engine/src/android_main.cpp` — `NativeActivity` entry point, touch controls, DRS loop, `SETTINGS` menu, asset extraction.
- `engine/src/vk_renderer.hpp` — Vulkan 1.2 Compute + HW-RT DDGI pipeline, swapchain rotation handling, descriptor management.
- `engine/shaders/ddgi_trace.comp`, `ddgi_shade.comp`, `ddgi_common.glsl` — DDGI v2, ReSTIR DI, NEE+MIS, volumetric fog, Ray Coherence Sorting.
- `engine/shaders/mobile_denoise.comp` — Demodulated temporal + À-Trous denoiser.
- `engine/shaders/sgsr2_upscale.comp` — SGSR 2 Compute temporal upscaler + RCAS.
- `engine/shaders/postprocess.comp` — AgX/ACES/Khronos tonemapping, 3D LUT, PBR Bloom, dithering.
- `android/AndroidManifest.xml`, `android/build_apk.sh` — Android manifest and one-command APK build script.
- `project/noclip_starter/scene.json` — Architectural Villa + Swimming Pool demo scene.
