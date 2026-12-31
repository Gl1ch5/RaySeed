#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#endif

#ifndef RAYSEED_SHIPPING
  #ifdef _WIN32
    #define AETHER_ENABLE_IMGUI
  #endif
  #include "agent_server.hpp"
#endif
#include "hud_overlay.hpp"
#include "event_input.hpp"
#include "html_ui.hpp"
#include "physics_world.hpp"
#include "audio_engine.hpp"
#include "rayseed_icon.hpp"
#include "noclip_camera.hpp"
#include "scene.hpp"
#include "addon_host.hpp"
#include "vk_renderer.hpp"
#include "../build/addons_registry.inc"
#if defined(_WIN32) && defined(AETHER_ENABLE_IMGUI)
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace aether;

static std::atomic<bool> g_running{true};
static std::string g_activeScenePath;
static bool g_mouseCaptured = false;
static bool g_imguiOpen = false;
static bool g_toggleHud = false;
#ifdef _WIN32
static bool g_keys[256] = {};
static bool g_isFullscreen = false;
static bool g_toggleFullscreen = false;
static bool g_resizePending = false;
static bool g_toggleImGui = false;
#endif
static bool g_reloadShaders = false;
static int  g_setDebugMode = -1;
static int  g_setDlssMode = -1;
static bool g_cycleReflex = false;
static bool g_cycleReconstruct = false;
static bool g_cycleSpp = false;
static float g_wheelDelta = 0.0f;
static bool  g_addonKeys[256] = {};
static bool  g_mouseButtons[3] = {};
static float g_mousePosX = 0.0f;
static float g_mousePosY = 0.0f;
static bool  g_uiClickPending = false;
static html_ui::HtmlUiDocument* g_htmlUiPtr = nullptr;
static float g_frameMouseDx = 0.0f;
static float g_frameMouseDy = 0.0f;

static void handleSignal(int) {
    g_running.store(false);
}

#ifdef _WIN32
static WINDOWPLACEMENT g_windowedPlacement{sizeof(WINDOWPLACEMENT)};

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
            g_running.store(false); PostQuitMessage(0); return 0;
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
        case WM_MOUSEMOVE:
            g_mousePosX = float(short(LOWORD(lp)));
            g_mousePosY = float(short(HIWORD(lp)));
            return 0;
        case WM_LBUTTONDOWN:
            g_mouseButtons[0] = true;
            g_mousePosX = float(short(LOWORD(lp)));
            g_mousePosY = float(short(HIWORD(lp)));
            if (!g_imguiOpen && !g_mouseCaptured) {
                g_uiClickPending = true;
                bool overUi = (g_htmlUiPtr && g_htmlUiPtr->hitTest(g_mousePosX, g_mousePosY));
                if (!overUi) setMouseCapture(hwnd, true);
            }
            return 0;
        case WM_LBUTTONUP:
            g_mouseButtons[0] = false;
            return 0;
        case WM_RBUTTONDOWN:
            g_mouseButtons[1] = true;
            if (!g_imguiOpen) setMouseCapture(hwnd, false);
            return 0;
        case WM_RBUTTONUP:
            g_mouseButtons[1] = false;
            return 0;
        case WM_MBUTTONDOWN:
            g_mouseButtons[2] = true;
            return 0;
        case WM_MBUTTONUP:
            g_mouseButtons[2] = false;
            return 0;
        case WM_KILLFOCUS:
            setMouseCapture(hwnd, false);
            std::memset(g_keys, 0, sizeof(g_keys));
            std::memset(g_mouseButtons, 0, sizeof(g_mouseButtons));
            return 0;
        default:
            return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

#ifdef AETHER_ENABLE_IMGUI
static void drawStudioImGui(VulkanRenderer& renderer, Scene& scene, NoclipCamera& cam, AddonHost& addonHost,
                            float baseFps, float genFps, float baseMs, float outMs) {
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    ImGui::SetNextWindowPos(ImVec2(24, 96), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(384, 580), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Studio Controls", &g_imguiOpen)) {
        ImGui::Text("%s", renderer.gpuName.c_str());
        FrameGenMode hdrEffFg = renderer.effectiveFrameGenMode();
        int hdrEffMult = renderer.effectiveFrameGenMult();
        if (hdrEffFg != FrameGenMode::Off && hdrEffMult > 1) {
            ImGui::TextDisabled("%.0f base -> %.0f gen fps  (%.1f / %.1f ms)  %s",
                                baseFps, genFps, baseMs, outMs, renderer.hwRtSupported ? "HW RT" : "SW BVH");
        } else {
            ImGui::TextDisabled("%.0f fps  %.1f ms  %s", baseFps, baseMs, renderer.hwRtSupported ? "HW RT" : "SW BVH");
        }
        ImGui::TextDisabled("(%.1f, %.1f, %.1f)  %.1f m/s",
                            cam.position.x, cam.position.y, cam.position.z, cam.moveSpeed);
        if (ImGui::Button(g_isFullscreen ? "Exit fullscreen" : "Enter fullscreen", ImVec2(-1, 0))) {
            g_toggleFullscreen = true;
        }
        ImGui::Separator();

        if (ImGui::CollapsingHeader("Path Tracing & Denoiser", ImGuiTreeNodeFlags_DefaultOpen)) {
            const char* recItems[] = {"Raw PT", "SVGF", "NRD REBLUR", "NRD RELAX", "DLSS RR"};
            int rec = int(renderer.reconstructMode);
            if (ImGui::Combo("Reconstruct", &rec, recItems, 5)) {
                renderer.setReconstructMode(ReconstructMode(rec));
            }
            if (renderer.reconstructMode == ReconstructMode::NrdReblur ||
                renderer.reconstructMode == ReconstructMode::NrdRelax) {
                if (ImGui::Checkbox("NRD Anti-Firefly", &renderer.nrd.settings.enableAntiFirefly)) {
                    renderer.nrdResetPending = true;
                }
                if (ImGui::SliderFloat("NRD Prepass Blur", &renderer.nrd.settings.prepassBlurRadius, 20.0f, 50.0f, "%.0f px")) {
                    renderer.nrdResetPending = true;
                }
                if (!renderer.isNrdSupported()) {
                    ImGui::TextDisabled("Effective: SVGF (NRD SDK not built)");
                }
            } else if (renderer.reconstructMode == ReconstructMode::DlssRR) {
                const char* dlssItems[] = {"DLAA", "Quality", "Balanced", "Performance", "Ultra Perf"};
                int dl = int(renderer.sl.dlssMode);
                if (ImGui::Combo("DLSS-RR Preset", &dl, dlssItems, 5)) renderer.setDlssMode(DlssMode(dl));
                if (!renderer.sl.isDlssRRActive()) {
                    ImGui::TextDisabled("Effective: SVGF (DLSS-RR unavailable)");
                }
            }

            ImGui::Separator();
            bool rrOwnsUpscale = (renderer.effectiveReconstructMode() == ReconstructMode::DlssRR);
            if (rrOwnsUpscale) {
                ImGui::BeginDisabled(true);
                int dummy = 0;
                const char* handledItems[] = {"Handled by DLSS-RR"};
                ImGui::Combo("Upscaler / AA", &dummy, handledItems, 1);
                ImGui::EndDisabled();
            } else {
                const char* upItems[] = {"Off", "TAA (Built-in)", "DLSS-SR / DLAA", "AMD FSR", "Intel XeSS"};
                int up = int(renderer.upscalerMode);
                if (ImGui::Combo("Upscaler / AA", &up, upItems, 5)) {
                    renderer.setUpscalerMode(UpscalerMode(up));
                }
                if (renderer.upscalerMode == UpscalerMode::DlssSR ||
                    renderer.upscalerMode == UpscalerMode::Fsr ||
                    renderer.upscalerMode == UpscalerMode::XeSS) {
                    const char* prItems[] = {"Native AA", "Quality", "Balanced", "Performance"};
                    int pr = int(renderer.upscalerPreset);
                    if (ImGui::Combo("AA Preset", &pr, prItems, 4)) {
                        renderer.setUpscalerPreset(UpscalerPreset(pr));
                    }
                }
                std::string uFb = renderer.upscalerFallbackReason();
                if (!uFb.empty()) {
                    ImGui::TextDisabled("Effective: %s (%s)", upscalerModeName(renderer.effectiveUpscalerMode()), uFb.c_str());
                }
            }

            const char* fgItems[] = {"Off", "DLSS-G", "FSR FG", "XeSS FG"};
            int fgIdx = int(renderer.frameGenMode);
            if (ImGui::Combo("Frame Gen", &fgIdx, fgItems, 4)) {
                renderer.setFrameGenMode(FrameGenMode(fgIdx));
            }
            if (renderer.frameGenMode == FrameGenMode::DlssG) {
                const char* multItems[] = {"2x", "3x", "4x", "6x"};
                int mIdx = (renderer.frameGenMult == 3) ? 1 : (renderer.frameGenMult == 4 ? 2 : (renderer.frameGenMult == 6 ? 3 : 0));
                if (ImGui::Combo("FG Multiplier", &mIdx, multItems, 4)) {
                    static const int multVals[4] = {2, 3, 4, 6};
                    renderer.setFrameGenMult(multVals[mIdx]);
                }
            }
            {
                FrameGenMode effFg = renderer.effectiveFrameGenMode();
                int effMult = renderer.effectiveFrameGenMult();
                if (effFg != FrameGenMode::Off && effMult > 1) {
                    ImGui::TextDisabled("FPS: %.0f base -> %.0f gen (%s %dx)",
                                        baseFps, genFps, frameGenModeName(effFg), effMult);
                }
                std::string fgFb = renderer.frameGenFallbackReason();
                if (!fgFb.empty()) {
                    ImGui::TextDisabled("Effective FG: %s (%s)", frameGenModeName(effFg), fgFb.c_str());
                }
            }
            {
                bool mfgAvail = renderer.sl.mfgUnlockerAvailable;
                ImGui::BeginDisabled(!mfgAvail);
                bool mfgEn = renderer.sl.mfgUnlockerEnabled;
                if (ImGui::Checkbox("MFG Unlocker (RTX 20/30 DLSS-G)", &mfgEn)) {
                    renderer.sl.mfgUnlockerEnabled = mfgEn;
                    StreamlineBridge::writeMfgUnlockerConfig(mfgEn);
                }
                ImGui::EndDisabled();
                if (!mfgAvail) {
                    ImGui::TextDisabled("MFGUnlocker.dll not found beside executable");
                } else if (renderer.sl.mfgUnlockerEnabled != renderer.sl.mfgUnlockerLoaded) {
                    ImGui::TextDisabled("Restart required to %s before Streamline", renderer.sl.mfgUnlockerEnabled ? "load" : "unload");
                    if (ImGui::Button("Apply & Restart RaySeed", ImVec2(-1, 0))) {
                        if (StreamlineBridge::relaunchSelfWithMfg(renderer.sl.mfgUnlockerEnabled, g_activeScenePath)) {
                            g_running = false;
                        }
                    }
                } else if (renderer.sl.mfgUnlockerLoaded) {
                    ImGui::TextDisabled("MFG Unlocker active (Backspace: MFG menu)");
                }
            }

            const char* latItems[] = {"Off", "NVIDIA Reflex", "AMD Anti-Lag 2", "Reflex 2 (Latewarp)"};
            int latIdx = int(renderer.latencyMode);
            if (ImGui::Combo("Low Latency", &latIdx, latItems, 4)) {
                renderer.setLatencyMode(LatencyMode(latIdx));
            }
            {
                if (renderer.latencyMode == LatencyMode::Reflex2Latewarp) {
                    ImGui::TextDisabled("Reflex 2 active: Reflex Boost + Frame Warp (%.2f deg)", renderer.lastLatewarpDeg);
                }
                std::string latFb = renderer.latencyFallbackReason();
                if (!latFb.empty()) {
                    ImGui::TextDisabled("Effective Latency: %s (%s)", renderer.effectiveLatencyModeName().c_str(), latFb.c_str());
                }
            }

            const char* lightModes[] = {
                "Path Tracing (Full RT)",
                "Hybrid RTX (Cyberpunk Raster + RT)",
                "Screen-Space (GTAO + SSR + SSGI)",
                "Raster Only (Direct + Sky)"
            };
            if (ImGui::Combo("Lighting Mode", &renderer.lightingMode, lightModes, 4)) {
                renderer.restirResetPending = true;
                renderer.dlssResetPending = true;
                renderer.nrdResetPending = true;
                renderer.taaResetPending = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Instant A/B comparison:\n0: Full multi-bounce Path Tracing (RT primary + bounces)\n1: Cyberpunk-style Hybrid RTX (Hardware Raster G-Buffer + selective 1-bounce RT)\n2: Screen-Space GTAO, SSR & SSGI (no RT bounces)\n3: Raster Direct + flat sky ambient/skybox only");
            }
            if (renderer.lightingMode == 1) {
                ImGui::Indent(12.0f);
                const char* hybridPresets[] = {
                    "Medium (RTAO + Sky)",
                    "Ultra (0.5 rpp 1-Bounce GI)",
                    "Psycho (1 rpp 1-Bounce GI)"
                };
                if (ImGui::Combo("Hybrid GI Preset", &renderer.hybridPreset, hybridPresets, 3)) {
                    renderer.dlssResetPending = true;
                    renderer.nrdResetPending = true;
                }
                if (ImGui::Checkbox("RT Shadows", &renderer.hybridRtShadows)) {
                    renderer.dlssResetPending = true;
                    renderer.nrdResetPending = true;
                }
                ImGui::SameLine();
                if (ImGui::Checkbox("RT Reflections", &renderer.hybridRtRefl)) {
                    renderer.dlssResetPending = true;
                    renderer.nrdResetPending = true;
                }
                if (renderer.hybridRtRefl) {
                    ImGui::SliderFloat("Refl Roughness Cutoff", &renderer.hybridRoughCutoff, 0.10f, 0.95f, "%.2f");
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("Surfaces smoother than this trace 1-bounce RT reflections; rougher surfaces use fast SSR/sky fallback.");
                    }
                }
                ImGui::Unindent(12.0f);
            }
            int spp = renderer.ptSpp;
            if (ImGui::SliderInt("SPP", &spp, 1, 8)) renderer.setPtSpp(spp);
            int bnc = renderer.ptBounces;
            if (ImGui::SliderInt("Bounces", &bnc, 1, 4)) renderer.setPtBounces(bnc);

            ImGui::Separator();
            if (ImGui::Checkbox("ReSTIR GI (RTXDI Reservoir)", &renderer.restirGiEnabled)) {
                renderer.restirResetPending = true;
                renderer.dlssResetPending = true;
                renderer.nrdResetPending = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("NVIDIA RTXDI-style secondary-hit reservoir resampling (position/normal/Lo/W/M/age,\nJacobian, visibility ray & DLSS-RR stochastic decorrelation). OFF by default for sharpest DLSS-RR/NRD.");
            }
            if (ImGui::Checkbox("ReSTIR DI (>4 Lights)", &renderer.restirDiEnabled)) {
                renderer.restirResetPending = true;
            }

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
            ImGui::Text("VRAM Alloc  : %5.1f MB", renderer.vramAllocatedMb());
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
        if (ImGui::CollapsingHeader("Scene Inspector")) {
            static int selIdx = 0;
            static std::string saveStatus;
            bool triggerSave = false;
            // Viewport click-to-pick when editor overlay is open and click is outside ImGui windows
            ImGuiIO& ioPick = ImGui::GetIO();
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ioPick.WantCaptureMouse &&
                renderer.displayW > 0 && renderer.displayH > 0) {
                float nx = (ioPick.MousePos.x / float(renderer.displayW)) * 2.0f - 1.0f;
                float ny = 1.0f - (ioPick.MousePos.y / float(renderer.displayH)) * 2.0f;
                float aspect = float(renderer.displayW) / float(renderer.displayH);
                float tanHalf = std::tan(cam.fovDeg * 0.5f * 3.14159265f / 180.0f);
                Vec3 fwd, right, up;
                cam.getBasis(fwd, right, up);
                Vec3 rd = normalize(fwd + right * (nx * aspect * tanHalf) + up * (ny * tanHalf));
                RaycastHit rh{};
                if (scene.raycast(cam.position, rd, 500.0f, 0xFFFFFFFFu, rh)) {
                    std::lock_guard<std::mutex> lk(scene.mtx);
                    for (int i = 0; i < int(scene.objects.size()); ++i) {
                        if (scene.objects[i].id == rh.objectId) { selIdx = i; break; }
                    }
                }
            }
            bool doUndo = false, doRedo = false;
            {
                std::lock_guard<std::mutex> lk(scene.mtx);
                int objCount = int(scene.objects.size());
                ImGui::Text("Objects: %d / %zu (click viewport to pick)", objCount, MAX_OBJECTS);
                static int gizmoMode = 0; // 0=Move, 1=Rotate, 2=Scale
                static int gizmoDragAxis = -1;
                static ImVec2 gizmoDragStart{0, 0};
                static Vec3 gizmoStartVal{0, 0, 0};
                if (ImGui::RadioButton("Move", gizmoMode == 0)) gizmoMode = 0;
                ImGui::SameLine();
                if (ImGui::RadioButton("Rotate", gizmoMode == 1)) gizmoMode = 1;
                ImGui::SameLine();
                if (ImGui::RadioButton("Scale", gizmoMode == 2)) gizmoMode = 2;
                if (ImGui::Button("Undo") || (ioPick.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z))) doUndo = true;
                ImGui::SameLine();
                if (ImGui::Button("Redo") || (ioPick.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y))) doRedo = true;
                if (objCount > 0) {
                    if (selIdx < 0 || selIdx >= objCount) selIdx = 0;
                    const char* curLabel = scene.objects[selIdx].name.c_str();
                    if (ImGui::BeginCombo("Object", curLabel)) {
                        for (int i = 0; i < objCount; ++i) {
                            bool isSel = (i == selIdx);
                            std::string itemLabel = scene.objects[i].name + "##obj_" + std::to_string(scene.objects[i].id);
                            if (ImGui::Selectable(itemLabel.c_str(), isSel)) selIdx = i;
                            if (isSel) ImGui::SetItemDefaultFocus();
                        }
                        ImGui::EndCombo();
                    }
                    auto& obj = scene.objects[selIdx];
                    if (!obj.sourceChunkPath.empty()) ImGui::Text("Chunk: %s", obj.sourceChunkPath.c_str());
                    if (!obj.prefabPath.empty())      ImGui::Text("Prefab: %s", obj.prefabPath.c_str());
                    bool changed = false;
                    if (ImGui::Checkbox("Visible", &obj.visible)) { changed = true; scene.resetHistory = true; }
                    float pos[3] = {obj.position.x, obj.position.y, obj.position.z};
                    float rot[3] = {obj.rotation.x, obj.rotation.y, obj.rotation.z};
                    float scl[3] = {obj.size.x, obj.size.y, obj.size.z};
                    if (ImGui::DragFloat3("Position", pos, 0.05f)) { obj.position = {pos[0], pos[1], pos[2]}; changed = true; }
                    if (ImGui::DragFloat3("Rotation", rot, 0.02f)) { obj.rotation = {rot[0], rot[1], rot[2]}; changed = true; }
                    if (ImGui::DragFloat3("Scale",    scl, 0.05f)) { obj.size     = {scl[0], scl[1], scl[2]}; changed = true; }
                    if (ImGui::DragFloat("Max Draw Dist", &obj.maxDrawDist, 1.0f, 0.0f, 2000.0f, "%.0f m")) { changed = true; }

                    // 3D Viewport Gizmo (projected X/Y/Z axis handles on background draw list)
                    if (renderer.displayW > 0 && renderer.displayH > 0) {
                        Vec3 fwd, right, up;
                        cam.getBasis(fwd, right, up);
                        float aspect = float(renderer.displayW) / float(renderer.displayH);
                        float tanHalf = std::tan(cam.fovDeg * 0.5f * 3.14159265f / 180.0f);
                        auto projectPt = [&](const Vec3& wp, ImVec2& outPt) -> bool {
                            Vec3 rel = wp - cam.position;
                            float z = dot(rel, fwd);
                            if (z <= 0.1f) return false;
                            float sx = dot(rel, right) / (z * aspect * tanHalf);
                            float sy = dot(rel, up) / (z * tanHalf);
                            outPt = ImVec2((sx * 0.5f + 0.5f) * float(renderer.displayW),
                                           (0.5f - sy * 0.5f) * float(renderer.displayH));
                            return true;
                        };
                        ImVec2 o2d{};
                        if (projectPt(obj.position, o2d)) {
                            ImDrawList* dl = ImGui::GetBackgroundDrawList();
                            float dist = std::max(1.0f, length(obj.position - cam.position));
                            float axisLen = dist * 0.16f;
                            Vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
                            ImU32 cols[3] = {IM_COL32(235, 70, 70, 240), IM_COL32(70, 225, 95, 240), IM_COL32(75, 140, 245, 240)};
                            ImVec2 mp = ioPick.MousePos;
                            for (int a = 0; a < 3; ++a) {
                                ImVec2 tip{};
                                if (!projectPt(obj.position + axes[a] * axisLen, tip)) continue;
                                dl->AddLine(o2d, tip, cols[a], gizmoDragAxis == a ? 4.0f : 2.5f);
                                dl->AddCircleFilled(tip, gizmoDragAxis == a ? 7.0f : 5.5f, cols[a]);
                                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ioPick.WantCaptureMouse && gizmoDragAxis < 0) {
                                    float dx = mp.x - tip.x, dy = mp.y - tip.y;
                                    if (dx * dx + dy * dy <= 169.0f) {
                                        scene.pushUndoLocked();
                                        gizmoDragAxis = a;
                                        gizmoDragStart = mp;
                                        gizmoStartVal = (gizmoMode == 0) ? obj.position : (gizmoMode == 1 ? obj.rotation : obj.size);
                                    }
                                }
                            }
                            if (gizmoDragAxis >= 0) {
                                if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                                    float deltaPx = (mp.x - gizmoDragStart.x) - (mp.y - gizmoDragStart.y);
                                    float step = deltaPx * (gizmoMode == 1 ? 0.01f : dist * 0.004f);
                                    Vec3 v = gizmoStartVal;
                                    if (gizmoDragAxis == 0) v.x += step;
                                    else if (gizmoDragAxis == 1) v.y += step;
                                    else v.z += step;
                                    if (gizmoMode == 0) obj.position = v;
                                    else if (gizmoMode == 1) obj.rotation = v;
                                    else obj.size = {std::max(0.05f, v.x), std::max(0.05f, v.y), std::max(0.05f, v.z)};
                                    changed = true;
                                } else {
                                    gizmoDragAxis = -1;
                                }
                            }
                        }
                    }
                    if (changed) { scene.dirty = true; scene.geometryDirty = true; }
                }
            }
            if (doUndo) scene.undo();
            if (doRedo) scene.redo();
            if (!g_activeScenePath.empty() && ImGui::Button("Save Scene", ImVec2(-1, 0))) {
                triggerSave = true;
            }
            if (triggerSave) {
                std::string serr;
                if (scene.saveToFile(g_activeScenePath, &serr)) saveStatus = "Saved: " + g_activeScenePath;
                else saveStatus = "Save failed: " + serr;
            }
            if (!saveStatus.empty()) {
                ImGui::TextUnformatted(saveStatus.c_str());
            }
        }
        if (addonHost.hasImguiHooks() && ImGui::CollapsingHeader("Addons", ImGuiTreeNodeFlags_DefaultOpen)) {
            addonHost.dispatchImgui();
        }
    }
    ImGui::End();
    ImGui::Render();
}
#endif
#endif // _WIN32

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
    {
        #define RAYSEED_STR_IMPL_(x) #x
        #define RAYSEED_STR_(x) RAYSEED_STR_IMPL_(x)
        std::string gt = RAYSEED_STR_(RAYSEED_GAME_TITLE);
        #undef RAYSEED_STR_
        #undef RAYSEED_STR_IMPL_
        if (gt.size() >= 2 && gt.front() == '"' && gt.back() == '"') gt = gt.substr(1, gt.size() - 2);
        if (!gt.empty()) cfg.windowTitle = gt;
    }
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

struct CliOptions {
    bool headless = false;
    uint32_t width = 0;
    uint32_t height = 0;
    int frames = 2;
    std::string outBmp;
    std::string scenePath;
    std::string reconstructOverride;
    std::string aaOverride;
    std::string aaPresetOverride;
    std::string fgOverride;
    int fgMultOverride = 0;
    std::string latencyOverride;
    bool forceSw = false;
    bool validation = false;
    bool paused = false;
    int mfgUnlockerOverride = -1; // -1=config, 0=off, 1=on
    bool showHelp = false;
};

static CliOptions parseCli(int argc, char** argv) {
    CliOptions o;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto needNext = [&](const char* flag) -> const char* {
            if (i + 1 < argc) return argv[++i];
            std::cerr << "[RaySeed] Missing value for " << flag << "\n";
            return nullptr;
        };
        if (a == "--headless") {
            o.headless = true;
        } else if (a == "--sw") {
            o.forceSw = true;
        } else if (a == "--validation") {
            o.validation = true;
        } else if (a == "--paused") {
            o.paused = true;
        } else if (a == "--mfg-unlocker") {
            o.mfgUnlockerOverride = 1;
        } else if (a == "--no-mfg-unlocker") {
            o.mfgUnlockerOverride = 0;
        } else if (a == "--help" || a == "-h") {
            o.showHelp = true;
        } else if (a == "--width") {
            if (const char* v = needNext("--width")) o.width = uint32_t(std::max(16, std::atoi(v)));
        } else if (a == "--height") {
            if (const char* v = needNext("--height")) o.height = uint32_t(std::max(16, std::atoi(v)));
        } else if (a == "--frames") {
            if (const char* v = needNext("--frames")) o.frames = std::max(0, std::atoi(v));
        } else if (a == "--out") {
            if (const char* v = needNext("--out")) o.outBmp = v;
        } else if (a == "--scene") {
            if (const char* v = needNext("--scene")) o.scenePath = v;
        } else if (a == "--reconstruct") {
            if (const char* v = needNext("--reconstruct")) o.reconstructOverride = v;
        } else if (a == "--aa") {
            if (const char* v = needNext("--aa")) o.aaOverride = v;
        } else if (a == "--aa-preset") {
            if (const char* v = needNext("--aa-preset")) o.aaPresetOverride = v;
        } else if (a == "--fg") {
            if (const char* v = needNext("--fg")) o.fgOverride = v;
        } else if (a == "--fg-mult") {
            if (const char* v = needNext("--fg-mult")) o.fgMultOverride = std::atoi(v);
        } else if (a == "--latency") {
            if (const char* v = needNext("--latency")) o.latencyOverride = v;
        } else if (!a.empty() && a[0] != '-' && o.scenePath.empty()) {
            o.scenePath = a;
        }
    }
#ifndef _WIN32
    if (!o.headless) {
        std::cout << "[RaySeed] Linux GUI windowing not enabled yet — running in --headless mode.\n";
        o.headless = true;
    }
#endif
    if (o.width == 0)  o.width  = o.headless ? 320u : 1280u;
    if (o.height == 0) o.height = o.headless ? 180u : 720u;
    return o;
}

static bool writeBinaryFile(const std::string& path, const std::vector<uint8_t>& data) {
    std::filesystem::path p(path);
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
    }
    std::ofstream f(p, std::ios::binary);
    if (!f.is_open()) return false;
    f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return f.good();
}

int main(int argc, char** argv) {
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    CliOptions cli = parseCli(argc, argv);
    if (cli.showHelp) {
        std::cout << "RaySeed Path Tracing Engine\n"
                  << "Usage: RaySeed [scene.json] [options]\n"
                  << "  --headless            Run offscreen without window/swapchain\n"
                  << "  --width <W>           Output width (default: 320 headless, 1280 GUI)\n"
                  << "  --height <H>          Output height (default: 180 headless, 720 GUI)\n"
                  << "  --frames <N>          Headless frame count (default: 2; 0 = HTTP API loop)\n"
                  << "  --out <path.bmp>      Save last headless frame as 24-bit BMP\n"
                  << "  --scene <path.json>   Scene JSON path\n"
                  << "  --sw                  Force software Linear BVH (recommended for Lavapipe)\n"
                  << "  --validation          Enable VK_LAYER_KHRONOS_validation if installed\n"
                  << "  --paused              Start in paused deterministic mode (advance via HTTP step)\n"
                  << "  --reconstruct <mode>  raw | svgf | nrd_reblur | nrd_relax | dlss_rr\n"
                  << "  --aa <mode>           none | taa | dlss_rr | dlss_sr | fsr | xess\n"
                  << "  --aa-preset <preset>  native_aa | quality | balanced | performance | ultra_perf\n"
                  << "  --fg <mode>           off | dlss_g | fsr_fg | xess_fg\n"
                  << "  --fg-mult <N>         2 | 3 | 4 | 6\n"
                  << "  --latency <mode>      off | reflex | reflex_boost | antilag2 | latewarp\n";
        return 0;
    }

    GameConfig gameCfg = loadGameConfig(cli.scenePath);
    std::string scenePath = cli.scenePath;
    if (scenePath.empty()) {
        if (!gameCfg.scene.empty() && std::filesystem::exists(gameCfg.scene)) scenePath = gameCfg.scene;
        else if (std::filesystem::exists("project/scene.json")) scenePath = "project/scene.json";
        else scenePath = "project/noclip_starter/scene.json";
    }

#ifdef _WIN32
    HINSTANCE hInst = nullptr;
    HWND hwnd = nullptr;
    if (!cli.headless) {
        hInst = GetModuleHandleA(nullptr);
        WNDCLASSA wc{};
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = "RaySeedWindow";
        wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        RegisterClassA(&wc);

        RECT rc{0, 0, LONG(cli.width), LONG(cli.height)};
        AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
        hwnd = CreateWindowExA(0, wc.lpszClassName, gameCfg.windowTitle.c_str(),
                               WS_OVERLAPPEDWINDOW,
                               CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top,
                               nullptr, nullptr, hInst, nullptr);
        if (!hwnd) return 1;
        aether::applyCustomWindowChrome(hwnd, gameCfg.windowTitle.c_str(), gameCfg.icon.c_str());
        ShowWindow(hwnd, SW_SHOW);
        if (gameCfg.fullscreen) toggleFullscreen(hwnd);
    }
#endif

    Scene scene;
    std::string err;
    if (!scene.loadFromFile(scenePath, err)) {
        std::cerr << "[RaySeed] Failed to load " << scenePath << ": " << err << "\n";
        if (cli.headless) return 1;
    }

    g_activeScenePath = scenePath;

    RendererInitOptions initOpts{};
    initOpts.forceSwBvh = cli.forceSw;
    initOpts.enableValidation = cli.validation;
    initOpts.headless = cli.headless;
    initOpts.enableMfgUnlocker = !cli.headless && (
        (cli.mfgUnlockerOverride >= 0) ? (cli.mfgUnlockerOverride != 0) : StreamlineBridge::readMfgUnlockerConfig()
    );

    VulkanRenderer renderer;
#ifdef _WIN32
    bool initOk = renderer.init(cli.width, cli.height, "engine/shaders", hInst, hwnd, initOpts);
#else
    bool initOk = renderer.init(cli.width, cli.height, "engine/shaders", initOpts);
#endif
    if (!initOk) {
        std::cerr << "[RaySeed] Failed to initialize Vulkan compute renderer.\n";
#ifdef _WIN32
        if (hwnd) MessageBoxA(hwnd, "Failed to initialize Vulkan compute renderer.", gameCfg.windowTitle.c_str(), MB_ICONERROR);
#endif
        return 1;
    }

    if (!cli.reconstructOverride.empty()) {
        ReconstructMode rm{};
        if (parseReconstructMode(cli.reconstructOverride, rm)) {
            renderer.setReconstructMode(rm);
        } else {
            std::cerr << "[RaySeed] Unknown --reconstruct mode: " << cli.reconstructOverride << "\n";
        }
    }
    if (!cli.aaPresetOverride.empty()) {
        UpscalerPreset pr{};
        if (parseUpscalerPreset(cli.aaPresetOverride, pr)) {
            renderer.setUpscalerPreset(pr);
        } else {
            std::cerr << "[RaySeed] Unknown --aa-preset: " << cli.aaPresetOverride << "\n";
        }
    }
    if (!cli.aaOverride.empty()) {
        UpscalerMode um{};
        if (parseUpscalerMode(cli.aaOverride, um)) {
            renderer.setUpscalerMode(um);
        } else {
            std::cerr << "[RaySeed] Unknown --aa mode: " << cli.aaOverride << "\n";
        }
    }
    if (cli.fgMultOverride > 0) {
        renderer.setFrameGenMult(cli.fgMultOverride);
    }
    if (!cli.fgOverride.empty()) {
        FrameGenMode fgm{};
        if (parseFrameGenMode(cli.fgOverride, fgm)) {
            renderer.setFrameGenMode(fgm);
        } else {
            std::cerr << "[RaySeed] Unknown --fg mode: " << cli.fgOverride << "\n";
        }
    }
    if (!cli.latencyOverride.empty()) {
        LatencyMode lm{};
        if (parseLatencyMode(cli.latencyOverride, lm)) {
            renderer.setLatencyMode(lm);
        } else {
            std::cerr << "[RaySeed] Unknown --latency mode: " << cli.latencyOverride << "\n";
        }
    }

    AddonHost addonHost;
    addonHost.init(&scene, [&](const std::string& feat) -> bool {
        if (feat == "hw_rt") return renderer.hwRtSupported;
        if (feat == "dlss_rr") return renderer.sl.isDlssRRActive();
        if (feat == "nrd") return renderer.isNrdSupported();
        if (feat == "fsr") return renderer.upscaler.isFsrAvailable();
        if (feat == "reactive_mask") return true;
        if (feat == "procedural_sky") return true;
        if (feat == "gltf") return true;
        return false;
    });
    rayseed_init_all_addons(&addonHost.api);

    Ps1Hud hud;
    hud.init(renderer.displayW, renderer.displayH, "engine/assets/fonts");
    HudState hudState{};
#if defined(RAYSEED_SHIPPING)
    hudState.hudVisible = false;
#else
    hudState.hudVisible = !cli.headless;
#endif
    hud.render(hudState);

    NoclipCamera cam;
    cam.initFromScene(scene.camera);

    addonHost.inputKeyCheck = [](int k) -> bool {
        return (k >= 0 && k < 256) ? g_addonKeys[k] : false;
    };
    addonHost.mouseDeltaQuery = [](float& dx, float& dy) {
        dx = g_frameMouseDx;
        dy = g_frameMouseDy;
    };
    addonHost.mouseButtonCheck = [](int b) -> bool {
        return (b >= 0 && b < 3) ? g_mouseButtons[b] : false;
    };
    addonHost.onCameraChanged = [&](const CameraDef& c) {
        cam.position = c.position;
        cam.yaw = c.yaw;
        cam.pitch = c.pitch;
        cam.roll = c.roll;
        cam.fovDeg = c.fovDeg;
        cam.lastFovDeg = c.fovDeg;
        cam.velocity = {0, 0, 0};
    };

    // =========================================================================
    // Headless Finite-Frame Offscreen Render Mode (--headless --frames N > 0)
    // =========================================================================
    if (cli.headless && cli.frames > 0) {
        std::cout << "[RaySeed] Headless render: " << cli.width << "x" << cli.height
                  << " | frames=" << cli.frames
                  << " | backend=" << (renderer.hwRtSupported ? "HW_RT" : "SW_BVH")
                  << " | reconstruct=" << reconstructModeId(renderer.effectiveReconstructMode())
                  << " | aa=" << upscalerModeId(renderer.effectiveUpscalerMode())
                  << " | fg=" << frameGenModeId(renderer.effectiveFrameGenMode())
                  << " | latency=" << renderer.effectiveLatencyModeName()
                  << " | reconstruct=" << reconstructModeName(renderer.reconstructMode)
                  << " | effectiveReconstruct=" << reconstructModeId(renderer.effectiveReconstructMode())
                  << " | scene=" << scenePath << "\n";
        const float dt = 1.0f / 60.0f;
        bool ok = true;
        for (int f = 0; f < cli.frames && g_running.load(); ++f) {
            NoclipInput ni{};
            cam.update(dt, ni, scene);
            addonHost.dispatchUpdate(dt);
            bool capture = (f == cli.frames - 1) && !cli.outBmp.empty();
            if (!renderer.renderFrame(scene, &hud, float(f) * dt, capture, false, dt, &addonHost)) {
                std::cerr << "[RaySeed] Headless renderFrame failed on frame " << f << "\n";
                ok = false;
                break;
            }
        }
        if (ok && !cli.outBmp.empty()) {
            std::vector<uint8_t> bmp = renderer.encodeBmpFromReadback();
            if (!writeBinaryFile(cli.outBmp, bmp)) {
                std::cerr << "[RaySeed] Failed to write BMP: " << cli.outBmp << "\n";
                ok = false;
            } else {
                std::cout << "[RaySeed] Saved headless BMP (" << bmp.size() << " bytes) -> " << cli.outBmp << "\n";
            }
        }
        if (renderer.device) renderer.vk.vkDeviceWaitIdle(renderer.device);
        addonHost.shutdown();
        renderer.shutdown();
        return ok ? 0 : 1;
    }

    EventBus eventBus;
    InputActionMap inputMap;
    html_ui::HtmlUiDocument htmlUi;
    g_htmlUiPtr = &htmlUi;
    // Scene HTML/CSS overlay auto-load disabled by default so it never covers the FPS/DLSS HUD
    SimplePhysicsWorld physicsWorld;
    AudioEngine3D audioEngine;
    if (!cli.headless) audioEngine.startOutput();
    addonHost.actionDownCheck = [&](const std::string& actName) -> bool {
        return inputMap.isActionDown(actName);
    };
    addonHost.eventEmitFn = [&](const std::string& topic, const std::string& payload) -> uint64_t {
        return eventBus.emit(topic, payload);
    };
#ifndef RAYSEED_SHIPPING
    AgentServer server;
    server.addonHost = &addonHost;
    server.eventBus = &eventBus;
    server.inputMap = &inputMap;
    server.htmlUi = &htmlUi;
    server.physicsWorld = &physicsWorld;
    server.audioEngine = &audioEngine;
    server.vramAllocatedMb = renderer.vramAllocatedMb();
    int port = 7777;
    if (const char* p = std::getenv("RAYSEED_PORT")) {
        int pv = std::atoi(p);
        if (pv > 1024 && pv < 65535) port = pv;
    }
    server.start(&scene, renderer.gpuName, port);
    server.hwRtSupported = renderer.hwRtSupported;
    server.dlssRRSupported = renderer.sl.dlssRRSupported;
    server.dlssSRSupported = renderer.sl.dlssSRSupported;
    server.dlssGSupported  = renderer.sl.dlssGSupported;
    server.dlssGMaxMult    = renderer.sl.dlssGMaxMult;
    server.mfgUnlockerAvailable = renderer.sl.mfgUnlockerAvailable;
    server.mfgUnlockerEnabled   = renderer.sl.mfgUnlockerEnabled;
    server.mfgUnlockerLoaded    = renderer.sl.mfgUnlockerLoaded;
    server.reflexSupported = renderer.latency.reflex1Supported;
    server.antiLag2Supported = renderer.latency.antiLag2Supported;
    server.latewarpNgxSupported = renderer.latency.latewarpNgxReady;
    server.latewarpShaderSupported = renderer.latency.latewarpShaderAvailable;
    server.nrdSupported = renderer.isNrdSupported();
    server.fsrSupported = renderer.upscaler.isFsrAvailable();
    server.xessSupported = renderer.upscaler.isXessAvailable();
    server.fsrFgSupported = renderer.fg.isFsrFgAvailable();
    server.xessFgSupported = renderer.fg.isXessFgAvailable();
    auto syncReconstructToServer = [&]() {
        server.reconstructMode = int(renderer.reconstructMode);
        server.effectiveReconstructMode = int(renderer.effectiveReconstructMode());
        const char* reason = renderer.reconstructFallbackReason();
        int rcode = 0;
        if (std::strcmp(reason, "nrd_unavailable") == 0) rcode = 1;
        else if (std::strcmp(reason, "dlss_rr_unavailable") == 0) rcode = 2;
        server.fallbackReasonCode = rcode;

        server.upscalerMode = int(renderer.upscalerMode);
        server.effectiveUpscalerMode = int(renderer.effectiveUpscalerMode());
        server.upscalerPreset = int(renderer.upscalerPreset);
        server.frameGenMode = int(renderer.frameGenMode);
        server.effectiveFrameGenMode = int(renderer.effectiveFrameGenMode());
        server.frameGenMult = renderer.frameGenMult;
        server.effectiveFrameGenMult = renderer.effectiveFrameGenMult();
        server.mfgUnlockerEnabled = renderer.sl.mfgUnlockerEnabled;
        server.mfgUnlockerLoaded = renderer.sl.mfgUnlockerLoaded;
        server.latencyMode = int(renderer.latencyMode);
        {
            std::lock_guard<std::mutex> lk(server.layerStateMtx);
            server.upscalerFallbackReason = renderer.upscalerFallbackReason();
            server.frameGenFallbackReason = renderer.frameGenFallbackReason();
            server.effectiveLatencyModeStr = renderer.effectiveLatencyModeName();
            server.latencyFallbackReason = renderer.latencyFallbackReason();
        }
    };
    server.paused = cli.paused;
    syncReconstructToServer();
    server.renderW = renderer.renderW;
    server.renderH = renderer.renderH;
    server.displayW = renderer.displayW;
    server.displayH = renderer.displayH;

    std::cout << "=================================================================\n";
    std::cout << "  RAYSEED — Minimal Pure Path Tracing Starter Engine\n";
    std::cout << "  Mode       : " << (cli.headless ? "HEADLESS HTTP API" : "INTERACTIVE") << "\n";
    std::cout << "  Scene      : " << scenePath << "\n";
    std::cout << "  GPU        : " << renderer.gpuName << "\n";
    std::cout << "  Backend    : " << (renderer.hwRtSupported ? "HARDWARE RT (VK_KHR_ray_query)" : "SW LINEAR BVH") << "\n";
    std::cout << "  Reconstruct: " << reconstructModeName(renderer.reconstructMode) << "\n";
    std::cout << "  Agent API  : http://127.0.0.1:" << port << "/api/state\n";
    if (!cli.headless) {
        std::cout << "  Controls   : LMB lock | WASD+Space/Ctrl fly | Shift fast | Wheel speed | F11 Studio | F5 Reload\n";
    }
    std::cout << "=================================================================\n";
#endif

    auto tStart = std::chrono::steady_clock::now();
    auto tPrev = tStart;
    float simTime = 0.0f;
    float fpsAccum = 0.0f, smoothFps = 60.0f, smoothGenFps = 60.0f, smoothMs = 16.6f, smoothOutMs = 16.6f, hudTimer = 1.0f;
    int fpsFrames = 0;
    uint64_t presentedFrames = 0;
    uint32_t slFrameIdx = 1;
#ifdef _WIN32
    MSG msg{};
#endif

    while (g_running.load()) {
        if (!cli.headless) {
            renderer.sl.beginFrameReflex(slFrameIdx++);
        }
#ifdef _WIN32
        if (!cli.headless) {
            while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) g_running.store(false);
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
            if (!g_running.load()) break;

            if (g_toggleFullscreen) { g_toggleFullscreen = false; toggleFullscreen(hwnd); }
            if (g_resizePending || renderer.swapchainNeedsRecreate) {
                RECT cr{}; GetClientRect(hwnd, &cr);
                uint32_t cw = uint32_t(std::max(0L, cr.right - cr.left));
                uint32_t ch = uint32_t(std::max(0L, cr.bottom - cr.top));
                if (cw >= 64 && ch >= 64) { renderer.resizeDisplay(cw, ch, &hud); hudTimer = 1.0f; }
                g_resizePending = false;
            }
        }
#endif

        auto tNow = std::chrono::steady_clock::now();
        float wallDt = std::max(std::chrono::duration<float>(tNow - tPrev).count(), 1e-6f);
        float simDt = std::clamp(wallDt, 0.001f, 0.05f);
        tPrev = tNow;
        (void)tStart;

#ifndef RAYSEED_SHIPPING
#ifdef _WIN32
        if (!cli.headless && g_toggleImGui) {
            g_toggleImGui = false;
            g_imguiOpen = !g_imguiOpen;
            setMouseCapture(hwnd, !g_imguiOpen);
        }
#endif
        if (server.reloadShadersRequested.exchange(false) || g_reloadShaders) {
            g_reloadShaders = false; renderer.reloadShaders();
        }
        int reqDl = server.requestedDlssMode.exchange(-1);
        if (reqDl >= 0) g_setDlssMode = reqDl;
        int reqRf = server.requestedReflexMode.exchange(-1);
        if (reqRf >= 0) renderer.setReflexMode(ReflexMode(reqRf));
        int reqRc = server.requestedReconstructMode.exchange(-1);
        if (reqRc >= 0) {
            renderer.setReconstructMode(ReconstructMode(reqRc));
            syncReconstructToServer();
        }
        int reqUp = server.requestedUpscalerMode.exchange(-1);
        if (reqUp >= 0) {
            renderer.setUpscalerMode(UpscalerMode(reqUp));
            syncReconstructToServer();
        }
        int reqUpPr = server.requestedUpscalerPreset.exchange(-1);
        if (reqUpPr >= 0) {
            renderer.setUpscalerPreset(UpscalerPreset(reqUpPr));
            syncReconstructToServer();
        }
        int reqFg = server.requestedFrameGenMode.exchange(-1);
        if (reqFg >= 0) {
            renderer.setFrameGenMode(FrameGenMode(reqFg));
            syncReconstructToServer();
        }
        int reqMfg = server.requestedMfgUnlocker.exchange(-1);
        if (reqMfg >= 0) {
            bool en = (reqMfg != 0);
            renderer.sl.mfgUnlockerEnabled = en;
            StreamlineBridge::writeMfgUnlockerConfig(en);
            syncReconstructToServer();
        }
        int reqFgM = server.requestedFrameGenMult.exchange(-1);
        if (reqFgM > 0) {
            renderer.setFrameGenMult(reqFgM);
            syncReconstructToServer();
        }
        int reqLat = server.requestedLatencyMode.exchange(-1);
        if (reqLat >= 0) {
            renderer.setLatencyMode(LatencyMode(reqLat));
            syncReconstructToServer();
        }
        int reqSpp = server.requestedPtSpp.exchange(-1);
        if (reqSpp > 0) renderer.setPtSpp(reqSpp);
        int reqBnc = server.requestedPtBounces.exchange(-1);
        if (reqBnc > 0) renderer.setPtBounces(reqBnc);

        if (g_setDlssMode >= 0) { renderer.setDlssMode(DlssMode(g_setDlssMode)); g_setDlssMode = -1; }
        if (g_cycleReflex) {
            g_cycleReflex = false;
            renderer.setLatencyMode(LatencyMode((int(renderer.latencyMode) + 1) % 4));
#ifndef RAYSEED_SHIPPING
            syncReconstructToServer();
#endif
        }
        if (g_cycleReconstruct) {
            g_cycleReconstruct = false;
            renderer.setReconstructMode(ReconstructMode((int(renderer.reconstructMode) + 1) % 5));
        }
        if (g_cycleSpp) {
            g_cycleSpp = false;
            static const int tbl[4] = {1, 2, 4, 8};
            int ci = 0; for (int i = 0; i < 4; ++i) if (tbl[i] == renderer.ptSpp) ci = i;
            renderer.setPtSpp(tbl[(ci + 1) % 4]);
        }
        if (g_setDebugMode >= 0) { std::lock_guard<std::mutex> lk(scene.mtx); scene.env.debugMode = g_setDebugMode; g_setDebugMode = -1; }
        if (g_toggleHud) { g_toggleHud = false; hudState.hudVisible = !hudState.hudVisible; hudTimer = 1.0f; }

        addonHost.drainHttpCommands();
        bool steppingActive = (server.stepFramesRemaining.load() > 0);
        bool isPaused = server.paused.load();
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

        g_frameMouseDx = 0.0f;
        g_frameMouseDy = 0.0f;
#ifdef _WIN32
        if (!cli.headless && g_mouseCaptured && !g_imguiOpen) {
            RECT cr; GetClientRect(hwnd, &cr);
            POINT c{(cr.right - cr.left) / 2, (cr.bottom - cr.top) / 2};
            POINT cur; GetCursorPos(&cur); ScreenToClient(hwnd, &cur);
            float mdx = float(cur.x - c.x), mdy = float(cur.y - c.y);
            g_frameMouseDx += mdx;
            g_frameMouseDy += mdy;
            cam.addMouseDelta(mdx, mdy);
            POINT scr = c; ClientToScreen(hwnd, &scr);
            SetCursorPos(scr.x, scr.y);
        }
#endif

        NoclipInput ni{};
#ifndef RAYSEED_SHIPPING
        bool synKeys[256] = {};
        float synDx = 0.0f, synDy = 0.0f;
        server.consumeSyntheticInput(synKeys, synDx, synDy);
        if (std::abs(synDx) > 0.0f || std::abs(synDy) > 0.0f) {
            g_frameMouseDx += synDx;
            g_frameMouseDy += synDy;
            cam.addMouseDelta(synDx, synDy);
        }
#endif
        for (int ki = 0; ki < 256; ++ki) {
            bool down = false;
#ifdef _WIN32
            down = down || g_keys[ki];
#endif
#ifndef RAYSEED_SHIPPING
            down = down || synKeys[ki];
#endif
            g_addonKeys[ki] = (!g_imguiOpen) && down;
            inputMap.setKeyState(ki, g_addonKeys[ki]);
        }
        if (!g_imguiOpen) {
#ifdef _WIN32
            ni.forward  = g_keys['W'];
            ni.backward = g_keys['S'];
            ni.left     = g_keys['A'];
            ni.right    = g_keys['D'];
            ni.up       = g_keys[VK_SPACE] || g_keys['E'];
            ni.down     = g_keys[VK_CONTROL] || g_keys['Q'] || g_keys['C'];
            ni.sprint   = g_keys[VK_SHIFT];
#endif
#ifndef RAYSEED_SHIPPING
            ni.forward  = ni.forward  || synKeys['W'];
            ni.backward = ni.backward || synKeys['S'];
            ni.left     = ni.left     || synKeys['A'];
            ni.right    = ni.right    || synKeys['D'];
            ni.up       = ni.up       || synKeys[RS_KEY_SPACE] || synKeys['E'];
            ni.down     = ni.down     || synKeys[RS_KEY_CONTROL] || synKeys['Q'] || synKeys['C'];
            ni.sprint   = ni.sprint   || synKeys[RS_KEY_SHIFT];
#endif
        }
#ifndef RAYSEED_SHIPPING
        bool advanceSim = (!isPaused || steppingActive);
#else
        bool advanceSim = true;
#endif
        if (advanceSim) {
            simTime += simDt;
            cam.update(simDt, ni, scene);
            scene.updateAnimations(simDt);
            // Step universal physics world and sync dynamic rigid bodies back to Scene
            physicsWorld.step(simDt, &eventBus);
            {
                std::lock_guard<std::mutex> lk(scene.mtx);
                bool anyMoved = false;
                for (auto& o : scene.objects) {
                    PhysicsBodyDef pb{};
                    if (physicsWorld.getBody(o.id, pb) && pb.motion == BodyMotionType::Dynamic) {
                        if (length(pb.position - o.position) > 1e-4f) {
                            o.position = pb.position;
                            anyMoved = true;
                        }
                    }
                }
                if (anyMoved) { scene.geometryDirty = true; scene.dirty = true; }
            }
            // Update 3D audio listener from camera basis
            {
                float cy = std::cos(cam.yaw), sy = std::sin(cam.yaw);
                float cp = std::cos(cam.pitch), sp = std::sin(cam.pitch);
                Vec3 fwd = normalize(Vec3(sy * cp, sp, -cy * cp));
                Vec3 right = normalize(Vec3(cy, 0.0f, sy));
                audioEngine.setListener(cam.position, fwd, right);
            }
            // Distance-culling refresh when camera moves significantly and scene uses maxDrawDist
            {
                static Vec3 lastCullCamPos = cam.position;
                if (length(cam.position - lastCullCamPos) > 2.5f) {
                    std::lock_guard<std::mutex> lk(scene.mtx);
                    bool usesCull = false;
                    for (const auto& o : scene.objects) {
                        if (o.maxDrawDist > 0.0f) { usesCull = true; break; }
                    }
                    if (usesCull) scene.geometryDirty = true;
                    lastCullCamPos = cam.position;
                }
            }
            addonHost.dispatchUpdate(simDt);
        } else {
            // Still sync camera override while paused without advancing physics/addons
            NoclipInput zeroNi{};
            cam.update(0.0f, zeroNi, scene);
        }
        // Dispatch pointer interaction & hot-reload to HTML/CSS UI overlay
        if (htmlUi.loaded) htmlUi.pollHotReload();
        if (!g_mouseCaptured && !g_imguiOpen && htmlUi.loaded) {
            bool uiClick = g_uiClickPending;
            g_uiClickPending = false;
            htmlUi.handlePointer(g_mousePosX, g_mousePosY, uiClick, &eventBus);
        } else {
            g_uiClickPending = false;
        }

        bool drawImGui = false;
#if defined(_WIN32) && defined(AETHER_ENABLE_IMGUI)
        drawImGui = (!cli.headless && g_imguiOpen && renderer.imguiInitialized);
        if (drawImGui) drawStudioImGui(renderer, scene, cam, addonHost, smoothFps, smoothGenFps, smoothMs, smoothOutMs);
#endif

#ifndef RAYSEED_SHIPPING
        if (!cli.headless) {
            hudTimer += wallDt;
            if (hudTimer >= 0.065f || (htmlUi.loaded && htmlUi.isDirty())) {
                hudTimer = 0.0f;
                int curFgMult = renderer.effectiveFrameGenMult();
                hudState.fps = smoothFps;
                hudState.generatedFps = smoothGenFps;
                hudState.frameMs = smoothMs;
                hudState.outputFrameMs = smoothOutMs;
                hudState.fgMult = (renderer.effectiveFrameGenMode() != FrameGenMode::Off) ? curFgMult : 1;
                hudState.moveSpeed = cam.moveSpeed;
                hudState.ptSpp = renderer.ptSpp;
                hudState.ptBounces = renderer.ptBounces;
                hudState.renderW = renderer.renderW;
                hudState.renderH = renderer.renderH;
                hudState.displayW = renderer.displayW;
                hudState.displayH = renderer.displayH;
                hudState.rtBackendStatus = renderer.hwRtSupported ? "HW RT" : "SW-BVH";
                const char* recLbl = reconstructModeName(renderer.reconstructMode);
                if (renderer.reconstructMode == ReconstructMode::DlssRR && !renderer.sl.isDlssRRActive()) recLbl = "SVGF";
                else if ((renderer.reconstructMode == ReconstructMode::NrdReblur || renderer.reconstructMode == ReconstructMode::NrdRelax) && !renderer.isNrdSupported()) recLbl = "SVGF";
                hudState.reconstructStatus = recLbl;
                hudState.aaStatus = upscalerModeName(renderer.effectiveUpscalerMode());
                hudState.fgStatus = (renderer.effectiveFrameGenMode() == FrameGenMode::Off)
                    ? "OFF"
                    : (std::string(frameGenModeName(renderer.effectiveFrameGenMode())) + " " + std::to_string(renderer.effectiveFrameGenMult()) + "x");
                hudState.latencyStatus = renderer.effectiveLatencyModeName();
                hudState.mouseCaptured = g_mouseCaptured;
                hud.render(hudState);
                if (htmlUi.loaded) htmlUi.renderToHud(hud);
            }
        } else if (htmlUi.loaded) {
            hud.render(hudState);
            htmlUi.renderToHud(hud);
        }

        bool wantShot = server.screenshotRequested.exchange(false);
        uint64_t shotReqId = wantShot ? server.screenshotRequestId.load() : 0;
        int passOverride = wantShot ? server.screenshotPassOverride.load() : -1;
        if (!advanceSim && !wantShot && cli.headless) {
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
            continue;
        }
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
            renderer.latewarpMouseCaptured = (g_mouseCaptured && !g_imguiOpen);
            renderer.latewarpMouseSens = cam.mouseSens;
            frameOk = renderer.renderFrame(scene, &hud, simTime, wantShot, drawImGui, advanceSim ? simDt : 0.0f, &addonHost);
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
            g_running.store(false);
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
        if (frameOk) {
            fpsFrames++;
            presentedFrames += renderer.consumePresentedFramesForTick();
        }
        if (fpsAccum >= 0.35f) {
            if (fpsFrames > 0) {
                smoothFps = float(fpsFrames) / fpsAccum;
                smoothGenFps = std::max(smoothFps, float(presentedFrames) / fpsAccum);
                smoothMs = 1000.0f / std::max(smoothFps, 1e-3f);
                smoothOutMs = 1000.0f / std::max(smoothGenFps, 1e-3f);
            } else {
                smoothFps = 0.0f;
                smoothGenFps = 0.0f;
                smoothMs = fpsAccum * 1000.0f;
                smoothOutMs = smoothMs;
            }
            fpsAccum = 0.0f; fpsFrames = 0; presentedFrames = 0;
#ifndef RAYSEED_SHIPPING
            server.currentFps = smoothFps;
            server.generatedFps = smoothGenFps;
            server.currentFrameMs = smoothMs;
            server.outputFrameMs = smoothOutMs;
            server.frameGenActive = (renderer.effectiveFrameGenMode() != FrameGenMode::Off && renderer.effectiveFrameGenMult() > 1);
            server.latewarpDeg = renderer.lastLatewarpDeg;
            server.renderW = renderer.renderW;
            server.renderH = renderer.renderH;
            server.displayW = renderer.displayW;
            server.displayH = renderer.displayH;
            server.dlssMode = int(renderer.sl.dlssMode);
            server.reflexMode = int(renderer.sl.reflexMode);
            syncReconstructToServer();
            server.ptSpp = renderer.ptSpp;
            server.ptBounces = renderer.ptBounces;
            server.gpuTimingsValid  = renderer.gpuTimingsValid;
            server.gpuMsGBuffer     = renderer.gpuMsGBuffer;
            server.gpuMsPathTrace   = renderer.gpuMsPathTrace;
            server.gpuMsReconstruct = renderer.gpuMsReconstruct;
            server.gpuMsAutoExp     = renderer.gpuMsAutoExp;
            server.gpuMsPost        = renderer.gpuMsPost;
            server.gpuMsTotal       = renderer.gpuMsTotal;
            server.vramAllocatedMb  = renderer.vramAllocatedMb();
#endif
        }

        if (cli.headless) {
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    }

#ifndef RAYSEED_SHIPPING
    server.stop();
#endif
    audioEngine.stopOutput();
    g_htmlUiPtr = nullptr;
    if (renderer.device) renderer.vk.vkDeviceWaitIdle(renderer.device);
    addonHost.shutdown();
    renderer.shutdown();
    return 0;
}
