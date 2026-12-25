# RaySeed

**Minimal, agent-native Vulkan pure path tracing starter engine.**  
*Минимальный стартовый движок с чистым Path Tracing на Vulkan, созданный специально для разработки любых игр с помощью ИИ-агентов.*

### Quick Start Prompt — Copy & Paste to Your AI Agent / Промпт для ИИ-агента (просто скопируй)

**English:**
```text
Clone https://github.com/Gl1ch5/RaySeed.git into a new folder called RaySeed (if git is not installed, download and extract https://github.com/Gl1ch5/RaySeed/archive/refs/heads/main.zip). Enter the folder, read AGENTS.md carefully, and run Build.bat (it automatically downloads portable Zig C++ and glslang if missing and compiles the shaders and engine/bin/RaySeed.exe). Do not add any extra game features yet — once the build succeeds, confirm everything is ready and ask me what game I want to build.
```

**Русский:**
```text
Склонируй https://github.com/Gl1ch5/RaySeed.git в новую папку RaySeed (если git не установлен — скачай и распакуй https://github.com/Gl1ch5/RaySeed/archive/refs/heads/main.zip). Перейди в папку, внимательно прочитай AGENTS.md и запусти Build.bat (он сам докачает портативный Zig C++ и glslang, если их нет, и соберёт шейдеры и engine/bin/RaySeed.exe). Пока не добавляй никаких игровых механик — когда сборка успешно завершится, подтверди готовность и спроси меня, какую игру я хочу создать.
```

![RaySeed UE5-Style Prototype Arena](docs/screenshots/ue5_prototype_arena.png)
![RaySeed Noclip Starter Platform](docs/screenshots/starter_platform.png)

---

## English

### What is RaySeed?
**RaySeed** is a tiny, clean, hackable Windows x64 **Pure Multi-Bounce Path Tracing** base designed for a simple workflow:

1. Download or clone the folder.
2. Start your AI coding agent inside the root folder (it reads [`AGENTS.md`](AGENTS.md) first).
3. Tell the agent what game to build — FPS, open world, racing, sandbox, horror, puzzle — it has **full control** over the C++17 source code, Vulkan compute shaders, and scene JSON with zero hardcoded gameplay bloat in the way.

### What's Inside
- **Clean separation:**
  - `engine/bin/` is git-ignored to keep the repository lightweight (run `Build.bat` to compile `RaySeed.exe`; optional NVIDIA Streamline/DLSS-RR DLLs drop into `engine/bin/`, otherwise the engine cleanly uses the built-in SVGF denoiser).
  - `project/` — your game workspace! Starts cleanly with:
    - `project/noclip_starter/` — strictly **1 clean UE5-style prototype platform** + free noclip fly camera in an HDR sky.
    - `project/prototype_showcase/` — UE5.2-inspired test arena showing all 6 prototype PBR colorways.
  - `AGENTS.md` — concise map for AI agents at the repo root.
- **UE5-Style Prototype PBR Pack:** 6 calm, minimalist solid colors (`proto_light`, `proto_dark`, `proto_blue`, `proto_orange`, `proto_green`, `proto_yellow`) featuring smooth matte panels and **razor-thin metallic 1.0 m hairline grid lines** that catch crisp sun specular glints and color reflections (procedural world-space triplanar in `engine/shaders/common.glsl` **plus** matching 1024×1024 PNG textures in `engine/assets/prototype/`).
- **Obsidian Mono v2.3 UI Standard:** strict monochrome (`S = 0%`) ImGui theme + **frameless pure-text HUD** rendered in bundled `JetBrains Mono` directly over the viewport with Anti-Slop rules (A1–A17) in [`docs/OBSIDIAN_MONO.md`](docs/OBSIDIAN_MONO.md).
- **Base Assets:** Poly Haven HDR sky (`engine/assets/sky/`), Poly Haven PBR pack (`engine/assets/pbr/`), and 4 filmic `.cube` LUTs (`engine/assets/luts/`).
- **Built-in Agent HTTP API** (`http://127.0.0.1:7777`, override with `RAYSEED_PORT`): inspect telemetry, spawn/move objects, swap cameras, hot-reload shaders, and grab live BMP screenshots (`/api/screenshot`).

### How It Works & Auto-Downloading Toolchain
Rebuilds stay fast and cheap for AI agents:
| Change | Command | Typical Time |
|---|---|---|
| Scene JSON / lights / objects | Edit `project/*/scene.json` or POST `/api/command` | **Instant** |
| Shaders / materials / sky | `engine\Build_Shaders.bat` + press `F5` | **~0.5 s** |
| Full C++ rebuild | `Build.bat` (ImGui `.obj`/`.o` cached) | **~1.5–6 s** |

You don't need to install Visual Studio or the Vulkan SDK: `Build.bat` checks `engine\tools\zig\zig.exe` → `zig` on `PATH` → MSVC 2022 BuildTools, and if nothing is installed it **automatically runs `engine\tools\setup_toolchain.ps1`** to download official portable **Zig C++** (from `ziglang.org`) and **`glslang.exe`** (from Khronos GitHub Releases).

### Quick Start
```bat
:: Launch the default noclip starter platform
Run.bat

:: Launch the UE5-style 6-color prototype arena
Run.bat project/prototype_showcase/scene.json

:: Rebuild shaders + engine binary
Build.bat
```

### Controls
- **LMB / RMB / Esc:** lock / release mouse
- **WASD + Space/E + Ctrl/Q/C + Shift:** smooth noclip flight | **Mouse Wheel:** flight speed
- **F11 / TAB:** Studio Controls (ImGui) | **H:** toggle HUD | **Alt+Enter:** fullscreen | **F5:** hot-reload shaders
- **F1–F4:** DLSS scale | **F6:** Reflex | **F7:** Reconstruct mode | **F8:** SPP | **1–7:** AOV views

---

## Русский

### Что такое RaySeed?
**RaySeed** — это компактная, чистая стартовая база на **Vulkan Pure Multi-Bounce Path Tracing** (Windows x64) с простым рабочим процессом:

1. Скачиваешь или клонируешь папку.
2. Запускаешь своего ИИ-агента прямо в корне (он сразу читает [`AGENTS.md`](AGENTS.md)).
3. Описываешь любую игру — шутер, открытый мир, гонки, песочницу, хоррор — агент получает **полный контроль** над исходниками C++17, Vulkan compute-шейдерами и сценами без захардкоженного мусора.

### Что внутри
- **Аккуратное разделение:**
  - `engine/bin/` — скомпилированный `RaySeed.exe` (в `.gitignore`, собирается через `Build.bat`; опциональные DLL NVIDIA Streamline/DLSS-RR кладутся рядом в `engine/bin/`, без них автоматически работает встроенный SVGF-денойзер).
  - `project/` — папка твоего игрового проекта! Сразу лежат:
    - `project/noclip_starter/` — **одна чистая платформа** в стиле UE5 + свободная noclip-камера в HDR-небе.
    - `project/prototype_showcase/` — тестовая арена в духе UE 5.2 со всеми 6 цветами прототип-материалов.
  - `AGENTS.md` — краткая карта проекта прямо в корне для ИИ-агента.
- **Прототип-пак в стиле Unreal Engine 5:** 6 чистых спокойных цветов (`proto_light`, `proto_dark`, `proto_blue`, `proto_orange`, `proto_green`, `proto_yellow`) — гладкая матовая заливка и **тончайшие металлические 1.0 м линии сетки**, которые мягко ловят блики солнца и отражают цветные объекты (процедурный triplanar PBR в `engine/shaders/common.glsl` + 1024×1024 PNG-текстуры в `engine/assets/prototype/`).
- **Стандарт интерфейса Obsidian Mono v2.3:** строгий монохром (`S = 0%`) в ImGui + **чистый текст HUD без рамок и фона** шрифтом `JetBrains Mono` прямо поверх сцены и правила анти-шума (A1–A17) в [`docs/OBSIDIAN_MONO.md`](docs/OBSIDIAN_MONO.md).
- **Базовые ассеты:** HDR-небо Poly Haven (`engine/assets/sky/`), PBR-пак Poly Haven (`engine/assets/pbr/`) и 4 кинематографичных `.cube` LUT (`engine/assets/luts/`).
- **Встроенный HTTP API для агентов** (`http://127.0.0.1:7777`, переопределяется через `RAYSEED_PORT`): состояние, спавн/удаление объектов, камера, hot-reload шейдеров и скриншоты (`/api/screenshot`).

### Как работает и авто-скачивание компиляторов
Пересборка сделана максимально быстрой и дешёвой для агента:
| Что изменили | Команда | Время |
|---|---|---|
| Сцена / свет / объекты | Правка `project/*/scene.json` или POST `/api/command` | **Мгновенно** |
| Шейдеры / материалы / небо | `engine\Build_Shaders.bat` + `F5` в окне | **~0.5 сек** |
| Полная пересборка C++ | `Build.bat` (ImGui закэширован в `.obj`/`.o`) | **~1.5–6 сек** |

Ставить Visual Studio или Vulkan SDK не обязательно: `Build.bat` проверяет `engine\tools\zig\zig.exe` → `zig` в `PATH` → MSVC 2022 BuildTools, а если компилятора нет — **автоматически запускает `engine\tools\setup_toolchain.ps1`**, скачивая портативный **Zig C++** (с `ziglang.org`) и **`glslang.exe`** (с релизов Khronos на GitHub).

### Быстрый старт
```bat
:: Запустить стартовый шаблон (1 платформа + noclip)
Run.bat

:: Запустить тестовую арену в стиле UE 5.2
Run.bat project/prototype_showcase/scene.json

:: Пересобрать шейдеры и движок
Build.bat
```

### Управление
- **ЛКМ / ПКМ / Esc:** захват / отпускание мыши
- **WASD + Space/E + Ctrl/Q/C + Shift:** плавный полёт noclip | **Колёсико мыши:** скорость полёта
- **F11 / TAB:** студийное меню (ImGui) | **H:** скрыть/показать HUD | **Alt+Enter:** полный экран | **F5:** hot-reload шейдеров
- **F1–F4:** режим DLSS | **F6:** Reflex | **F7:** режим реконструкции | **F8:** SPP | **1–7:** AOV-буферы

---

*Verified performance: **231–240 FPS (4.2–4.3 ms)** at 1280×720 (DLSS-RR Quality 853×480 → 1280×720) with Hardware RT (`VK_KHR_ray_query`) on RTX 3070 Laptop GPU.*
