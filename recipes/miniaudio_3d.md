# Recipe: 3D Spatial Audio via `miniaudio.h` (Addon)

Connect spatial 3D sound to RaySeed **without touching core engine files** using the stable C ABI (`engine/include/rayseed_api.h`).

## 1. Directory Layout
```
addons/audio_3d/
  addon.json
  miniaudio.h          # Single-header from https://miniaud.io (public domain / MIT-0)
  audio_3d.cpp
```

## 2. `addons/audio_3d/addon.json`
```json
{
  "id": "audio_3d",
  "version": "1.0.0",
  "api_version": 1,
  "enabled": true,
  "sources": ["audio_3d.cpp"],
  "shaders": []
}
```

## 3. Minimal `audio_3d.cpp`
```cpp
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#include "rayseed_api.h"
#include <cstdio>

struct AudioState {
    const RaySeedAPI* api = nullptr;
    ma_engine engine{};
    bool ready = false;
    float masterVolume = 0.8f;
};
static AudioState g_audio;

static void on_update(float dt, void*) {
    (void)dt;
    // Update listener position/orientation or emitter positions here
}

static void on_imgui(void*) {
    if (!g_audio.api) return;
    if (g_audio.api->ui_slider_float("Master Volume", &g_audio.masterVolume, 0.0f, 1.0f)) {
        if (g_audio.ready) ma_engine_set_volume(&g_audio.engine, g_audio.masterVolume);
    }
}

static int on_play_cmd(const char* args_json, char* out, size_t cap, void*) {
    (void)args_json;
    if (g_audio.ready) ma_engine_play_sound(&g_audio.engine, "project/sfx/click.wav", nullptr);
    std::snprintf(out, cap, "{\"ok\":true}");
    return 1;
}

extern "C" void rayseed_addon_audio_3d_init(const RaySeedAPI* api) {
    if (!api || api->api_version != RAYSEED_API_VERSION) return;
    g_audio.api = api;
    if (ma_engine_init(nullptr, &g_audio.engine) == MA_SUCCESS) {
        g_audio.ready = true;
        api->log("audio_3d: miniaudio engine initialized");
    }
    api->on_update(on_update, nullptr);
    api->on_imgui(on_imgui, nullptr);
    api->on_http_command("playSound", on_play_cmd, nullptr);
}
```

## 4. Configure in `scene.json`
```json
"addons": {
  "audio_3d": { "masterVolume": 0.75, "ambient": "project/sfx/wind.ogg" }
}
```
Run `Build.bat` — the addon is discovered, compiled into `engine/build/addons/audio_3d/`, and linked automatically.
