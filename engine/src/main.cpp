#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>

#ifndef RAYSEED_SHIPPING
#define AETHER_ENABLE_IMGUI
#include "agent_server.hpp"
#endif
#include "hud_overlay.hpp"
#include "rayseed_icon.hpp"
#include "noclip_camera.hpp"
#include "scene.hpp"
#include "addon_host.hpp"
#include "vk_renderer.hpp"
#include "../build/addons_registry.inc"
#ifdef AETHER_ENABLE_IMGUI
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace aether;

static bool g_keys[256] = {};
static bool g_mouseCaptured = false;
static bool g_imguiOpen = false;
static bool g_isFullscreen = false;
static WINDOWPLACEMENT g_windowedPlacement{sizeof(WINDOWPLACEMENT)};
static bool g_toggleFullscreen = false;
static bool g_resizePending = false;
static bool g_running = true;
static bool g_toggleHud = false;
static bool g_toggleImGui = false;
static bool g_reloadShaders = false;
static int  g_setDebugMode = -1;
static int  g_setDlssMode = -1;
static bool g_cycleReflex = false;
static bool g_cycleReconstruct = false;
static bool g_cycleSpp = false;
static float g_wheelDelta = 0.0f;

static void setMouseCapture(HWND hwnd, bool cap) {
    if (cap == g_mouseCaptured) return;
    g_mouseCaptured = cap;
    if (cap) {
        ShowCursor(FALSE);
        RECT rc; GetClientRect(hwnd, &rc);
        POINT c{(rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2};
        ClientToScreen(hwnd, &c);
        SetCursorPos(c.x, c.y);
        SetCapture(hwnd);
    } else {
        ReleaseCapture();
        ShowCursor(TRUE);
    }
}

static void toggleFullscreen(HWND hwnd) {
    DWORD style = DWORD(GetWindowLongA(hwnd, GWL_STYLE));
    if (!g_isFullscreen) {
        GetWindowPlacement(hwnd, &g_windowedPlacement);
        HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(MONITORINFO)};
        if (GetMonitorInfoA(mon, &mi)) {
            SetWindowLongA(hwnd, GWL_STYLE, LONG((style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP | WS_VISIBLE));
            SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            g_isFullscreen = true;
        }
    } else {
        SetWindowLongA(hwnd, GWL_STYLE, LONG((style & ~WS_POPUP) | WS_OVERLAPPEDWINDOW | WS_VISIBLE));
        SetWindowPlacement(hwnd, &g_windowedPlacement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_isFullscreen = false;
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
#ifdef AETHER_ENABLE_IMGUI
    if (g_imguiOpen && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;
#endif
    switch (msg) {
        case WM_CLOSE:
        case WM_DESTROY:
            g_running = false; PostQuitMessage(0); return 0;
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED && LOWORD(lp) >= 64 && HIWORD(lp) >= 64) g_resizePending = true;
            return 0;
        case WM_SYSKEYDOWN:
            if (wp == VK_RETURN && (lp & (1 << 29))) { g_toggleFullscreen = true; return 0; }
            return DefWindowProcA(hwnd, msg, wp, lp);
        case WM_SYSCHAR:
            if (wp == VK_RETURN) return 0;
            return DefWindowProcA(hwnd, msg, wp, lp);
        case WM_KEYDOWN:
            if (wp < 256) g_keys[wp] = true;
#ifndef RAYSEED_SHIPPING
            if (wp == VK_F11 || wp == VK_TAB) { g_toggleImGui = true; return 0; }
#endif
            if (wp == VK_ESCAPE) {
                if (g_imguiOpen) g_toggleImGui = true;
                else if (g_mouseCaptured) setMouseCapture(hwnd, false);
                return 0;
            }
            if (g_imguiOpen) return 0;
#ifndef RAYSEED_SHIPPING
            if (wp == 'H') g_toggleHud = true;
            if (wp == VK_F5) g_reloadShaders = true;
            if (wp == VK_F1) g_setDlssMode = 0;
            if (wp == VK_F2) g_setDlssMode = 1;
            if (wp == VK_F3) g_setDlssMode = 2;
            if (wp == VK_F4) g_setDlssMode = 3;
            if (wp == VK_F6) g_cycleReflex = true;
            if (wp == VK_F7) g_cycleReconstruct = true;
            if (wp == VK_F8) g_cycleSpp = true;
            if (wp >= '1' && wp <= '8') g_setDebugMode = int(wp - '1');
#endif
            return 0;
        case WM_KEYUP:
            if (wp < 256) g_keys[wp] = false;
            return 0;
        case WM_MOUSEWHEEL:
            if (!g_imguiOpen) {
                short d = GET_WHEEL_DELTA_WPARAM(wp);
                if (d != 0) g_wheelDelta += (d > 0) ? 1.0f : -1.0f;
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (!g_imguiOpen && !g_mouseCaptured) setMouseCapture(hwnd, true);
            return 0;
        case WM_RBUTTONDOWN:
            if (!g_imguiOpen) setMouseCapture(hwnd, false);
            return 0;
        case WM_KILLFOCUS:
            setMouseCapture(hwnd, false);
            std::memset(g_keys, 0, sizeof(g_keys));
            return 0;
        default:
            return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

#ifdef AETHER_ENABLE_IMGUI
static void drawStudioImGui(VulkanRenderer& renderer, Scene& scene, NoclipCamera& cam, AddonHost& addonHost, float fps, float ms) {
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    ImGui::SetNextWindowPos(ImVec2(24, 96), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(384, 540), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Controls", &g_imguiOpen)) {
        ImGui::Text("%s", renderer.gpuName.c_str());
        ImGui::TextDisabled("%.0f fps  %.1f ms  %s", fps, ms, renderer.hwRtSupported ? "HW RT" : "SW BVH");
        ImGui::TextDisabled("(%.1f, %.1f, %.1f)  %.1f m/s",
                            cam.position.x, cam.position.y, cam.position.z, cam.moveSpeed);
        if (ImGui::Button(g_isFullscreen ? "Exit fullscreen" : "Enter fullscreen", ImVec2(-1, 0))) {
            g_toggleFullscreen = true;
        }
        ImGui::Separator();

        if (ImGui::CollapsingHeader("Path Tracing & DLSS RR", ImGuiTreeNodeFlags_DefaultOpen)) {
            const char* recItems[] = {"DLSS RR", "SVGF", "Raw PT"};
            int rec = int(renderer.reconstructMode);
            if (ImGui::Combo("Reconstruct", &rec, recItems, 3)) renderer.setReconstructMode(ReconstructMode(rec));

            const char* dlssItems[] = {"DLAA", "Quality", "Balanced", "Performance", "Ultra Perf"};
            int dl = int(renderer.sl.dlssMode);
            if (ImGui::Combo("DLSS Mode", &dl, dlssItems, 5)) renderer.setDlssMode(DlssMode(dl));

            int spp = renderer.ptSpp;
            if (ImGui::SliderInt("SPP", &spp, 1, 8)) renderer.setPtSpp(spp);
            int bnc = renderer.ptBounces;
            if (ImGui::SliderInt("Bounces", &bnc, 1, 4)) renderer.setPtBounces(bnc);

            const char* aovs[] = {"0: Beauty", "1: Indirect GI+Refl", "2: Spec Hit Dist", "3: Normals", "4: Albedo", "5: Roughness", "6: Depth", "7: Motion Vectors"};
            int dbg = 0;
            { std::lock_guard<std::mutex> lk(scene.mtx); dbg = scene.env.debugMode; }
            if (ImGui::Combo("AOV", &dbg, aovs, 8)) { std::lock_guard<std::mutex> lk(scene.mtx); scene.env.debugMode = dbg; }
        }
        if (renderer.gpuTimingsValid && ImGui::CollapsingHeader("GPU Pass Timings (ms)")) {
            ImGui::Text("GBuffer     : %5.2f ms", renderer.gpuMsGBuffer);
            ImGui::Text("PathTrace   : %5.2f ms", renderer.gpuMsPathTrace);
            ImGui::Text("Reconstruct : %5.2f ms", renderer.gpuMsReconstruct);
            ImGui::Text("AutoExposure: %5.2f ms", renderer.gpuMsAutoExp);
            ImGui::Text("PostProcess : %5.2f ms", renderer.gpuMsPost);
            ImGui::Text("Total GPU   : %5.2f ms", renderer.gpuMsTotal);
        }

        if (ImGui::CollapsingHeader("Lighting, Sky & World", ImGuiTreeNodeFlags_DefaultOpen)) {
            std::lock_guard<std::mutex> lk(scene.mtx);
            const char* skyModes[] = {"HDRI", "Procedural (Nishita)"};
            if (ImGui::Combo("Sky Mode", &scene.env.skyMode, skyModes, 2)) scene.resetHistory = true;
            if (scene.env.skyMode == 1) {
                bool angChanged = false;
                angChanged |= ImGui::SliderFloat("Sun Elevation", &scene.env.sunElevation, -5.0f, 89.0f, "%.1f deg");
                angChanged |= ImGui::SliderFloat("Sun Azimuth", &scene.env.sunAzimuth, -180.0f, 180.0f, "%.1f deg");
                if (ImGui::SliderFloat("Turbidity", &scene.env.turbidity, 1.0f, 10.0f, "%.2f")) scene.resetHistory = true;
                if (angChanged) { scene.env.updateSunDirFromAngles(); scene.resetHistory = true; }
            }
            ImGui::SliderFloat("Sun Intensity", &scene.env.sunIntensity, 0.0f, 12.0f, "%.2f");
            ImGui::SliderFloat("Sun Specular Scale", &scene.env.sunSpecScale, 0.0f, 3.0f, "%.2f");
            ImGui::SliderFloat("HDRI Exposure", &scene.env.hdriExposure, 0.1f, 4.0f, "%.2f");
            ImGui::SliderFloat("HDRI Yaw", &scene.env.hdriYaw, -3.14f, 3.14f, "%.2f");
            ImGui::SliderFloat("GI Strength", &scene.env.giStrength, 0.0f, 2.5f, "%.2f");
            ImGui::SliderFloat("Haze Density", &scene.env.hazeDensity, 0.0f, 0.015f, "%.4f");
            if (ImGui::Checkbox("Infinite Prototype Ground", &scene.env.infiniteGround)) scene.resetHistory = true;

            const char* protos[] = {"proto_light", "proto_dark", "proto_blue", "proto_orange", "proto_green", "proto_yellow"};
            int curP = 0;
            for (int i = 0; i < 6; ++i) if (scene.env.groundMaterial == protos[i]) curP = i;
            if (ImGui::Combo("Ground Prototype", &curP, protos, 6)) {
                scene.env.groundMaterial = protos[curP];
                // Also update starter platform material if present
                if (scene.materials.size() > 1 && scene.materials[1].name == "proto_platform") {
                    scene.materials[1].detail = protos[curP];
                    scene.dirty = true;
                }
                scene.resetHistory = true;
            }
        }

        if (ImGui::CollapsingHeader("Color Grading (Mini-ReShade)")) {
            const char* tms[] = {"AgX", "ACES Filmic", "Khronos PBR Neutral", "Reinhard"};
            int tm = int(renderer.colorGrading.toneMapMode);
            if (ImGui::Combo("Tone Mapper", &tm, tms, 4)) renderer.colorGrading.toneMapMode = ToneMapMode(tm);
            ImGui::SliderFloat("EV Comp", &renderer.colorGrading.manualEV, -4.0f, 4.0f, "%+.2f");
            {
                std::lock_guard<std::mutex> lk(scene.mtx);
                ImGui::SliderFloat("Exposure", &scene.env.exposure, 0.2f, 2.5f, "%.2f");
                ImGui::SliderFloat("Bloom", &scene.env.bloomStrength, 0.0f, 0.5f, "%.2f");
            }
            ImGui::Checkbox("Auto-Exposure", &renderer.colorGrading.autoExposure);
            static int curLutIdx = 0;
            std::vector<std::string> lutLabels;
            lutLabels.push_back("None");
            for (const auto& f : renderer.lutFiles) {
                size_t sl = f.find_last_of("/\\");
                lutLabels.push_back((sl != std::string::npos) ? f.substr(sl + 1) : f);
            }
            std::vector<const char*> lutPtrs;
            lutPtrs.reserve(lutLabels.size());
            for (const auto& lb : lutLabels) lutPtrs.push_back(lb.c_str());
            if (curLutIdx >= int(lutPtrs.size())) curLutIdx = 0;
            if (ImGui::Combo("Color LUT", &curLutIdx, lutPtrs.data(), int(lutPtrs.size()))) {
                renderer.loadLut3D(curLutIdx);
                std::lock_guard<std::mutex> lk(scene.mtx);
                scene.env.lutName = lutLabels[curLutIdx];
            }
            if (ImGui::SliderFloat("LUT Intensity", &renderer.colorGrading.lutIntensity, 0.0f, 1.0f, "%.2f")) {
                std::lock_guard<std::mutex> lk(scene.mtx);
                scene.env.lutIntensity = renderer.colorGrading.lutIntensity;
            }
        }

        if (ImGui::CollapsingHeader("Noclip Camera")) {
            ImGui::SliderFloat("Move Speed", &cam.moveSpeed, 1.0f, 80.0f, "%.1f m/s");
            ImGui::SliderFloat("FOV", &cam.fovDeg, 35.0f, 110.0f, "%.0f deg");
            if (ImGui::Button("Reload shaders", ImVec2(-1, 0))) g_reloadShaders = true;
        }
        if (addonHost.hasImguiHooks() && ImGui::CollapsingHeader("Addons", ImGuiTreeNodeFlags_DefaultOpen)) {
            addonHost.dispatchImgui();
        }
    }
    ImGui::End();
    ImGui::Render();
}
#endif

struct GameConfig {
    std::string name = "RaySeed";
    std::string windowTitle = "RaySeed - Path Tracing Engine";
    std::string scene;
    std::string icon;
    bool fullscreen = false;
};

static GameConfig loadGameConfig(const std::string& explicitScenePath) {
    GameConfig cfg;
#ifdef RAYSEED_GAME_TITLE
    cfg.windowTitle = RAYSEED_GAME_TITLE;
#endif
    std::vector<std::filesystem::path> candidates;
    if (!explicitScenePath.empty()) {
        std::filesystem::path sp(explicitScenePath);
        if (sp.has_parent_path()) candidates.push_back(sp.parent_path() / "game.json");
    }
    candidates.push_back("project/game.json");
    candidates.push_back("game.json");
    for (const auto& cp : candidates) {
        std::ifstream f(cp);
        if (!f.is_open()) continue;
        std::ostringstream ss; ss << f.rdbuf();
        Json root = Json::parse(ss.str());
        if (root.type == Json::Type::Object) {
            if (root.has("name"))        cfg.name        = root["name"].asStr(cfg.name);
            if (root.has("windowTitle")) cfg.windowTitle = root["windowTitle"].asStr(cfg.windowTitle);
            if (root.has("fullscreen"))  cfg.fullscreen  = root["fullscreen"].asBool(false);
            if (root.has("scene")) {
                std::string rel = root["scene"].asStr("");
                if (!rel.empty()) {
                    std::filesystem::path p = cp.parent_path() / rel;
                    cfg.scene = std::filesystem::exists(p) ? p.string() : rel;
                }
            }
            if (root.has("icon")) {
                std::string rel = root["icon"].asStr("");
                if (!rel.empty()) {
                    std::filesystem::path p = cp.parent_path() / rel;
                    cfg.icon = std::filesystem::exists(p) ? p.string() : rel;
                }
            }
            break;
        }
    }
    return cfg;
}

int main(int argc, char** argv) {
    std::string cliScene = (argc > 1) ? argv[1] : "";
    GameConfig gameCfg = loadGameConfig(cliScene);
    std::string scenePath = cliScene;
    if (scenePath.empty()) {
        if (!gameCfg.scene.empty() && std::filesystem::exists(gameCfg.scene)) scenePath = gameCfg.scene;
        else if (std::filesystem::exists("project/scene.json")) scenePath = "project/scene.json";
        else scenePath = "project/noclip_starter/scene.json";
    }

    HINSTANCE hInst = GetModuleHandleA(nullptr);
    WNDCLASSA wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "RaySeedWindow";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    RegisterClassA(&wc);

    const uint32_t initW = 1280, initH = 720;
    RECT rc{0, 0, LONG(initW), LONG(initH)};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, gameCfg.windowTitle.c_str(),
                                WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top,
                                nullptr, nullptr, hInst, nullptr);
    if (!hwnd) return 1;
    aether::applyCustomWindowChrome(hwnd, gameCfg.windowTitle.c_str(), gameCfg.icon.c_str());
    ShowWindow(hwnd, SW_SHOW);
    if (gameCfg.fullscreen) toggleFullscreen(hwnd);

    Scene scene;
    std::string err;
    if (!scene.loadFromFile(scenePath, err)) {
        std::cerr << "[RaySeed] Failed to load " << scenePath << ": " << err << "\n";
    }

    VulkanRenderer renderer;
    if (!renderer.init(initW, initH, "engine/shaders", hInst, hwnd)) {
        MessageBoxA(hwnd, "Failed to initialize Vulkan compute renderer.", gameCfg.windowTitle.c_str(), MB_ICONERROR);
        return 1;
    }

    AddonHost addonHost;
    addonHost.init(&scene, [&](const std::string& feat) -> bool {
        if (feat == "hw_rt") return renderer.hwRtSupported;
        if (feat == "dlss_rr") return renderer.sl.isDlssRRActive();
        if (feat == "reactive_mask") return true;
        if (feat == "procedural_sky") return true;
        if (feat == "gltf") return true;
        return false;
    });
    rayseed_init_all_addons(&addonHost.api);

    Ps1Hud hud;
    hud.init(renderer.displayW, renderer.displayH, "engine/assets/fonts");
    HudState hudState{};
#ifdef RAYSEED_SHIPPING
    hudState.hudVisible = false;
    hud.render(hudState);
#endif

    NoclipCamera cam;
    cam.initFromScene(scene.camera);

#ifndef RAYSEED_SHIPPING
    AgentServer server;
    server.addonHost = &addonHost;
    int port = 7777;
    if (const char* p = std::getenv("RAYSEED_PORT")) {
        int pv = std::atoi(p);
        if (pv > 1024 && pv < 65535) port = pv;
    }
    server.start(&scene, renderer.gpuName, port);
    server.hwRtSupported = renderer.hwRtSupported;
    server.dlssRRSupported = renderer.sl.dlssRRSupported;
    server.reflexSupported = renderer.sl.reflexSupported;

    std::cout << "=================================================================\n";
    std::cout << "  RAYSEED — Minimal Pure Path Tracing Starter Engine\n";
    std::cout << "  Scene      : " << scenePath << "\n";
    std::cout << "  GPU        : " << renderer.gpuName << "\n";
    std::cout << "  Backend    : " << (renderer.hwRtSupported ? "HARDWARE RT (VK_KHR_ray_query)" : "SW LINEAR BVH") << "\n";
    std::cout << "  Reconstruct: " << reconstructModeName(renderer.reconstructMode) << "\n";
    std::cout << "  Agent API  : http://127.0.0.1:" << port << "/api/state\n";
    std::cout << "  Controls   : LMB lock | WASD+Space/Ctrl fly | Shift fast | Wheel speed | F11 Studio | F5 Reload\n";
    std::cout << "=================================================================\n";
#endif

    auto tStart = std::chrono::steady_clock::now();
    auto tPrev = tStart;
    float fpsAccum = 0.0f, smoothFps = 60.0f, smoothMs = 16.6f, hudTimer = 1.0f;
    int fpsFrames = 0;
    uint32_t slFrameIdx = 1;
    MSG msg{};

    while (g_running) {
        renderer.sl.beginFrameReflex(slFrameIdx++);
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) g_running = false;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!g_running) break;

        if (g_toggleFullscreen) { g_toggleFullscreen = false; toggleFullscreen(hwnd); }
        if (g_resizePending || renderer.swapchainNeedsRecreate) {
            RECT cr{}; GetClientRect(hwnd, &cr);
            uint32_t cw = uint32_t(std::max(0L, cr.right - cr.left));
            uint32_t ch = uint32_t(std::max(0L, cr.bottom - cr.top));
            if (cw >= 64 && ch >= 64) { renderer.resizeDisplay(cw, ch, &hud); hudTimer = 1.0f; }
            g_resizePending = false;
        }

        auto tNow = std::chrono::steady_clock::now();
        float wallDt = std::max(std::chrono::duration<float>(tNow - tPrev).count(), 1e-6f);
        float simDt = std::clamp(wallDt, 0.001f, 0.05f);
        tPrev = tNow;
        float elapsed = std::chrono::duration<float>(tNow - tStart).count();

#ifndef RAYSEED_SHIPPING
        if (g_toggleImGui) {
            g_toggleImGui = false;
            g_imguiOpen = !g_imguiOpen;
            setMouseCapture(hwnd, !g_imguiOpen);
        }
        if (server.reloadShadersRequested.exchange(false) || g_reloadShaders) {
            g_reloadShaders = false; renderer.reloadShaders();
        }
        int reqDl = server.requestedDlssMode.exchange(-1);
        if (reqDl >= 0) g_setDlssMode = reqDl;
        int reqRf = server.requestedReflexMode.exchange(-1);
        if (reqRf >= 0) renderer.setReflexMode(ReflexMode(reqRf));
        int reqRc = server.requestedReconstructMode.exchange(-1);
        if (reqRc >= 0) renderer.setReconstructMode(ReconstructMode(reqRc));
        int reqSpp = server.requestedPtSpp.exchange(-1);
        if (reqSpp > 0) renderer.setPtSpp(reqSpp);
        int reqBnc = server.requestedPtBounces.exchange(-1);
        if (reqBnc > 0) renderer.setPtBounces(reqBnc);

        if (g_setDlssMode >= 0) { renderer.setDlssMode(DlssMode(g_setDlssMode)); g_setDlssMode = -1; }
        if (g_cycleReflex) { g_cycleReflex = false; renderer.setReflexMode(ReflexMode((int(renderer.sl.reflexMode) + 1) % 3)); }
        if (g_cycleReconstruct) { g_cycleReconstruct = false; renderer.setReconstructMode(ReconstructMode((int(renderer.reconstructMode) + 1) % 3)); }
        if (g_cycleSpp) {
            g_cycleSpp = false;
            static const int tbl[4] = {1, 2, 4, 8};
            int ci = 0; for (int i = 0; i < 4; ++i) if (tbl[i] == renderer.ptSpp) ci = i;
            renderer.setPtSpp(tbl[(ci + 1) % 4]);
        }
        if (g_setDebugMode >= 0) { std::lock_guard<std::mutex> lk(scene.mtx); scene.env.debugMode = g_setDebugMode; g_setDebugMode = -1; }
        if (g_toggleHud) { g_toggleHud = false; hudState.hudVisible = !hudState.hudVisible; hudTimer = 1.0f; }

        bool steppingActive = (server.stepFramesRemaining.load() > 0);
        if (steppingActive) {
            simDt = server.stepDt.load();
        }

        if (server.cameraOverridePending.exchange(false)) {
            cam.position = {server.camOverrideX.load(), server.camOverrideY.load(), server.camOverrideZ.load()};
            cam.yaw = server.camOverrideYaw.load();
            cam.pitch = server.camOverridePitch.load();
            if (server.camOverrideHasRoll.exchange(false)) cam.roll = server.camOverrideRoll.load();
            if (server.camOverrideHasFov.exchange(false)) {
                cam.fovDeg = server.camOverrideFov.load();
                cam.lastFovDeg = cam.fovDeg;
            }
            cam.velocity = {0, 0, 0};
        }
#endif

        if (std::abs(g_wheelDelta) > 0.0f) { cam.adjustSpeed(g_wheelDelta); g_wheelDelta = 0.0f; hudTimer = 1.0f; }

        if (g_mouseCaptured && !g_imguiOpen) {
            RECT cr; GetClientRect(hwnd, &cr);
            POINT c{(cr.right - cr.left) / 2, (cr.bottom - cr.top) / 2};
            POINT cur; GetCursorPos(&cur); ScreenToClient(hwnd, &cur);
            cam.addMouseDelta(float(cur.x - c.x), float(cur.y - c.y));
            POINT scr = c; ClientToScreen(hwnd, &scr);
            SetCursorPos(scr.x, scr.y);
        }

        NoclipInput ni{};
#ifndef RAYSEED_SHIPPING
        bool synKeys[256] = {};
        float synDx = 0.0f, synDy = 0.0f;
        server.consumeSyntheticInput(synKeys, synDx, synDy);
        if (std::abs(synDx) > 0.0f || std::abs(synDy) > 0.0f) {
            cam.addMouseDelta(synDx, synDy);
        }
#endif
        if (!g_imguiOpen) {
            ni.forward  = g_keys['W'];
            ni.backward = g_keys['S'];
            ni.left     = g_keys['A'];
            ni.right    = g_keys['D'];
            ni.up       = g_keys[VK_SPACE] || g_keys['E'];
            ni.down     = g_keys[VK_CONTROL] || g_keys['Q'] || g_keys['C'];
            ni.sprint   = g_keys[VK_SHIFT];
#ifndef RAYSEED_SHIPPING
            ni.forward  = ni.forward  || synKeys['W'];
            ni.backward = ni.backward || synKeys['S'];
            ni.left     = ni.left     || synKeys['A'];
            ni.right    = ni.right    || synKeys['D'];
            ni.up       = ni.up       || synKeys[VK_SPACE] || synKeys['E'];
            ni.down     = ni.down     || synKeys[VK_CONTROL] || synKeys['Q'] || synKeys['C'];
            ni.sprint   = ni.sprint   || synKeys[VK_SHIFT];
#endif
        }
        cam.update(simDt, ni, scene);
        addonHost.dispatchUpdate(simDt);

        bool drawImGui = false;
#ifdef AETHER_ENABLE_IMGUI
        drawImGui = (g_imguiOpen && renderer.imguiInitialized);
        if (drawImGui) drawStudioImGui(renderer, scene, cam, addonHost, smoothFps, smoothMs);
#endif

#ifndef RAYSEED_SHIPPING
        hudTimer += wallDt;
        if (hudTimer >= 0.065f) {
            hudTimer = 0.0f;
            hudState.fps = smoothFps;
            hudState.frameMs = smoothMs;
            hudState.moveSpeed = cam.moveSpeed;
            hudState.ptSpp = renderer.ptSpp;
            hudState.ptBounces = renderer.ptBounces;
            hudState.renderW = renderer.renderW;
            hudState.renderH = renderer.renderH;
            hudState.displayW = renderer.displayW;
            hudState.displayH = renderer.displayH;
            hudState.rtBackendStatus = renderer.hwRtSupported ? "HW RT" : "SW-BVH";
            hudState.reconstructStatus = (renderer.reconstructMode == ReconstructMode::DlssRR && !renderer.sl.isDlssRRActive())
                ? "SVGF" : reconstructModeName(renderer.reconstructMode);
            hudState.mouseCaptured = g_mouseCaptured;
            hud.render(hudState);
        }

        bool wantShot = server.screenshotRequested.exchange(false);
        uint64_t shotReqId = wantShot ? server.screenshotRequestId.load() : 0;
        int passOverride = wantShot ? server.screenshotPassOverride.load() : -1;
#else
        bool wantShot = false;
        int passOverride = -1;
#endif
        bool frameOk = false;
        {
            struct DebugModeGuard {
                Scene& sc;
                int oldVal = 0;
                bool active = false;
                ~DebugModeGuard() {
                    if (active) {
                        std::lock_guard<std::mutex> lk(sc.mtx);
                        sc.env.debugMode = oldVal;
                    }
                }
            } dbgGuard{scene, 0, false};

            if (wantShot && passOverride >= 0) {
                std::lock_guard<std::mutex> lk(scene.mtx);
                dbgGuard.oldVal = scene.env.debugMode;
                scene.env.debugMode = std::clamp(passOverride, 0, 7);
                dbgGuard.active = true;
            }
            frameOk = renderer.renderFrame(scene, &hud, elapsed, wantShot, drawImGui, simDt, &addonHost);
#ifndef RAYSEED_SHIPPING
            if (frameOk && wantShot) {
                std::vector<uint8_t> rgba(size_t(renderer.displayW) * renderer.displayH * 4);
                std::memcpy(rgba.data(), renderer.readbackBuf.mapped, rgba.size());
                server.deliverScreenshot(rgba, renderer.displayW, renderer.displayH, shotReqId);
            }
#endif
        }
        if (renderer.deviceLost) {
            std::cerr << "[RaySeed] Fatal VK_ERROR_DEVICE_LOST — exiting render loop.\n";
            g_running = false;
            break;
        }

#ifndef RAYSEED_SHIPPING
        if (frameOk) {
            server.frameId.fetch_add(1);
            if (steppingActive) {
                int rem = server.stepFramesRemaining.fetch_sub(1) - 1;
                if (rem <= 0) {
                    server.stepFramesRemaining.store(0);
                    server.stepCompletedId.store(server.stepRequestId.load());
                }
            }
        }
#endif

        fpsAccum += wallDt;
        if (frameOk) fpsFrames++;
        if (fpsAccum >= 0.35f) {
            if (fpsFrames > 0) {
                smoothFps = float(fpsFrames) / fpsAccum;
                smoothMs = 1000.0f / std::max(smoothFps, 1e-3f);
            } else {
                smoothFps = 0.0f;
                smoothMs = fpsAccum * 1000.0f;
            }
            fpsAccum = 0.0f; fpsFrames = 0;
#ifndef RAYSEED_SHIPPING
            server.currentFps = smoothFps;
            server.currentFrameMs = smoothMs;
            server.renderW = renderer.renderW;
            server.renderH = renderer.renderH;
            server.displayW = renderer.displayW;
            server.displayH = renderer.displayH;
            server.dlssMode = int(renderer.sl.dlssMode);
            server.reflexMode = int(renderer.sl.reflexMode);
            server.reconstructMode = int(renderer.reconstructMode);
            server.ptSpp = renderer.ptSpp;
            server.ptBounces = renderer.ptBounces;
            server.gpuTimingsValid  = renderer.gpuTimingsValid;
            server.gpuMsGBuffer     = renderer.gpuMsGBuffer;
            server.gpuMsPathTrace   = renderer.gpuMsPathTrace;
            server.gpuMsReconstruct = renderer.gpuMsReconstruct;
            server.gpuMsAutoExp     = renderer.gpuMsAutoExp;
            server.gpuMsPost        = renderer.gpuMsPost;
            server.gpuMsTotal       = renderer.gpuMsTotal;
#endif
        }
    }

#ifndef RAYSEED_SHIPPING
    server.stop();
#endif
    renderer.shutdown();
    return 0;
}
