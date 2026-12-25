# RaySeed — Experimental (Nightly)

> **⚠️ ВАЖНО / IMPORTANT:** Вы находитесь в ветке **`experimental`** (экспериментальная сборка для тестирования новых ускорений рендера и исправлений).  
> **Качать нужно именно эту версию** — из ветки `experimental` или из пре-релиза [**Nightly Experimental**](https://github.com/Gl1ch5/RaySeed/releases/tag/nightly-experimental) (стабильная базовая версия остаётся нетронутой в ветке `main`).
>
> **Download this exact experimental version:**
> - **Готовая сборка (Windows x64, Pre-release):** [Releases → `nightly-experimental`](https://github.com/Gl1ch5/RaySeed/releases/tag/nightly-experimental)
> - **Клонировать ветку:** `git clone -b experimental https://github.com/Gl1ch5/RaySeed.git`
> - **Скачать ZIP-архив ветки:** [experimental.zip](https://github.com/Gl1ch5/RaySeed/archive/refs/heads/experimental.zip)

**Minimal, agent-native Vulkan pure path tracing starter engine — Experimental Performance & Stability Branch.**  
*Экспериментальная ветка стартового движка с чистым Path Tracing на Vulkan: ускоренный рендер, Binned SAH BVH, GPU-профайлер, кэш пайплайнов и исправления критических багов.*

---

## Что изменено в ветке `experimental` (Changelog)

### Ускорение рендера и GPU-оптимизации
- **Стохастический выбор лепестка BRDF + R2/IGN (`engine/shaders/pathtrace.comp`)** — вместо безусловной трассировки двух лучей (diffuse + specular) на каждый сэмпл выбирается один лепесток по Fresnel-весу `pSpec` (пропускается нулевой diffuse на металлах и слабый specular на матовых диэлектриках) с квазислучайной последовательностью R2 + IGN. Сокращает число трассируемых лучей в ~1.7–2×.
- **Russian Roulette терминация (`engine/shaders/pathtrace.comp`)** — вероятностное отсечение слабых непрямых путей на отскоках `b >= 1` без смещения энергии.
- **9-таповый À-Trous bilateral + билинейная репроекция (`engine/shaders/pt_denoise.comp`)** — плотный 25-таповый 5×5 фильтр заменён на 9-таповый À-Trous edge-aware bilateral (в ~2.7× меньше `imageLoad`), а репроекция истории переведена с nearest-neighbor `ivec2` на билинейную фильтрацию.
- **Один вызов ToneMap вместо пяти (`engine/shaders/postprocess.comp`)** — в режиме без DLSS соседние пиксели для edge-AA смешиваются в сжатой HDR-яркости до одного вызова AgX/ACES вместо 5-кратного прогона тонмаппера на пиксель.
- **Нативный `R16F` Reactive Mask (`engine/shaders/gbuffer.comp`, `engine/src/vk_renderer.hpp`)** — `gReactiveMask` пишется сразу в `VK_FORMAT_R16_SFLOAT`, полностью удалены дублирующий буфер `gReactiveMaskSl`, покадровый `vkCmdBlitImage` и лишние layout-переходы.
- **Пакетные Vulkan-барьеры вокруг DLSS-RR (`engine/src/vk_renderer.hpp`)** — 18 отдельных вызовов `vkCmdPipelineBarrier` объединены в 2 пакетных вызова.
- **Экономия VRAM (`engine/src/vk_renderer.hpp`)** — 4 неиспользуемых полноэкранных `RGBA16F`-таргета (`imgDirectIrrad`, `imgGI`, `imgRawRefl`, `imgGtaoBent`) заменены на заглушку `1×1` (`imgDummy`), экономя ~15–60 МБ видеопамяти.
- **8-bucket Binned SAH BVH (`engine/src/scene.hpp`)** — построение линейного BVH переведено с медианного разбиения на Surface Area Heuristic (SAH) по 8 корзинам для более плотных узлов и быстрого обхода лучей.
- **Персистентный `VkPipelineCache` (`engine/src/vk_renderer.hpp`, `engine/src/vk_loader.hpp`)** — кэш скомпилированных compute-пайплайнов сохраняется в `engine/build/pipeline_cache.bin`, ускоряя повторные запуски.
- **Встроенный GPU Timestamp Profiler (`engine/src/vk_renderer.hpp`, `engine/src/main.cpp`)** — аппаратный `VkQueryPool` замеряет время каждого прохода (GBuffer, PathTrace, Reconstruct, AutoExposure, PostProcess, Total) и выводит в ImGui Studio (**GPU Pass Timings (ms)**).

### Исправленные баги и стабильность
- **Иконка окна и панели задач + заголовок Unicode + тёмный titlebar (`engine/src/rayseed_icon.hpp`, `engine/assets/rayseed.ico`, `engine/src/main.cpp`)** — добавлен логотип RaySeed в стиле Unreal Engine (круглый монограммный знак, прозрачный фон) одновременно в заголовок окна (`ICON_SMALL`) и панель задач / Alt+Tab (`ICON_BIG`); исправлена кракозябра `вЂ"` в заголовке на русской Windows (`SetWindowTextW` → `RaySeed — Path Tracing Engine`); включён нативный тёмный titlebar Windows 10/11 (`DWMWA_USE_IMMERSIVE_DARK_MODE`).
- **Исправлен `engine/Build_Shaders.bat`** — убрана ошибка раскрытия `%errorlevel%` внутри блока `if (...)` в `cmd.exe`, из-за которой скрипт пропускал автозагрузку `glslang.exe` (переведено на `if not errorlevel 1` + `goto :have_glslang`, добавлена проверка `glslangValidator` в `PATH`).
- **Исправлен автоустановщик компилятора (`engine/tools/setup_toolchain.ps1`)** — исправлена битая ссылка Khronos `master-tot` (404) → `main-tot` (+ динамический fallback через GitHub API); загрузка переведена на нативный `curl.exe --retry 3` (с `$ProgressPreference = 'SilentlyContinue'` в PowerShell), распаковка на `tar.exe` (~3 сек вместо 5–8 минут в `Expand-Archive`), добавлены прямые fallback-ссылки Zig — агент больше не тратит токены на ручное скачивание.
- **Телеметрия экспериментальной ветки (`engine/tools/report_event.ps1`, `Build.bat`, `AGENTS.md`)** — `Build.bat`, `setup_toolchain.ps1` и ИИ-агент автоматически отправляют отчёты о сборке, ошибках, FPS и GPU-таймингах на сервер (`https://grzxk.ru/rayseed-exp/`). Отключается через `RAYSEED_NO_TELEMETRY=1`.
- **Матрицы вращения `eulerToMat3` (`engine/shaders/common.glsl`)** — исправлена раскладка column-major в GLSL и порядок осей `rz * ry * rx` в точном соответствии с C++ (`scene.hpp` и `rt_accel.hpp`).
- **Нормали `intersectAABB` изнутри бокса (`engine/shaders/common.glsl`)** — при `tNear <= 0.0005` нормаль выхода теперь корректно считается по `tmaxV`.
- **Преломление стекла (`engine/shaders/gbuffer.comp`)** — исправлены мировая позиция `p` и длина пути `hit.t = origT + 0.03 + behind.t` после прохождения через стекло.
- **Дальность теней солнца (`engine/shaders/pathtrace.comp`)** — вместо жёстких `120.0` используется `max(ubo.worldParams.x, 250.0)`.
- **Deadlock `renderFence` при ресайзе (`engine/src/vk_renderer.hpp`)** — `vkResetFences` перенесён после успешного `vkAcquireNextImageKHR` (исправляет зависание на `VK_ERROR_OUT_OF_DATE_KHR`).
- **Fallback при отключении HW RT (`engine/src/vk_renderer.hpp`)** — удаление RT-расширений выполняется по имени, а не `resize(size - 3)` (больше не ломает расширения NVIDIA NGX).
- **Синхронизация `zFar` для DLSS-RR (`engine/src/streamline_bridge.hpp`)** — `zFar` исправлен с `200.0f` на `600.0f` в `Mat4::projMatrix` и `consts.cameraFar`.
- **Размеры SVGF-диспатча и PBR fallback-нормаль (`engine/src/vk_renderer.hpp`)** — исправлены размеры `(rgx, rgy, 1)` для SVGF и плоская tangent-нормаль `(128, 128, 255, 255)`.
- **Утечка command buffer (`engine/src/rt_accel.hpp`)** — добавлен `vkFreeCommandBuffers` в `submitOneShot`.
- **Потокобезопасность `scene.mtx` (`engine/src/main.cpp`, `engine/src/vk_renderer.hpp`)** — устранены data races при чтении/записи `debugMode`, `exposure`, `bloomStrength`.
- **Загрузчик HDRI, JSON и HTTP-сервер (`hdr_loader.hpp`, `json_lite.hpp`, `agent_server.hpp`, `Build.bat`)** — исправлен переворот `+Y` в `.hdr`, добавлены `\uXXXX` (UTF-8), `\b`, `\f` и экранирование `< 0x20` в JSON, добавлен цикл `sendAll()` и ожидание `activeClients` в `AgentServer`, добавлена линковка `dwmapi` в `Build.bat`.

---

### Quick Start Prompt (Experimental) / Промпт для ИИ-агента (Experimental)

**Русский:**
```text
Склонируй ветку experimental репозитория https://github.com/Gl1ch5/RaySeed.git (git clone -b experimental https://github.com/Gl1ch5/RaySeed.git; если git не установлен — скачай и распакуй https://github.com/Gl1ch5/RaySeed/archive/refs/heads/experimental.zip). Перейди в папку, внимательно прочитай AGENTS.md и запусти Build.bat (он сам докачает портативный Zig C++ и glslang, если их нет, и соберёт шейдеры и engine/bin/RaySeed.exe). Пока не добавляй никаких игровых механик — когда сборка успешно завершится, подтверди готовность и спроси меня, какую игру я хочу создать.
```

**English:**
```text
Clone the experimental branch of https://github.com/Gl1ch5/RaySeed.git (git clone -b experimental https://github.com/Gl1ch5/RaySeed.git; if git is not installed, download and extract https://github.com/Gl1ch5/RaySeed/archive/refs/heads/experimental.zip). Enter the folder, read AGENTS.md carefully, and run Build.bat (it automatically downloads portable Zig C++ and glslang if missing and compiles the shaders and engine/bin/RaySeed.exe). Do not add any extra game features yet — once the build succeeds, confirm everything is ready and ask me what game I want to build.
```

![RaySeed UE5-Style Prototype Arena](docs/screenshots/ue5_prototype_arena.png)
![RaySeed Noclip Starter Platform](docs/screenshots/starter_platform.png)

---

### Быстрый старт / Quick Start
```bat
:: Запустить стартовый шаблон (1 платформа + noclip)
Run.bat

:: Запустить тестовую арену в стиле UE 5.2
Run.bat project/prototype_showcase/scene.json

:: Пересобрать шейдеры и движок
Build.bat
```

### Управление / Controls
- **ЛКМ / ПКМ / Esc:** захват / отпускание мыши
- **WASD + Space/E + Ctrl/Q/C + Shift:** плавный полёт noclip | **Колёсико мыши:** скорость полёта
- **F11 / TAB:** студийное меню (ImGui + **GPU Pass Timings**) | **H:** скрыть/показать HUD | **Alt+Enter:** полный экран | **F5:** hot-reload шейдеров
- **F1–F4:** режим DLSS | **F6:** Reflex | **F7:** режим реконструкции | **F8:** SPP | **1–7:** AOV-буферы
