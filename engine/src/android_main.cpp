#include <android/asset_manager.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <unistd.h>
#include <sys/stat.h>

#include "scene.hpp"
#include "noclip_camera.hpp"
#include "hud_overlay.hpp"
#include "vk_renderer.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO,  "RaySeed", __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, "RaySeed", __VA_ARGS__)

namespace {

static const char* ASSET_VERSION_TAG = "rayseed_android_ddgi_v4";

static bool copyAssetFile(AAssetManager* mgr, const char* assetRelPath, const std::string& dstRoot) {
    AAsset* asset = AAssetManager_open(mgr, assetRelPath, AASSET_MODE_STREAMING);
    if (!asset) {
        ALOGE("Missing APK asset: %s", assetRelPath);
        return false;
    }
    std::string dstPath = dstRoot + "/" + assetRelPath;
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(dstPath).parent_path(), ec);
    std::ofstream out(dstPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        AAsset_close(asset);
        ALOGE("Failed to write extracted asset: %s", dstPath.c_str());
        return false;
    }
    char buf[32768];
    int rd = 0;
    while ((rd = AAsset_read(asset, buf, sizeof(buf))) > 0) {
        out.write(buf, rd);
    }
    AAsset_close(asset);
    return true;
}

static void extractAssetsIfNeeded(AAssetManager* mgr, const std::string& dataDir) {
    if (!mgr || dataDir.empty()) return;
    std::string stampPath = dataDir + "/.rayseed_assets_ver";
    {
        std::ifstream in(stampPath);
        std::string ver;
        if (in.is_open() && std::getline(in, ver) && ver == ASSET_VERSION_TAG) {
            return;
        }
    }

    static const char* kAssets[] = {
        "project/noclip_starter/scene.json",
        "engine/assets/sky/kloofendal_48d_partly_cloudy_puresky_2k.hdr",
        "engine/assets/fonts/JetBrainsMono-Medium.ttf",
        "engine/assets/fonts/JetBrainsMono-Regular.ttf",
        "engine/shaders/gbuffer.comp.spv",
        "engine/shaders/pathtrace.comp.spv",
        "engine/shaders/pt_denoise.comp.spv",
        "engine/shaders/nrd_composite.comp.spv",
        "engine/shaders/taa.comp.spv",
        "engine/shaders/auto_exposure.comp.spv",
        "engine/shaders/postprocess.comp.spv",
        "engine/shaders/latewarp.comp.spv",
        "engine/shaders/ddgi_trace.comp.spv",
        "engine/shaders/ddgi_update_irr.comp.spv",
        "engine/shaders/ddgi_update_depth.comp.spv",
        "engine/shaders/ddgi_shade.comp.spv",
        "engine/shaders/mobile_denoise.comp.spv",
        "engine/shaders/sgsr2_upscale.comp.spv",
        "engine/assets/luts/Neutral_33.cube",
        "engine/assets/luts/Kodak_2383_Warm_33.cube",
        "engine/assets/luts/Cinematic_TealOrange_33.cube",
        "engine/assets/luts/Nordic_Cool_33.cube",
        "engine/shaders/rt/gbuffer.comp.spv",
        "engine/shaders/rt/pathtrace.comp.spv",
        "engine/shaders/rt/pt_denoise.comp.spv",
        "engine/shaders/rt/nrd_composite.comp.spv",
        "engine/shaders/rt/taa.comp.spv",
        "engine/shaders/rt/auto_exposure.comp.spv",
        "engine/shaders/rt/postprocess.comp.spv",
        "engine/shaders/rt/latewarp.comp.spv",
        "engine/shaders/rt/ddgi_trace.comp.spv",
        "engine/shaders/rt/ddgi_update_irr.comp.spv",
        "engine/shaders/rt/ddgi_update_depth.comp.spv",
        "engine/shaders/rt/ddgi_shade.comp.spv",
        "engine/shaders/rt/mobile_denoise.comp.spv",
        "engine/shaders/rt/sgsr2_upscale.comp.spv",
    };

    ALOGI("Extracting RaySeed APK assets to %s ...", dataDir.c_str());
    for (const char* rel : kAssets) {
        copyAssetFile(mgr, rel, dataDir);
    }
    std::ofstream out(stampPath, std::ios::trunc);
    if (out.is_open()) out << ASSET_VERSION_TAG << "\n";
}

struct TouchControls {
    static constexpr int kSettingsRows = 10;

    int32_t joyPointerId  = -1;
    int32_t lookPointerId = -1;
    int32_t upPointerId   = -1;
    int32_t downPointerId = -1;

    float winW = 1280.0f;
    float winH = 720.0f;
    float dispW = 1280.0f;
    float dispH = 720.0f;

    float joyRestX = 160.0f;
    float joyRestY = 540.0f;
    float joyBaseX = 160.0f;
    float joyBaseY = 540.0f;
    float joyKnobX = 160.0f;
    float joyKnobY = 540.0f;
    float joyRadius = 86.0f;

    float btnUpX = 1180.0f;
    float btnUpY = 440.0f;
    float btnDownX = 1180.0f;
    float btnDownY = 540.0f;
    float btnRadius = 38.0f;

    // Top-right Settings button & dropdown panel
    bool settingsOpen = false;
    int pendingSettingRow = -1;
    float btnSetX = 1136.0f;
    float btnSetY = 16.0f;
    float btnSetW = 122.0f;
    float btnSetH = 40.0f;

    float panelX = 916.0f;
    float panelY = 64.0f;
    float panelW = 342.0f;
    float panelRowH = 40.0f;
    float panelRowGap = 6.0f;

    float analogForward = 0.0f;
    float analogRight   = 0.0f;

    float lastLookX = 0.0f;
    float lastLookY = 0.0f;
    float pendingLookDx = 0.0f;
    float pendingLookDy = 0.0f;

    void updateLayout(float wW, float wH, float dW, float dH) {
        winW = std::max(1.0f, wW);
        winH = std::max(1.0f, wH);
        dispW = std::max(1.0f, dW);
        dispH = std::max(1.0f, dH);
        float minDim = std::min(dispW, dispH);
        joyRadius = std::clamp(minDim * 0.145f, 50.0f, 104.0f);
        btnRadius = std::clamp(minDim * 0.062f, 26.0f, 46.0f);

        joyRestX = joyRadius + std::max(28.0f, dispW * 0.045f);
        joyRestY = dispH - joyRadius - std::max(28.0f, dispH * 0.055f);
        if (joyPointerId == -1) {
            joyBaseX = joyRestX;
            joyBaseY = joyRestY;
            joyKnobX = joyRestX;
            joyKnobY = joyRestY;
        }
        btnUpX   = dispW - btnRadius - std::max(22.0f, dispW * 0.035f);
        btnDownX = btnUpX;
        btnDownY = dispH - btnRadius - std::max(32.0f, dispH * 0.055f);
        btnUpY   = btnDownY - btnRadius * 2.45f;

        // Top-right Settings button
        btnSetW = std::clamp(minDim * 0.21f, 112.0f, 136.0f);
        btnSetH = std::clamp(minDim * 0.068f, 36.0f, 44.0f);
        btnSetX = dispW - btnSetW - 18.0f;
        btnSetY = 16.0f;

        // Settings panel: fits both landscape & portrait comfortably
        panelW = std::min(340.0f, dispW - 32.0f);
        if (dispW < dispH) {
            panelX = (dispW - panelW) * 0.5f;
        } else {
            panelX = dispW - panelW - 18.0f;
        }
        panelY = btnSetY + btnSetH + 10.0f;
        float availH = std::max(220.0f, dispH - panelY - 18.0f);
        panelRowGap = 5.0f;
        float maxRowH = (availH - 24.0f - float(kSettingsRows - 1) * panelRowGap) / float(kSettingsRows);
        panelRowH = std::clamp(maxRowH, 28.0f, 44.0f);
    }

    bool hitCircle(float x, float y, float cx, float cy, float r) const {
        float dx = x - cx, dy = y - cy;
        return (dx * dx + dy * dy) <= (r * r);
    }

    bool hitRect(float x, float y, float rx, float ry, float rw, float rh, float pad = 0.0f) const {
        return x >= (rx - pad) && x <= (rx + rw + pad) && y >= (ry - pad) && y <= (ry + rh + pad);
    }

    void toHudCoords(float rawX, float rawY, float& hx, float& hy) const {
        hx = rawX * (dispW / winW);
        hy = rawY * (dispH / winH);
    }

    void resetAll() {
        joyPointerId = lookPointerId = upPointerId = downPointerId = -1;
        analogForward = analogRight = 0.0f;
        joyBaseX = joyKnobX = joyRestX;
        joyBaseY = joyKnobY = joyRestY;
    }

    void handleMotion(AInputEvent* ev) {
        int32_t actionFull = AMotionEvent_getAction(ev);
        int32_t action = actionFull & AMOTION_EVENT_ACTION_MASK;
        int32_t actionIdx = (actionFull & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
        size_t count = AMotionEvent_getPointerCount(ev);

        if (action == AMOTION_EVENT_ACTION_DOWN || action == AMOTION_EVENT_ACTION_POINTER_DOWN) {
            if (size_t(actionIdx) < count) {
                int32_t pid = AMotionEvent_getPointerId(ev, actionIdx);
                float hx = 0.0f, hy = 0.0f;
                toHudCoords(AMotionEvent_getX(ev, actionIdx), AMotionEvent_getY(ev, actionIdx), hx, hy);

                // 1. Top-right Settings button always has top priority
                if (hitRect(hx, hy, btnSetX, btnSetY, btnSetW, btnSetH, 10.0f)) {
                    settingsOpen = !settingsOpen;
                    if (settingsOpen) resetAll();
                    return;
                }

                // 2. When Settings panel is open, route taps to rows or close on outside tap
                if (settingsOpen) {
                    float pad = 12.0f;
                    float ph = pad * 2.0f + float(kSettingsRows) * panelRowH + float(kSettingsRows - 1) * panelRowGap;
                    if (hitRect(hx, hy, panelX, panelY, panelW, ph, 4.0f)) {
                        for (int i = 0; i < kSettingsRows; ++i) {
                            float ry = panelY + pad + float(i) * (panelRowH + panelRowGap);
                            if (hitRect(hx, hy, panelX + pad, ry, panelW - pad * 2.0f, panelRowH, 2.0f)) {
                                pendingSettingRow = i;
                                return;
                            }
                        }
                        return;
                    } else {
                        settingsOpen = false;
                        return;
                    }
                }

                // 3. Normal flight & camera controls
                if (upPointerId == -1 && hitCircle(hx, hy, btnUpX, btnUpY, btnRadius * 1.35f)) {
                    upPointerId = pid;
                } else if (downPointerId == -1 && hitCircle(hx, hy, btnDownX, btnDownY, btnRadius * 1.35f)) {
                    downPointerId = pid;
                } else if (joyPointerId == -1 && hx < dispW * 0.45f) {
                    joyPointerId = pid;
                    joyBaseX = std::clamp(hx, joyRadius + 12.0f, dispW * 0.42f);
                    joyBaseY = std::clamp(hy, joyRadius + 12.0f, dispH - joyRadius - 12.0f);
                    joyKnobX = joyBaseX;
                    joyKnobY = joyBaseY;
                    analogForward = 0.0f;
                    analogRight   = 0.0f;
                } else if (lookPointerId == -1 && hx >= dispW * 0.42f) {
                    lookPointerId = pid;
                    lastLookX = hx;
                    lastLookY = hy;
                }
            }
        } else if (action == AMOTION_EVENT_ACTION_MOVE) {
            if (settingsOpen) return;
            for (size_t i = 0; i < count; ++i) {
                int32_t pid = AMotionEvent_getPointerId(ev, i);
                float hx = 0.0f, hy = 0.0f;
                toHudCoords(AMotionEvent_getX(ev, i), AMotionEvent_getY(ev, i), hx, hy);

                if (pid == joyPointerId) {
                    float dx = hx - joyBaseX;
                    float dy = hy - joyBaseY;
                    float dist = std::sqrt(dx * dx + dy * dy);
                    if (dist > joyRadius && dist > 1e-4f) {
                        dx = dx * (joyRadius / dist);
                        dy = dy * (joyRadius / dist);
                    }
                    joyKnobX = joyBaseX + dx;
                    joyKnobY = joyBaseY + dy;
                    analogRight   = std::clamp(dx / joyRadius, -1.0f, 1.0f);
                    analogForward = std::clamp(-dy / joyRadius, -1.0f, 1.0f);
                } else if (pid == lookPointerId) {
                    pendingLookDx += (hx - lastLookX);
                    pendingLookDy += (hy - lastLookY);
                    lastLookX = hx;
                    lastLookY = hy;
                }
            }
        } else if (action == AMOTION_EVENT_ACTION_UP || action == AMOTION_EVENT_ACTION_POINTER_UP || action == AMOTION_EVENT_ACTION_CANCEL) {
            if (action == AMOTION_EVENT_ACTION_CANCEL) {
                resetAll();
            } else if (size_t(actionIdx) < count) {
                int32_t pid = AMotionEvent_getPointerId(ev, actionIdx);
                if (pid == joyPointerId) {
                    joyPointerId = -1;
                    analogForward = 0.0f;
                    analogRight   = 0.0f;
                    joyBaseX = joyKnobX = joyRestX;
                    joyBaseY = joyKnobY = joyRestY;
                } else if (pid == lookPointerId) {
                    lookPointerId = -1;
                } else if (pid == upPointerId) {
                    upPointerId = -1;
                } else if (pid == downPointerId) {
                    downPointerId = -1;
                }
            }
        }
    }
};

struct MobileSettings {
    int resIdx = 2;       // 0=AUTO 120 (DRS), 1=720p, 2=960p, 3=1280p, 4=NATIVE
    int drsStep = 2;      // Dynamic Resolution tier: 0=640, 1=768, 2=960, 3=1120, 4=1280
    float drsCooldown = 3.5f;
    float drsMsAvg = 8.0f;
    int tonemapIdx = 0;   // 0=AgX, 1=ACES, 2=Khronos, 3=Reinhard
    int lutIdx = 0;       // 0=OFF, 1..N = bundled .cube LUTs
    bool volFog = true;   // Hillaire Aerial Perspective + Volumetric God Rays
    bool autoExp = true;  // Compute Histogram Auto-Exposure
    int speedIdx = 1;     // 0=3.5, 1=6.5, 2=12.0, 3=20.0
    int sensIdx = 1;      // 0=0.5x, 1=1.0x, 2=1.5x, 3=2.0x
    int fovIdx = 1;       // 0=60, 1=75, 2=90, 3=105
    int sunIdx = 0;       // 0=DAY, 1=NOON, 2=GOLDEN, 3=LOW
    bool showHud = true;
    int flashRow = -1;
    float flashTimer = 0.0f;

    uint32_t drsTierCap() const {
        static const uint32_t kTiers[5] = {640, 768, 960, 1120, 1280};
        return kTiers[std::clamp(drsStep, 0, 4)];
    }
    uint32_t currentRenderCap() const {
        if (resIdx == 0) return drsTierCap();
        static const uint32_t kCaps[4] = {720, 960, 1280, 0};
        return kCaps[(resIdx - 1) % 4];
    }
    const char* resName() const {
        static const char* kNames[5] = {"AUTO 120", "720p", "960p", "1280p", "NATIVE"};
        return kNames[resIdx % 5];
    }
    std::string lutLabel(const aether::VulkanRenderer& r) const {
        if (lutIdx <= 0 || lutIdx > int(r.lutFiles.size())) return "OFF";
        std::string fn = std::filesystem::path(r.lutFiles[lutIdx - 1]).stem().string();
        if (fn.find("Kodak") != std::string::npos) return "KODAK 2383";
        if (fn.find("TealOrange") != std::string::npos) return "TEAL-ORG";
        if (fn.find("Nordic") != std::string::npos) return "NORDIC";
        if (fn.find("Neutral") != std::string::npos) return "NEUTRAL";
        return fn.substr(0, 10);
    }
    const char* tonemapName() const {
        static const char* kNames[4] = {"AgX", "ACES", "KHRONOS", "REINHARD"};
        return kNames[tonemapIdx % 4];
    }
    float currentSpeed() const {
        static const float kVals[4] = {3.5f, 6.5f, 12.0f, 20.0f};
        return kVals[speedIdx % 4];
    }
    const char* speedName() const {
        static const char* kNames[4] = {"3.5 m/s", "6.5 m/s", "12 m/s", "20 m/s"};
        return kNames[speedIdx % 4];
    }
    float currentSens() const {
        static const float kVals[4] = {0.0024f, 0.0042f, 0.0064f, 0.0088f};
        return kVals[sensIdx % 4];
    }
    const char* sensName() const {
        static const char* kNames[4] = {"0.5x", "1.0x", "1.5x", "2.0x"};
        return kNames[sensIdx % 4];
    }
    float currentFov() const {
        static const float kVals[4] = {60.0f, 75.0f, 90.0f, 105.0f};
        return kVals[fovIdx % 4];
    }
    const char* fovName() const {
        static const char* kNames[4] = {"60 deg", "75 deg", "90 deg", "105 deg"};
        return kNames[fovIdx % 4];
    }
    const char* sunName() const {
        static const char* kNames[4] = {"DAY", "NOON", "GOLDEN", "LOW"};
        return kNames[sunIdx % 4];
    }
    void applySun(aether::Scene& scene) const {
        static const float kEl[4] = {24.0f, 62.0f, 12.0f, 6.0f};
        static const float kAz[4] = {-145.0f, -120.0f, -75.0f, 40.0f};
        scene.env.sunElevation = kEl[sunIdx % 4];
        scene.env.sunAzimuth   = kAz[sunIdx % 4];
        scene.env.updateSunDirFromAngles();
    }
};

struct AppRuntime {
    aether::Scene scene;
    aether::CameraDef initialCam{};
    aether::NoclipCamera cam;
    aether::Ps1Hud hud;
    aether::HudState hudState;
    aether::VulkanRenderer renderer;
    TouchControls touch;
    MobileSettings settings;

    bool rendererInitialized = false;
    bool hasWindow = false;
    bool focused = true;
    int32_t lastWinW = 0;
    int32_t lastWinH = 0;
};

static void syncWindowResize(AppRuntime* rt, ANativeWindow* win, bool forceRecreate) {
    if (!rt || !win || !rt->rendererInitialized) return;
    int32_t w = ANativeWindow_getWidth(win);
    int32_t h = ANativeWindow_getHeight(win);
    if (w < 64 || h < 64) return;
    if (forceRecreate || w != rt->lastWinW || h != rt->lastWinH) {
        ALOGI("Window resize/orientation change: %dx%d -> %dx%d", rt->lastWinW, rt->lastWinH, w, h);
        rt->lastWinW = w;
        rt->lastWinH = h;
        rt->touch.resetAll();
        rt->renderer.recreateAndroidSurface(win, &rt->hud);
        rt->touch.updateLayout(float(w), float(h), float(rt->renderer.displayW), float(rt->renderer.displayH));
    }
}

static int32_t handleInput(struct android_app* app, AInputEvent* event) {
    auto* rt = static_cast<AppRuntime*>(app->userData);
    if (!rt) return 0;
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION) {
        rt->touch.handleMotion(event);
        return 1;
    }
    return 0;
}

static void handleCmd(struct android_app* app, int32_t cmd) {
    auto* rt = static_cast<AppRuntime*>(app->userData);
    if (!rt) return;

    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            if (app->window != nullptr) {
                int32_t w = ANativeWindow_getWidth(app->window);
                int32_t h = ANativeWindow_getHeight(app->window);
                if (w < 64) w = 1280;
                if (h < 64) h = 720;
                rt->lastWinW = w;
                rt->lastWinH = h;
                ALOGI("APP_CMD_INIT_WINDOW: %dx%d", w, h);
                if (!rt->rendererInitialized) {
                    aether::RendererInitOptions opts{};
                    opts.mobileDdgi = true;
                    opts.headless = false;
                    opts.forceSwBvh = false;
                    if (rt->renderer.init(uint32_t(w), uint32_t(h), "engine/shaders", app->window, opts)) {
                        rt->rendererInitialized = true;
                        rt->hud.init(rt->renderer.displayW, rt->renderer.displayH, "engine/assets/fonts");
                        rt->touch.updateLayout(float(w), float(h), float(rt->renderer.displayW), float(rt->renderer.displayH));
                        ALOGI("RaySeed Vulkan initialized! GPU=%s | HW_RT=%d | display=%ux%u | render=%ux%u",
                              rt->renderer.gpuName.c_str(), rt->renderer.hwRtSupported ? 1 : 0,
                              rt->renderer.displayW, rt->renderer.displayH,
                              rt->renderer.renderW, rt->renderer.renderH);
                    } else {
                        ALOGE("Failed to initialize RaySeed VulkanRenderer on Android!");
                    }
                } else {
                    rt->renderer.recreateAndroidSurface(app->window, &rt->hud);
                    rt->touch.updateLayout(float(w), float(h), float(rt->renderer.displayW), float(rt->renderer.displayH));
                }
                rt->hasWindow = rt->rendererInitialized;
            }
            break;

        case APP_CMD_TERM_WINDOW:
            ALOGI("APP_CMD_TERM_WINDOW");
            rt->hasWindow = false;
            rt->touch.resetAll();
            if (rt->rendererInitialized) {
                rt->renderer.recreateAndroidSurface(nullptr, &rt->hud);
            }
            break;

        case APP_CMD_WINDOW_RESIZED:
        case APP_CMD_CONFIG_CHANGED:
        case APP_CMD_CONTENT_RECT_CHANGED:
            syncWindowResize(rt, app->window, cmd == APP_CMD_WINDOW_RESIZED);
            break;

        case APP_CMD_GAINED_FOCUS:
            rt->focused = true;
            break;

        case APP_CMD_LOST_FOCUS:
            rt->focused = false;
            rt->touch.resetAll();
            break;

        default:
            break;
    }
}

} // namespace

extern "C" void android_main(struct android_app* app) {
    ALOGI("RaySeed Android Mobile DDGI v2.0 (SGSR2 + ReSTIR + AgX) starting...");

    std::string dataDir = (app->activity && app->activity->internalDataPath)
                        ? std::string(app->activity->internalDataPath) : "/data/local/tmp";
    if (app->activity && app->activity->assetManager) {
        extractAssetsIfNeeded(app->activity->assetManager, dataDir);
    }
    chdir(dataDir.c_str());

    AppRuntime rt;
    std::string sceneErr;
    if (!rt.scene.loadFromFile("project/noclip_starter/scene.json", sceneErr)) {
        ALOGE("Failed to load project/noclip_starter/scene.json: %s", sceneErr.c_str());
    }
    rt.initialCam = rt.scene.camera;
    rt.cam.initFromScene(rt.scene.camera);
    rt.cam.moveSpeed = rt.settings.currentSpeed();
    rt.cam.mouseSens = rt.settings.currentSens();
    rt.cam.fovDeg    = rt.settings.currentFov();

    app->userData = &rt;
    app->onAppCmd = handleCmd;
    app->onInputEvent = handleInput;

    auto tStart = std::chrono::steady_clock::now();
    auto tPrev  = tStart;
    float fpsSmooth = 60.0f;

    while (!app->destroyRequested) {
        int events = 0;
        struct android_poll_source* source = nullptr;
        int timeoutMs = (rt.hasWindow && rt.focused) ? 0 : 16;
        while (ALooper_pollAll(timeoutMs, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(app, source);
            if (app->destroyRequested) break;
            timeoutMs = 0;
        }
        if (app->destroyRequested) break;

        if (!rt.hasWindow || !rt.rendererInitialized || !rt.focused) {
            continue;
        }

        // Catch orientation/size changes even if Android updates ANativeWindow slightly after CONFIG_CHANGED
        if (app->window) {
            syncWindowResize(&rt, app->window, rt.renderer.swapchainNeedsRecreate);
        }

        auto tNow = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(tNow - tPrev).count();
        tPrev = tNow;
        dt = std::clamp(dt, 0.001f, 0.1f);
        float elapsed = std::chrono::duration<float>(tNow - tStart).count();

        // Process Settings menu tap
        if (rt.touch.pendingSettingRow >= 0) {
            int row = rt.touch.pendingSettingRow;
            rt.touch.pendingSettingRow = -1;
            rt.settings.flashRow = row;
            rt.settings.flashTimer = 0.14f;
            switch (row) {
                case 0:
                    rt.settings.resIdx = (rt.settings.resIdx + 1) % 5;
                    rt.renderer.setMobileRenderMaxDim(rt.settings.currentRenderCap(), &rt.hud);
                    if (app->window) {
                        rt.touch.updateLayout(float(ANativeWindow_getWidth(app->window)),
                                              float(ANativeWindow_getHeight(app->window)),
                                              float(rt.renderer.displayW), float(rt.renderer.displayH));
                    }
                    break;
                case 1:
                    rt.settings.tonemapIdx = (rt.settings.tonemapIdx + 1) % 4;
                    rt.scene.env.toneMapMode = rt.settings.tonemapIdx;
                    rt.renderer.colorGrading.toneMapMode = static_cast<aether::ToneMapMode>(rt.settings.tonemapIdx);
                    break;
                case 2: {
                    int nLuts = int(rt.renderer.lutFiles.size()) + 1;
                    rt.settings.lutIdx = (rt.settings.lutIdx + 1) % std::max(nLuts, 1);
                    rt.renderer.loadLut3D(rt.settings.lutIdx);
                    break;
                }
                case 3:
                    rt.settings.volFog = !rt.settings.volFog;
                    rt.renderer.mobileFogEnabled = rt.settings.volFog;
                    break;
                case 4:
                    rt.settings.autoExp = !rt.settings.autoExp;
                    rt.renderer.colorGrading.autoExposure = rt.settings.autoExp;
                    break;
                case 5:
                    rt.settings.speedIdx = (rt.settings.speedIdx + 1) % 4;
                    rt.cam.moveSpeed = rt.settings.currentSpeed();
                    break;
                case 6:
                    rt.settings.sensIdx = (rt.settings.sensIdx + 1) % 4;
                    rt.cam.mouseSens = rt.settings.currentSens();
                    break;
                case 7:
                    rt.settings.sunIdx = (rt.settings.sunIdx + 1) % 4;
                    rt.settings.applySun(rt.scene);
                    break;
                case 8:
                    rt.settings.showHud = !rt.settings.showHud;
                    break;
                case 9:
                    rt.cam.initFromScene(rt.initialCam);
                    rt.cam.moveSpeed = rt.settings.currentSpeed();
                    rt.cam.mouseSens = rt.settings.currentSens();
                    rt.cam.fovDeg    = rt.settings.currentFov();
                    break;
                default:
                    break;
            }
        }
        if (rt.settings.flashTimer > 0.0f) {
            rt.settings.flashTimer -= dt;
            if (rt.settings.flashTimer <= 0.0f) rt.settings.flashRow = -1;
        }

        // Apply touch camera rotation
        if (std::abs(rt.touch.pendingLookDx) > 1e-4f || std::abs(rt.touch.pendingLookDy) > 1e-4f) {
            rt.cam.addMouseDelta(rt.touch.pendingLookDx, rt.touch.pendingLookDy);
            rt.touch.pendingLookDx = 0.0f;
            rt.touch.pendingLookDy = 0.0f;
        }

        // Apply virtual WASD joystick + UP/DN vertical flight
        aether::NoclipInput inp{};
        inp.analogForward = rt.touch.analogForward;
        inp.analogRight   = rt.touch.analogRight;
        inp.up            = (rt.touch.upPointerId != -1);
        inp.down          = (rt.touch.downPointerId != -1);
        rt.cam.update(dt, inp, rt.scene);

        // Dynamic Resolution Scaling (AUTO 120FPS target = 8.33 ms with hysteresis)
        float frameMs = dt * 1000.0f;
        rt.settings.drsMsAvg = rt.settings.drsMsAvg * 0.92f + frameMs * 0.08f;
        if (rt.settings.resIdx == 0) {
            rt.settings.drsCooldown -= dt;
            if (rt.settings.drsCooldown <= 0.0f) {
                int nextStep = rt.settings.drsStep;
                if (rt.settings.drsMsAvg > 10.5f && nextStep > 0) nextStep--;
                else if (rt.settings.drsMsAvg < 5.5f && nextStep < 4) nextStep++;
                if (nextStep != rt.settings.drsStep) {
                    rt.settings.drsStep = nextStep;
                    rt.settings.drsCooldown = 4.0f;
                    rt.renderer.setMobileRenderMaxDim(rt.settings.drsTierCap(), &rt.hud);
                    if (app->window) {
                        rt.touch.updateLayout(float(ANativeWindow_getWidth(app->window)),
                                              float(ANativeWindow_getHeight(app->window)),
                                              float(rt.renderer.displayW), float(rt.renderer.displayH));
                    }
                }
            }
        }

        // Update HUD, virtual joystick & Settings UI
        float instFps = (dt > 1e-4f) ? (1.0f / dt) : 60.0f;
        fpsSmooth = fpsSmooth * 0.90f + instFps * 0.10f;
        rt.hudState.fps = fpsSmooth;
        rt.hudState.frameMs = dt * 1000.0f;
        rt.hudState.moveSpeed = rt.cam.moveSpeed;
        rt.hudState.ptSpp = 1;
        rt.hudState.ptBounces = 2;
        rt.hudState.renderW = rt.renderer.renderW;
        rt.hudState.renderH = rt.renderer.renderH;
        rt.hudState.displayW = rt.renderer.displayW;
        rt.hudState.displayH = rt.renderer.displayH;
        rt.hudState.rtBackendStatus = rt.renderer.hwRtSupported ? "HW-RT" : "SW-BVH";
        rt.hudState.reconstructStatus = "DDGI2+SGSR2";
        rt.hudState.aaStatus = rt.settings.tonemapName();
        rt.hudState.fgStatus = "Off";
        rt.hudState.latencyStatus = "Off";
        rt.hudState.hudVisible = true;
        rt.hudState.showTelemetry = rt.settings.showHud;
        rt.hudState.touchControls = true;
        rt.hudState.joyActive = (rt.touch.joyPointerId != -1);
        rt.hudState.joyBaseX = rt.touch.joyBaseX;
        rt.hudState.joyBaseY = rt.touch.joyBaseY;
        rt.hudState.joyKnobX = rt.touch.joyKnobX;
        rt.hudState.joyKnobY = rt.touch.joyKnobY;
        rt.hudState.joyRadius = rt.touch.joyRadius;
        rt.hudState.btnUpActive = (rt.touch.upPointerId != -1);
        rt.hudState.btnDownActive = (rt.touch.downPointerId != -1);
        rt.hudState.btnUpX = rt.touch.btnUpX;
        rt.hudState.btnUpY = rt.touch.btnUpY;
        rt.hudState.btnDownX = rt.touch.btnDownX;
        rt.hudState.btnDownY = rt.touch.btnDownY;
        rt.hudState.btnRadius = rt.touch.btnRadius;

        rt.hudState.settingsOpen = rt.touch.settingsOpen;
        rt.hudState.btnSetX = rt.touch.btnSetX;
        rt.hudState.btnSetY = rt.touch.btnSetY;
        rt.hudState.btnSetW = rt.touch.btnSetW;
        rt.hudState.btnSetH = rt.touch.btnSetH;
        rt.hudState.panelX = rt.touch.panelX;
        rt.hudState.panelY = rt.touch.panelY;
        rt.hudState.panelW = rt.touch.panelW;
        rt.hudState.panelRowH = rt.touch.panelRowH;
        rt.hudState.panelRowGap = rt.touch.panelRowGap;
        rt.hudState.settingsCount = TouchControls::kSettingsRows;
        rt.hudState.settingsFlashRow = rt.settings.flashRow;
        rt.hudState.settingsLabels[0] = "RENDER RES";   rt.hudState.settingsValues[0] = rt.settings.resName();
        rt.hudState.settingsLabels[1] = "TONEMAP";      rt.hudState.settingsValues[1] = rt.settings.tonemapName();
        rt.hudState.settingsLabels[2] = "3D LUT";       rt.hudState.settingsValues[2] = rt.settings.lutLabel(rt.renderer);
        rt.hudState.settingsLabels[3] = "VOL FOG";      rt.hudState.settingsValues[3] = rt.settings.volFog ? "ON" : "OFF";
        rt.hudState.settingsLabels[4] = "AUTO EXP";     rt.hudState.settingsValues[4] = rt.settings.autoExp ? "ON" : "OFF";
        rt.hudState.settingsLabels[5] = "MOVE SPEED";   rt.hudState.settingsValues[5] = rt.settings.speedName();
        rt.hudState.settingsLabels[6] = "SENSITIVITY";  rt.hudState.settingsValues[6] = rt.settings.sensName();
        rt.hudState.settingsLabels[7] = "SUN ANGLE";    rt.hudState.settingsValues[7] = rt.settings.sunName();
        rt.hudState.settingsLabels[8] = "FPS HUD";      rt.hudState.settingsValues[8] = rt.settings.showHud ? "ON" : "OFF";
        rt.hudState.settingsLabels[9] = "RESET CAMERA"; rt.hudState.settingsValues[9] = "TAP";
        rt.hud.render(rt.hudState);

        rt.renderer.renderFrame(rt.scene, &rt.hud, elapsed, false, false, dt, nullptr);
    }

    if (rt.rendererInitialized) {
        rt.renderer.shutdown();
    }
    ALOGI("RaySeed Android shutdown cleanly.");
}
