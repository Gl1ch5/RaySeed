# RaySeed Scripts (`scripts/windows/` & `scripts/linux/`)

All helper launchers, shader builders, headless runners, and SDK helper scripts are split cleanly by platform.
Все вспомогательные скрипты запуска, сборки шейдеров, headless-тестов и работы с SDK разделены по платформам.

## Build & Shaders / Сборка и шейдеры

| Purpose / Назначение | Windows (`scripts/windows/`) | Linux (`scripts/linux/`) |
|---|---|---|
| Build engine / Собрать движок | `..\..\Build.bat` | `build.sh` |
| Build with NVIDIA NRD / Сборка с NRD | `Build_with_NRD.bat` | `build_with_nrd.sh` |
| Build with ASan + UBSan / Сборка с санитайзерами | — | `build_sanitize.sh` |
| Rebuild SPIR-V shaders / Пересобрать шейдеры | `Rebuild_Shaders.bat` | `rebuild_shaders.sh` |
| Run headless test suite / Автотест headless | — | `test_headless.sh` |
| Install Ubuntu/Debian deps / Зависимости Ubuntu | — | `install_deps_ubuntu.sh` |

## Run Modes & Export / Режимы запуска и экспорт

| Purpose / Назначение | Windows (`scripts/windows/`) | Linux (`scripts/linux/`) |
|---|---|---|
| Run NRD REBLUR / Запуск NRD REBLUR | `Run_NRD_REBLUR.bat` | `run_nrd_reblur.sh` |
| Run NRD RELAX / Запуск NRD RELAX | `Run_NRD_RELAX.bat` | `run_nrd_relax.sh` |
| Run NRD + Built-in TAA / NRD + встроенный TAA | `Run_NRD_TAA.bat` | `run_nrd_taa.sh` |
| Run NRD + DLAA (DLSS-SR) / NRD + DLAA | `Run_NRD_DLAA.bat` | — |
| Run MFG Unlocker + DLSS-G (RTX 20/30/40/50) | `Run_MFG_Unlocker.bat` | — |
| Run SVGF / Запуск SVGF | `Run_SVGF.bat` | `run_svgf.sh` |
| Run Raw PT / Запуск без денойзера | `Run_RAW.bat` | `run_raw.sh` |
| Force SW Linear BVH / Программный BVH | `Run_SW_BVH.bat` | `run_sw_bvh.sh` |
| Headless screenshot / Headless-скриншот | `Headless_Screenshot.bat` | `headless_screenshot.sh` |
| Headless HTTP API server / Сервер API | — | `run_api_server.sh` |
| Run starter / showcase projects / Проекты | `Run_Noclip_Starter.bat`, `Run_Prototype_Showcase.bat` | — |
| Export standalone game / Экспорт игры | `Export_Noclip_Starter.bat`, `Export_Prototype_Showcase.bat` | — |

## Third-Party SDK Helpers / Скрипты обновления и установки SDK

On **Windows**, all precompiled runtimes (**NRD 4.18.1**, **Streamline v2.14.16**, **MFG Unlocker v1.8.2**, **AMD FidelityFX SDK v2.4.0**, **Intel XeSS v3.0.2**) are already bundled in `engine/bin/` and `engine/external/nrd/`. Use the scripts below to refresh/reinstall them on Windows or install them on Linux.  
На **Windows** все скомпилированные бинарники уже лежат в `engine/bin/` и `engine/external/nrd/`. Скрипты ниже нужны для их обновления/переустановки на Windows или установки на Linux.

| SDK | Windows (`scripts/windows/`) | Linux (`scripts/linux/`) |
|---|---|---|
| NVIDIA NRD 4.18.1 | `Download_NRD.bat` | `download_nrd.sh` |
| AMD FSR Vulkan | `Download_FSR.bat` | `download_fsr.sh` |
| Intel XeSS Vulkan | `Download_XeSS.bat` | `download_xess.sh` |
| Universal MFG Unlocker v1.8.2 (RTX 20/30 DLSS-G) | `Download_MFG_Unlocker.bat` | `download_mfg_unlocker.sh` |
| Remove MFG Unlocker | `Remove_MFG_Unlocker.bat` | `remove_mfg_unlocker.sh` |
| NVIDIA Reflex 2 / Latewarp check | `Setup_Reflex2.bat` | `setup_reflex2.sh` |
