# RaySeed Quick Scripts

Double-click any `.bat` file in this folder — no CLI flags needed.

## Setup & Build
- `Download_NRD.bat` — download prebuilt NVIDIA NRD 4.18.1 (`NRD.dll`, `NRD.lib`, `NRD.hlsli`) from GitHub Releases (no CMake/VS/dxc needed).
- `Build_with_NRD.bat` — download NRD if missing, compile shaders with `NRD.hlsli`, and build `RaySeed.exe` with `RAYSEED_ENABLE_NRD`.
- `Rebuild_Shaders.bat` — recompile all SW-BVH and HW-RT SPIR-V shaders only.

## Launch Scenes & Reconstructors
- `Run_Noclip_Starter.bat` — launch scene 1 (`project/noclip_starter/scene.json`).
- `Run_Prototype_Showcase.bat` — launch scene 2 (`project/prototype_showcase/scene.json`).
- `Run_NRD_REBLUR.bat` — launch with NVIDIA NRD REBLUR (drag & drop any `scene.json` onto the `.bat`, defaults to `prototype_showcase`).
- `Run_NRD_RELAX.bat` — launch with NVIDIA NRD RELAX.
- `Run_SVGF.bat` — launch with built-in SVGF denoiser.
- `Run_RAW.bat` — launch raw path tracing without denoiser.
- `Run_SW_BVH.bat` — force Software Linear BVH (`--sw`).

## Export & Headless
- `Export_Noclip_Starter.bat` — export standalone game to `dist\NoclipStarter`.
- `Export_Prototype_Showcase.bat` — export standalone game to `dist\PrototypeShowcase`.
- `Headless_Screenshot.bat` — render a 1280x720 offscreen screenshot to `dist\screenshot.bmp`.
