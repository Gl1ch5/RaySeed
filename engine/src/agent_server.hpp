#pragma once

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <winsock2.h>
  #include <ws2tcpip.h>
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <sys/socket.h>
  #include <sys/time.h>
  #include <unistd.h>
#endif

#include "json_lite.hpp"
#include "scene.hpp"
#include "event_input.hpp"
#include "html_ui.hpp"
#include "physics_world.hpp"
#include "audio_engine.hpp"
#include "addon_host.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace aether {

// Cross-platform virtual key indices (identical to Win32 VK_* constants)
constexpr int RS_KEY_SHIFT   = 0x10;
constexpr int RS_KEY_CONTROL = 0x11;
constexpr int RS_KEY_SPACE   = 0x20;
constexpr int RS_KEY_LEFT    = 0x25;
constexpr int RS_KEY_UP      = 0x26;
constexpr int RS_KEY_RIGHT   = 0x27;
constexpr int RS_KEY_DOWN    = 0x28;

// Clean zero-dependency HTTP/JSON-RPC server for AI agents (http://127.0.0.1:7777).
// Endpoints:
//   GET  /api/state       -> telemetry, camera, environment, renderer status
//   GET  /api/objects     -> compact list of scene objects
//   GET  /api/screenshot  -> BMP frame (optional ?pass=0..7)
//   POST /api/command     -> {"action":"setCamera|spawn|remove|reloadShaders|setDlss|setReconstructMode|setSpp|setBounces|setDebug|setEnv|step|injectInput", ...}
class AgentServer {
public:
#ifdef _WIN32
    using SocketHandle = SOCKET;
    static constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
    static constexpr int kShutBoth = SD_BOTH;
    using SockLenType = int;
#else
    using SocketHandle = int;
    static constexpr SocketHandle kInvalidSocket = -1;
    static constexpr int kShutBoth = SHUT_RDWR;
    using SockLenType = socklen_t;
#endif

    static void closeSocketRaw(SocketHandle s) {
#ifdef _WIN32
        closesocket(s);
#else
        ::close(s);
#endif
    }

    Scene* scene = nullptr;
    AddonHost* addonHost = nullptr;
    std::atomic<uint64_t> frameId{0};

    // Deterministic step control
    std::mutex stepReqMtx;
    std::atomic<int> stepFramesRemaining{0};
    std::atomic<float> stepDt{0.016f};
    std::atomic<uint64_t> stepRequestId{0};
    std::atomic<uint64_t> stepCompletedId{0};

    // Synthetic input injection (WASD/Shift/Space/etc. + mouse delta)
    std::mutex inputMtx;
    bool syntheticKeys[256] = {};
    float syntheticMouseDx = 0.0f;
    float syntheticMouseDy = 0.0f;

    void consumeSyntheticInput(bool outKeys[256], float& outDx, float& outDy) {
        std::lock_guard<std::mutex> lk(inputMtx);
        std::memcpy(outKeys, syntheticKeys, sizeof(syntheticKeys));
        outDx = syntheticMouseDx;
        outDy = syntheticMouseDy;
        syntheticMouseDx = 0.0f;
        syntheticMouseDy = 0.0f;
    }

    std::atomic<bool> running{false};
    std::atomic<float> currentFps{0.0f};
    std::atomic<float> generatedFps{0.0f};
    std::atomic<float> currentFrameMs{0.0f};
    std::atomic<float> outputFrameMs{0.0f};
    std::atomic<bool> frameGenActive{false};
    std::atomic<float> latewarpDeg{0.0f};
    std::atomic<bool> gpuTimingsValid{false};
    std::atomic<float> gpuMsGBuffer{0.0f}, gpuMsPathTrace{0.0f}, gpuMsReconstruct{0.0f};
    std::atomic<float> gpuMsAutoExp{0.0f}, gpuMsPost{0.0f}, gpuMsTotal{0.0f};
    std::atomic<float> vramAllocatedMb{0.0f};
    EventBus* eventBus = nullptr;
    InputActionMap* inputMap = nullptr;
    html_ui::HtmlUiDocument* htmlUi = nullptr;
    SimplePhysicsWorld* physicsWorld = nullptr;
    AudioEngine3D* audioEngine = nullptr;
    std::atomic<uint32_t> renderW{1280}, renderH{720}, displayW{1280}, displayH{720};
    std::atomic<int> dlssMode{1}, reflexMode{2}, reconstructMode{int(ReconstructMode::Svgf)}, effectiveReconstructMode{int(ReconstructMode::Svgf)}, fallbackReasonCode{0}, rrPreset{0}, ptSpp{1}, ptBounces{2};
    std::atomic<bool> paused{false};
    std::atomic<bool> reflexSupported{false}, dlssRRSupported{false}, dlssSRSupported{false}, dlssGSupported{false};
    std::atomic<bool> nrdSupported{false}, fsrSupported{false}, xessSupported{false}, fsrFgSupported{false}, xessFgSupported{false};
    std::atomic<bool> antiLag2Supported{false}, latewarpNgxSupported{false}, latewarpShaderSupported{true}, hwRtSupported{false};
    std::atomic<int> dlssGMaxMult{2};
    std::atomic<bool> mfgUnlockerAvailable{false}, mfgUnlockerEnabled{false}, mfgUnlockerLoaded{false};
    std::atomic<int> requestedMfgUnlocker{-1};

    std::atomic<int> upscalerMode{int(UpscalerMode::Taa)}, effectiveUpscalerMode{int(UpscalerMode::Taa)}, upscalerPreset{int(UpscalerPreset::NativeAA)};
    std::atomic<int> frameGenMode{int(FrameGenMode::Off)}, effectiveFrameGenMode{int(FrameGenMode::Off)};
    std::atomic<int> frameGenMult{2}, effectiveFrameGenMult{1};
    std::atomic<int> latencyMode{int(LatencyMode::Off)};

    std::mutex layerStateMtx;
    std::string upscalerFallbackReason;
    std::string frameGenFallbackReason;
    std::string effectiveLatencyModeStr = "off";
    std::string latencyFallbackReason;

    static const char* fallbackReasonFromCode(int code) {
        if (code == 1) return "nrd_unavailable";
        if (code == 2) return "dlss_rr_unavailable";
        return "";
    }

    std::atomic<bool> reloadShadersRequested{false};
    std::atomic<int> requestedDlssMode{-1};
    std::atomic<int> requestedReflexMode{-1};
    std::atomic<int> requestedReconstructMode{-1};
    std::atomic<int> requestedUpscalerMode{-1};
    std::atomic<int> requestedUpscalerPreset{-1};
    std::atomic<int> requestedFrameGenMode{-1};
    std::atomic<int> requestedFrameGenMult{-1};
    std::atomic<int> requestedLatencyMode{-1};
    std::atomic<int> requestedRrPreset{-1};
    std::atomic<int> requestedPtSpp{-1};
    std::atomic<int> requestedPtBounces{-1};
    std::atomic<bool> cameraOverridePending{false};
    std::atomic<float> camOverrideX{0}, camOverrideY{3.2f}, camOverrideZ{10.5f};
    std::atomic<float> camOverrideYaw{0}, camOverridePitch{-0.18f};
    std::atomic<float> camOverrideRoll{0.0f}, camOverrideFov{70.0f};
    std::atomic<bool> camOverrideHasRoll{false}, camOverrideHasFov{false};

    std::atomic<bool> screenshotRequested{false};
    std::atomic<int> screenshotPassOverride{-1};
    std::atomic<uint64_t> screenshotRequestId{0};
    std::atomic<uint64_t> screenshotCompletedId{0};
    std::mutex screenshotReqMtx;
    std::mutex shotMtx;
    std::vector<uint8_t> latestBmp;
    std::string gpuName = "Vulkan GPU";
    int port = 7777;

    bool start(Scene* s, const std::string& gpu, int listenPort = 7777) {
        scene = s; gpuName = gpu; port = listenPort;
#ifdef _WIN32
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
        wsaStarted = true;
#endif
        listenSock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listenSock == kInvalidSocket) {
#ifdef _WIN32
            WSACleanup(); wsaStarted = false;
#endif
            return false;
        }
        int opt = 1;
        setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(uint16_t(port));
        if (::bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
            ::listen(listenSock, 16) != 0) {
            closeSocketRaw(listenSock);
            listenSock = kInvalidSocket;
#ifdef _WIN32
            WSACleanup(); wsaStarted = false;
#endif
            return false;
        }
        running = true;
        worker = std::thread([this]() { serveLoop(); });
        return true;
    }

    void stop() {
        running = false;
        if (listenSock != kInvalidSocket) {
            ::shutdown(listenSock, kShutBoth);
            closeSocketRaw(listenSock);
            listenSock = kInvalidSocket;
        }
        {
            std::vector<SocketHandle> toClose;
            {
                std::lock_guard<std::mutex> lk(clientsMtx);
                toClose.swap(openClientSocks);
            }
            for (SocketHandle s : toClose) {
                ::shutdown(s, kShutBoth);
                closeSocketRaw(s);
            }
        }
        if (worker.joinable()) worker.join();
        std::vector<std::thread> toJoin;
        {
            std::lock_guard<std::mutex> lk(clientsMtx);
            for (auto& entry : clientThreads) {
                if (entry->thr.joinable()) toJoin.push_back(std::move(entry->thr));
            }
            clientThreads.clear();
        }
        for (auto& t : toJoin) {
            if (t.joinable()) t.join();
        }
#ifdef _WIN32
        if (wsaStarted) {
            WSACleanup();
            wsaStarted = false;
        }
#endif
    }

    void deliverScreenshot(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, uint64_t reqId) {
        // Encode minimal 24-bit BMP (top-down via negative height)
        uint32_t rowStride = ((w * 3 + 3) / 4) * 4;
        uint32_t imgBytes = rowStride * h;
        uint32_t fileBytes = 54 + imgBytes;
        std::vector<uint8_t> bmp(fileBytes, 0);
        bmp[0] = 'B'; bmp[1] = 'M';
        std::memcpy(&bmp[2], &fileBytes, 4);
        uint32_t off = 54; std::memcpy(&bmp[10], &off, 4);
        uint32_t bih = 40; std::memcpy(&bmp[14], &bih, 4);
        int32_t iw = int32_t(w), ih = -int32_t(h);
        std::memcpy(&bmp[18], &iw, 4); std::memcpy(&bmp[22], &ih, 4);
        uint16_t planes = 1, bpp = 24;
        std::memcpy(&bmp[26], &planes, 2); std::memcpy(&bmp[28], &bpp, 2);
        std::memcpy(&bmp[34], &imgBytes, 4);
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* dst = &bmp[54 + y * rowStride];
            const uint8_t* src = &rgba[size_t(y) * w * 4];
            for (uint32_t x = 0; x < w; ++x) {
                dst[x * 3 + 0] = src[x * 4 + 2];
                dst[x * 3 + 1] = src[x * 4 + 1];
                dst[x * 3 + 2] = src[x * 4 + 0];
            }
        }
        {
            std::lock_guard<std::mutex> lk(shotMtx);
            latestBmp = std::move(bmp);
        }
        screenshotCompletedId.store(reqId);
    }

private:
    struct ClientThread {
        std::thread thr;
        std::atomic<bool> done{false};
    };
    SocketHandle listenSock = kInvalidSocket;
#ifdef _WIN32
    bool wsaStarted = false;
#endif
    std::thread worker;
    std::mutex clientsMtx;
    std::vector<SocketHandle> openClientSocks;
    std::vector<std::unique_ptr<ClientThread>> clientThreads;

    void closeClientSocket(SocketHandle cs) {
        bool shouldClose = false;
        {
            std::lock_guard<std::mutex> lk(clientsMtx);
            auto it = std::find(openClientSocks.begin(), openClientSocks.end(), cs);
            if (it != openClientSocks.end()) {
                openClientSocks.erase(it);
                shouldClose = true;
            }
        }
        if (shouldClose) closeSocketRaw(cs);
    }

    void reapFinishedClients() {
        std::vector<std::thread> finished;
        {
            std::lock_guard<std::mutex> lk(clientsMtx);
            auto it = clientThreads.begin();
            while (it != clientThreads.end()) {
                if ((*it)->done.load()) {
                    if ((*it)->thr.joinable()) finished.push_back(std::move((*it)->thr));
                    it = clientThreads.erase(it);
                } else {
                    ++it;
                }
            }
        }
        for (auto& t : finished) {
            if (t.joinable()) t.join();
        }
    }

    static void sendAll(SocketHandle s, const char* ptr, size_t len) {
        size_t sent = 0;
        int sendFlags = 0;
#if defined(__linux__) && defined(MSG_NOSIGNAL)
        sendFlags = MSG_NOSIGNAL;
#endif
        while (sent < len) {
            size_t chunk = std::min<size_t>(len - sent, 65536);
            auto n = ::send(s, ptr + sent, int(chunk), sendFlags);
            if (n <= 0) break;
            sent += size_t(n);
        }
    }

    static void sendHttp(SocketHandle s, int code, const std::string& ctype, const void* data, size_t len) {
        const char* reason = (code == 200) ? "OK" : (code == 404) ? "Not Found" : (code == 504) ? "Gateway Timeout" : (code == 500) ? "Internal Server Error" : "Bad Request";
        std::ostringstream hdr;
        hdr << "HTTP/1.1 " << code << " " << reason << "\r\n"
            << "Content-Type: " << ctype << "\r\n"
            << "Content-Length: " << len << "\r\n"
            << "Access-Control-Allow-Origin: *\r\n"
            << "Connection: close\r\n\r\n";
        std::string h = hdr.str();
        sendAll(s, h.data(), h.size());
        if (len > 0) sendAll(s, reinterpret_cast<const char*>(data), len);
    }

    static std::string handleCommand(AgentServer* self, const std::string& body) {
        Json cmd;
        try { cmd = Json::parse(body); }
        catch (const std::exception& e) {
            Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json(e.what());
            return err.dump();
        }
        std::string act = cmd["action"].asStr(cmd["op"].asStr(""));
        Json ok = Json::object(); ok["ok"] = Json(true); ok["action"] = Json(act);

        if (act == "reloadShaders") { self->reloadShadersRequested = true; return ok.dump(); }
        if (act == "setDlss" && cmd.has("mode")) { self->requestedDlssMode = std::clamp(cmd["mode"].asInt(1), 0, 4); return ok.dump(); }
        if (act == "setReflex" && cmd.has("mode")) { self->requestedReflexMode = std::clamp(cmd["mode"].asInt(2), 0, 2); return ok.dump(); }
        if ((act == "setReconstructMode" || act == "setReconstruct") && cmd.has("mode")) {
            ReconstructMode rm = ReconstructMode::Svgf;
            if (cmd["mode"].type == Json::Type::String) {
                if (!parseReconstructMode(cmd["mode"].asStr(""), rm)) {
                    Json err = Json::object();
                    err["ok"] = Json(false);
                    err["error"] = Json("Unknown reconstruct mode (use raw|svgf|nrd_reblur|nrd_relax|dlss_rr)");
                    return err.dump();
                }
            } else {
                rm = ReconstructMode(std::clamp(cmd["mode"].asInt(1), 0, int(kReconstructModeCount - 1)));
            }
            self->requestedReconstructMode = int(rm);
            ok["mode"] = Json(reconstructModeId(rm));
            return ok.dump();
        }
        if ((act == "setUpscalerMode" || act == "setAA") && (cmd.has("mode") || cmd.has("preset"))) {
            if (cmd.has("mode")) {
                UpscalerMode um = UpscalerMode::Taa;
                if (cmd["mode"].type == Json::Type::String) {
                    if (!parseUpscalerMode(cmd["mode"].asStr(""), um)) {
                        Json err = Json::object();
                        err["ok"] = Json(false);
                        err["error"] = Json("Unknown upscaler mode (use none|taa|dlss_rr|dlss_sr|fsr|xess)");
                        return err.dump();
                    }
                } else {
                    um = UpscalerMode(std::clamp(cmd["mode"].asInt(1), 0, int(kUpscalerModeCount - 1)));
                }
                self->requestedUpscalerMode = int(um);
                ok["mode"] = Json(upscalerModeId(um));
            }
            if (cmd.has("preset")) {
                UpscalerPreset pr = UpscalerPreset::NativeAA;
                if (cmd["preset"].type == Json::Type::String) {
                    if (!parseUpscalerPreset(cmd["preset"].asStr(""), pr)) {
                        Json err = Json::object();
                        err["ok"] = Json(false);
                        err["error"] = Json("Unknown upscaler preset (use native_aa|quality|balanced|performance|ultra_perf)");
                        return err.dump();
                    }
                } else {
                    pr = UpscalerPreset(std::clamp(cmd["preset"].asInt(0), 0, 4));
                }
                self->requestedUpscalerPreset = int(pr);
                ok["preset"] = Json(upscalerPresetId(pr));
            }
            return ok.dump();
        }
        if ((act == "setFrameGenMode" || act == "setFrameGen") && (cmd.has("mode") || cmd.has("mult"))) {
            if (cmd.has("mode")) {
                FrameGenMode fgm = FrameGenMode::Off;
                if (cmd["mode"].type == Json::Type::String) {
                    if (!parseFrameGenMode(cmd["mode"].asStr(""), fgm)) {
                        Json err = Json::object();
                        err["ok"] = Json(false);
                        err["error"] = Json("Unknown frameGen mode (use off|dlss_g|fsr_fg|xess_fg)");
                        return err.dump();
                    }
                } else {
                    fgm = FrameGenMode(std::clamp(cmd["mode"].asInt(0), 0, int(kFrameGenModeCount - 1)));
                }
                self->requestedFrameGenMode = int(fgm);
                ok["mode"] = Json(frameGenModeId(fgm));
            }
            if (cmd.has("mult")) {
                int m = sanitizeFrameGenMult(cmd["mult"].asInt(2));
                self->requestedFrameGenMult = m;
                ok["mult"] = Json(m);
            }
            return ok.dump();
        }
        if (act == "setMfgUnlocker" && cmd.has("enabled")) {
            bool en = cmd["enabled"].asBool(false);
            self->requestedMfgUnlocker = en ? 1 : 0;
            ok["enabled"] = Json(en);
            ok["restartRequired"] = Json(en != self->mfgUnlockerLoaded.load());
            return ok.dump();
        }
        if ((act == "setLatencyMode" || act == "setLatency") && cmd.has("mode")) {
            LatencyMode lm = LatencyMode::Off;
            if (cmd["mode"].type == Json::Type::String) {
                if (!parseLatencyMode(cmd["mode"].asStr(""), lm)) {
                    Json err = Json::object();
                    err["ok"] = Json(false);
                    err["error"] = Json("Unknown latency mode (use off|reflex|reflex_boost|antilag2|latewarp)");
                    return err.dump();
                }
            } else {
                lm = LatencyMode(std::clamp(cmd["mode"].asInt(0), 0, int(kLatencyModeCount - 1)));
            }
            self->requestedLatencyMode = int(lm);
            ok["mode"] = Json(latencyModeId(lm));
            return ok.dump();
        }
        if (act == "setSpp" && cmd.has("spp")) { self->requestedPtSpp = std::clamp(cmd["spp"].asInt(1), 1, 8); return ok.dump(); }
        if (act == "setBounces" && cmd.has("bounces")) { self->requestedPtBounces = std::clamp(cmd["bounces"].asInt(2), 1, 4); return ok.dump(); }
        if (act == "setDebug" && cmd.has("mode") && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            self->scene->env.debugMode = std::clamp(cmd["mode"].asInt(0), 0, 7);
            return ok.dump();
        }
        if (act == "setCamera" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            Vec3 p = cmd.has("position") ? jsonToVec3(cmd["position"], self->scene->camera.position) : self->scene->camera.position;
            float y = cmd.has("yaw") ? cmd["yaw"].asFloat(self->scene->camera.yaw) : self->scene->camera.yaw;
            float pt = cmd.has("pitch") ? cmd["pitch"].asFloat(self->scene->camera.pitch) : self->scene->camera.pitch;
            float rl = cmd.has("roll") ? cmd["roll"].asFloat(self->scene->camera.roll) : self->scene->camera.roll;
            float fv = cmd.has("fov") ? cmd["fov"].asFloat(self->scene->camera.fovDeg) : self->scene->camera.fovDeg;
            self->camOverrideX = p.x; self->camOverrideY = p.y; self->camOverrideZ = p.z;
            self->camOverrideYaw = y; self->camOverridePitch = pt;
            self->camOverrideRoll = rl; self->camOverrideFov = fv;
            self->camOverrideHasRoll = cmd.has("roll");
            self->camOverrideHasFov = cmd.has("fov");
            self->cameraOverridePending = true;
            self->scene->camera.position = p; self->scene->camera.yaw = y; self->scene->camera.pitch = pt;
            self->scene->camera.roll = rl; self->scene->camera.fovDeg = fv;
            self->scene->resetHistory = true;
            return ok.dump();
        }
        if (act == "setEnv" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            auto& e = self->scene->env;
            if (cmd.has("infiniteGround")) e.infiniteGround = cmd["infiniteGround"].asBool(e.infiniteGround);
            if (cmd.has("groundMaterial")) e.groundMaterial = cmd["groundMaterial"].asStr(e.groundMaterial);
            if (cmd.has("sunIntensity")) e.sunIntensity = cmd["sunIntensity"].asFloat(e.sunIntensity);
            if (cmd.has("sunDir")) e.sunDir = normalize(jsonToVec3(cmd["sunDir"], e.sunDir));
            if (cmd.has("exposure")) e.exposure = cmd["exposure"].asFloat(e.exposure);
            if (cmd.has("hdriYaw")) e.hdriYaw = cmd["hdriYaw"].asFloat(e.hdriYaw);
            if (cmd.has("giStrength")) e.giStrength = cmd["giStrength"].asFloat(e.giStrength);
            if (cmd.has("reflStrength")) e.reflStrength = cmd["reflStrength"].asFloat(e.reflStrength);
            if (cmd.has("sunSpecScale")) e.sunSpecScale = cmd["sunSpecScale"].asFloat(e.sunSpecScale);
            if (cmd.has("hdriExposure")) e.hdriExposure = cmd["hdriExposure"].asFloat(e.hdriExposure);
            if (cmd.has("hazeDensity")) e.hazeDensity = cmd["hazeDensity"].asFloat(e.hazeDensity);
            if (cmd.has("bloomStrength")) e.bloomStrength = cmd["bloomStrength"].asFloat(e.bloomStrength);
            if (cmd.has("toneMapMode")) {
                if (cmd["toneMapMode"].type == Json::Type::String) {
                    std::string tm = cmd["toneMapMode"].asStr("agx");
                    if (tm == "aces" || tm == "ACES") e.toneMapMode = 1;
                    else if (tm == "pbr" || tm == "neutral" || tm == "khronos") e.toneMapMode = 2;
                    else if (tm == "reinhard") e.toneMapMode = 3;
                    else e.toneMapMode = 0;
                } else {
                    e.toneMapMode = std::clamp(cmd["toneMapMode"].asInt(e.toneMapMode), 0, 3);
                }
                self->scene->colorGradingDirty = true;
            }
            if (cmd.has("skyMode")) {
                if (cmd["skyMode"].type == Json::Type::String) {
                    std::string sm = cmd["skyMode"].asStr("hdri");
                    e.skyMode = (sm == "procedural" || sm == "nishita") ? 1 : 0;
                } else {
                    e.skyMode = cmd["skyMode"].asInt(e.skyMode) != 0 ? 1 : 0;
                }
            }
            bool sunAnglesChanged = false;
            if (cmd.has("sunElevation")) { e.sunElevation = std::clamp(cmd["sunElevation"].asFloat(e.sunElevation), -10.0f, 89.0f); sunAnglesChanged = true; }
            if (cmd.has("sunAzimuth"))   { e.sunAzimuth   = cmd["sunAzimuth"].asFloat(e.sunAzimuth); sunAnglesChanged = true; }
            if (sunAnglesChanged && !cmd.has("sunDir")) e.updateSunDirFromAngles();
            if (cmd.has("turbidity")) e.turbidity = std::clamp(cmd["turbidity"].asFloat(e.turbidity), 1.0f, 10.0f);
            if (cmd.has("lutName")) {
                std::string nl = cmd["lutName"].asStr("None");
                if (nl != e.lutName) { e.lutName = nl; self->scene->lutDirty = true; }
            }
            if (cmd.has("lutIntensity")) {
                e.lutIntensity = std::clamp(cmd["lutIntensity"].asFloat(e.lutIntensity), 0.0f, 1.0f);
                self->scene->colorGradingDirty = true;
            }
            self->scene->resetHistory = true;
            return ok.dump();
        }
        if (act == "step") {
            std::lock_guard<std::mutex> stepLk(self->stepReqMtx);
            self->paused.store(true);
            float dt = std::clamp(cmd["dt"].asFloat(0.016f), 0.0001f, 0.25f);
            int frames = std::clamp(cmd["frames"].asInt(1), 1, 600);
            uint64_t reqId = self->stepRequestId.fetch_add(1) + 1;
            self->stepDt.store(dt);
            self->stepFramesRemaining.store(frames);
            bool done = false;
            for (int i = 0; i < 500 && self->running.load(); ++i) {
                if (self->stepCompletedId.load() >= reqId) { done = true; break; }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            Json resp = Json::object();
            resp["ok"] = Json(done);
            resp["frames"] = Json(frames);
            resp["dt"] = Json(dt);
            resp["frameId"] = Json(double(self->frameId.load()));
            if (!done) resp["error"] = Json("step timeout");
            return resp.dump();
        }
        if (act == "injectInput") {
            std::lock_guard<std::mutex> lk(self->inputMtx);
            if (cmd.has("clear") && cmd["clear"].asBool(false)) {
                std::memset(self->syntheticKeys, 0, sizeof(self->syntheticKeys));
            }
            if (cmd.has("key")) {
                std::string k = cmd["key"].asStr("");
                bool pressed = cmd["pressed"].asBool(true);
                int vk = 0;
                if (k.size() == 1) {
                    char c = k[0];
                    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
                    vk = int(uint8_t(c));
                } else if (k == "Shift" || k == "SHIFT" || k == "LShift") vk = RS_KEY_SHIFT;
                else if (k == "Ctrl" || k == "CTRL" || k == "Control") vk = RS_KEY_CONTROL;
                else if (k == "Space" || k == "SPACE") vk = RS_KEY_SPACE;
                else if (k == "Up") vk = RS_KEY_UP;
                else if (k == "Down") vk = RS_KEY_DOWN;
                else if (k == "Left") vk = RS_KEY_LEFT;
                else if (k == "Right") vk = RS_KEY_RIGHT;
                if (vk > 0 && vk < 256) self->syntheticKeys[vk] = pressed;
            }
            if (cmd.has("mouseDx")) self->syntheticMouseDx += cmd["mouseDx"].asFloat(0.0f);
            if (cmd.has("mouseDy")) self->syntheticMouseDy += cmd["mouseDy"].asFloat(0.0f);
            return ok.dump();
        }
        if (act == "spawn" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            if (self->scene->objects.size() >= MAX_OBJECTS) {
                Json err = Json::object();
                err["ok"] = Json(false);
                err["error"] = Json("Scene exceeds MAX_OBJECTS (" + std::to_string(MAX_OBJECTS) + ")");
                return err.dump();
            }
            if (cmd.has("prefab") && !cmd["prefab"].asStr("").empty()) {
                uint32_t rootId = 0;
                std::string perr;
                if (!self->scene->instantiatePrefabLocked(cmd["prefab"].asStr(""), cmd, self->scene->sceneBaseDir, rootId, &perr)) {
                    Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json(perr);
                    return err.dump();
                }
                ok["id"] = Json(int(rootId));
                return ok.dump();
            }
            ObjectDef o;
            std::string oerr;
            if (!self->scene->tryParseObjectJson(cmd, o, &oerr)) {
                Json err = Json::object();
                err["ok"] = Json(false);
                err["error"] = Json(oerr.empty() ? "Invalid object specification" : oerr);
                return err.dump();
            }
            if (o.name.empty()) o.name = "obj_" + std::to_string(self->scene->objects.size());
            self->scene->objects.push_back(o);
            self->scene->geometryDirty = true; self->scene->dirty = true; self->scene->resetHistory = true;
            ok["id"] = Json(int(o.id));
            return ok.dump();
        }
        if (act == "spawnPrefab" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            std::string pf = cmd["prefab"].asStr(cmd["path"].asStr(""));
            uint32_t rootId = 0;
            std::string perr;
            if (!self->scene->instantiatePrefabLocked(pf, cmd, self->scene->sceneBaseDir, rootId, &perr)) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json(perr);
                return err.dump();
            }
            ok["id"] = Json(int(rootId));
            return ok.dump();
        }
        if (act == "setComponent" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            uint32_t cid = uint32_t(cmd["id"].asInt(0));
            std::string n = cmd["name"].asStr("");
            std::string cname = cmd["component"].asStr("");
            if (cname.empty()) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Missing component name");
                return err.dump();
            }
            bool found = false;
            for (auto& o : self->scene->objects) {
                if ((cid != 0 && o.id == cid) || (!n.empty() && o.name == n)) {
                    o.components[cname] = cmd["data"].dump();
                    found = true;
                    break;
                }
            }
            if (!found) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Object not found");
                return err.dump();
            }
            return ok.dump();
        }
        if (act == "addTag" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            uint32_t cid = uint32_t(cmd["id"].asInt(0));
            std::string n = cmd["name"].asStr("");
            std::string tag = cmd["tag"].asStr("");
            bool found = false;
            for (auto& o : self->scene->objects) {
                if ((cid != 0 && o.id == cid) || (!n.empty() && o.name == n)) {
                    if (!tag.empty() && std::find(o.tags.begin(), o.tags.end(), tag) == o.tags.end()) {
                        o.tags.push_back(tag);
                    }
                    found = true;
                    break;
                }
            }
            if (!found) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Object not found");
                return err.dump();
            }
            return ok.dump();
        }
        if (act == "exportProcMesh") {
            std::string outPath = cmd["path"].asStr("");
            Json spec = cmd;
            if (!cmd.has("ops") && self->scene) {
                std::lock_guard<std::mutex> lk(self->scene->mtx);
                uint32_t cid = uint32_t(cmd["id"].asInt(0));
                std::string n = cmd["name"].asStr("");
                for (const auto& o : self->scene->objects) {
                    if ((cid != 0 && o.id == cid) || (!n.empty() && o.name == n)) {
                        if (!o.procSpecJson.empty()) {
                            spec = Json::parse(o.procSpecJson);
                        }
                        break;
                    }
                }
            }
            ProcMesh pm;
            std::string perr;
            if (!mesh_ops::buildProceduralMesh(spec, pm, &perr) || !mesh_ops::exportProcMeshObj(pm, outPath, &perr)) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json(perr);
                return err.dump();
            }
            ok["path"] = Json(outPath);
            ok["triangles"] = Json(int(pm.indices.size() / 3));
            return ok.dump();
        }
        if (act == "emitEvent" && self->eventBus) {
            std::string topic = cmd["topic"].asStr("");
            if (topic.empty()) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Missing topic");
                return err.dump();
            }
            std::string payload = cmd.has("payload") ? cmd["payload"].dump() : "{}";
            uint64_t seq = self->eventBus->emit(topic, payload);
            ok["seq"] = Json(int(seq));
            return ok.dump();
        }
        if (act == "setInputContext" && self->inputMap) {
            std::string ctx = cmd["context"].asStr("default");
            self->inputMap->setContext(ctx);
            ok["context"] = Json(self->inputMap->getContext());
            return ok.dump();
        }
        if (act == "bindAction" && self->inputMap) {
            std::string ctx = cmd["context"].asStr("default");
            std::string action = cmd["name"].asStr(cmd["actionName"].asStr(""));
            int keyCode = cmd["key"].asInt(0);
            if (action.empty() || keyCode <= 0) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Missing name or key");
                return err.dump();
            }
            self->inputMap->bindAction(ctx, action, keyCode);
            return ok.dump();
        }
        if (act == "remove" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            std::string name = cmd["name"].asStr("");
            self->scene->objects.erase(std::remove_if(self->scene->objects.begin(), self->scene->objects.end(),
                [&](const ObjectDef& o) { return o.name == name; }), self->scene->objects.end());
            self->scene->geometryDirty = true; self->scene->dirty = true; self->scene->resetHistory = true;
            return ok.dump();
        }
        if (act == "setParent" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            uint32_t cid = uint32_t(cmd["id"].asInt(0));
            if (cid == 0 && cmd.has("name")) {
                std::string n = cmd["name"].asStr("");
                for (const auto& o : self->scene->objects) if (o.name == n) { cid = o.id; break; }
            }
            uint32_t pid = uint32_t(cmd["parentId"].asInt(0));
            if (pid == 0 && cmd.has("parent")) {
                std::string pn = cmd["parent"].asStr("");
                for (const auto& o : self->scene->objects) if (o.name == pn) { pid = o.id; break; }
            }
            bool found = false;
            if (cid != 0 && cid != pid) {
                bool cycle = false;
                uint32_t cur = pid;
                for (int d = 0; d < 16 && cur != 0; ++d) {
                    if (cur == cid) { cycle = true; break; }
                    const ObjectDef* p = self->scene->findObjectByIdLocked(cur);
                    if (!p) break;
                    cur = p->parentId;
                }
                if (!cycle && (pid == 0 || self->scene->findObjectByIdLocked(pid) != nullptr)) {
                    for (auto& o : self->scene->objects) {
                        if (o.id == cid) {
                            o.parentId = pid;
                            self->scene->geometryDirty = true; self->scene->dirty = true;
                            found = true;
                            break;
                        }
                    }
                }
            }
            if (!found) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Invalid child or parent object");
                return err.dump();
            }
            ok["id"] = Json(int(cid)); ok["parentId"] = Json(int(pid));
            return ok.dump();
        }
        if (act == "setVisible" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            uint32_t cid = uint32_t(cmd["id"].asInt(0));
            std::string n = cmd["name"].asStr("");
            bool vis = cmd["visible"].asBool(true);
            bool found = false;
            for (auto& o : self->scene->objects) {
                if ((cid != 0 && o.id == cid) || (!n.empty() && o.name == n)) {
                    o.visible = vis;
                    self->scene->geometryDirty = true; self->scene->dirty = true; self->scene->resetHistory = true;
                    found = true;
                    break;
                }
            }
            if (!found) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Object not found");
                return err.dump();
            }
            return ok.dump();
        }
        if (act == "setMaterial" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            uint32_t cid = uint32_t(cmd["id"].asInt(0));
            std::string n = cmd["name"].asStr("");
            std::string mat = cmd["material"].asStr("");
            bool found = false;
            for (auto& o : self->scene->objects) {
                if ((cid != 0 && o.id == cid) || (!n.empty() && o.name == n)) {
                    o.material = mat.empty() ? "default" : mat;
                    o.hasMaterialOverride = !mat.empty();
                    self->scene->geometryDirty = true; self->scene->dirty = true;
                    found = true;
                    break;
                }
            }
            if (!found) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Object not found");
                return err.dump();
            }
            return ok.dump();
        }
        if (act == "raycast" && self->scene) {
            Vec3 origin = jsonToVec3(cmd["origin"], self->scene->camera.position);
            Vec3 dir = jsonToVec3(cmd["dir"], {0, 0, -1});
            float maxDist = cmd["maxDist"].asFloat(500.0f);
            uint32_t mask = cmd.has("layerMask") ? uint32_t(cmd["layerMask"].asInt(-1)) : 0xFFFFFFFFu;
            RaycastHit hit{};
            bool didHit = self->scene->raycast(origin, dir, maxDist, mask, hit);
            ok["hit"] = Json(didHit);
            if (didHit) {
                ok["objectId"] = Json(int(hit.objectId));
                ok["distance"] = Json(hit.distance);
                ok["position"] = vec3ToJson(hit.position);
                ok["normal"] = vec3ToJson(hit.normal);
            }
            return ok.dump();
        }
        if (act == "saveScene" && self->scene) {
            std::string path = cmd["path"].asStr("");
            std::string serr;
            if (!self->scene->saveToFile(path, &serr)) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json(serr);
                return err.dump();
            }
            ok["path"] = Json(path);
            return ok.dump();
        }
        if (act == "setUiHtml" && self->htmlUi) {
            std::string html = cmd["html"].asStr("");
            std::string path = cmd["path"].asStr("");
            bool loaded = false;
            if (!html.empty()) loaded = self->htmlUi->loadHtml(html, path);
            else if (!path.empty()) loaded = self->htmlUi->loadFile(path);
            if (!loaded) {
                Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Failed to load HTML UI");
                return err.dump();
            }
            ok["loaded"] = Json(true);
            return ok.dump();
        }
        if (act == "setUiVar" && self->htmlUi) {
            if (cmd.has("key")) {
                self->htmlUi->setVar(cmd["key"].asStr(""), cmd["value"].asStr(""));
            }
            if (cmd.has("vars") && cmd["vars"].type == Json::Type::Object) {
                for (const auto& kv : cmd["vars"].oval) {
                    self->htmlUi->setVar(kv.first, kv.second.asStr(""));
                }
            }
            return ok.dump();
        }
        if (act == "clearUi" && self->htmlUi) {
            self->htmlUi->clear();
            return ok.dump();
        }
        if (act == "addRigidBody" && self->physicsWorld) {
            PhysicsBodyDef def{};
            def.objectId = uint32_t(cmd["objectId"].asInt(0));
            std::string objName = cmd["name"].asStr("");
            if (self->scene) {
                std::lock_guard<std::mutex> lk(self->scene->mtx);
                for (const auto& o : self->scene->objects) {
                    if ((def.objectId != 0 && o.id == def.objectId) || (!objName.empty() && o.name == objName)) {
                        def.objectId = o.id;
                        def.position = o.position;
                        def.halfExtents = o.size * 0.5f;
                        break;
                    }
                }
            }
            if (cmd.has("position")) def.position = jsonToVec3(cmd["position"], def.position);
            if (cmd.has("velocity")) def.velocity = jsonToVec3(cmd["velocity"], def.velocity);
            if (cmd.has("halfExtents")) def.halfExtents = jsonToVec3(cmd["halfExtents"], def.halfExtents);
            std::string m = cmd["motion"].asStr("dynamic");
            if (m == "static") def.motion = BodyMotionType::Static;
            else if (m == "kinematic") def.motion = BodyMotionType::Kinematic;
            else def.motion = BodyMotionType::Dynamic;
            def.isTrigger = cmd["isTrigger"].asBool(false);
            def.isSphere = cmd["isSphere"].asBool(false);
            def.radius = cmd["radius"].asFloat(0.5f);
            def.mass = cmd["mass"].asFloat(1.0f);
            def.restitution = cmd["restitution"].asFloat(0.25f);
            def.friction = cmd["friction"].asFloat(0.5f);
            self->physicsWorld->upsertBody(def);
            ok["objectId"] = Json(int(def.objectId));
            return ok.dump();
        }
        if (act == "removeRigidBody" && self->physicsWorld) {
            self->physicsWorld->removeBody(uint32_t(cmd["objectId"].asInt(0)));
            return ok.dump();
        }
        if (act == "applyImpulse" && self->physicsWorld) {
            uint32_t oid = uint32_t(cmd["objectId"].asInt(0));
            Vec3 imp = jsonToVec3(cmd["impulse"], {0, 0, 0});
            bool applied = self->physicsWorld->applyImpulse(oid, imp);
            ok["applied"] = Json(applied);
            return ok.dump();
        }
        if (act == "setPhysicsGravity" && self->physicsWorld) {
            if (cmd.has("gravity")) self->physicsWorld->setGravity(jsonToVec3(cmd["gravity"], {0, -9.81f, 0}));
            if (cmd.has("groundPlane")) self->physicsWorld->setGroundPlane(cmd["groundPlane"].asBool(true), cmd["groundY"].asFloat(0.0f));
            return ok.dump();
        }
        if (act == "playAnim") {
            std::string name = cmd["object"].asStr("");
            int clip = cmd["clip"].asInt(0);
            float speed = cmd["speed"].asFloat(1.0f);
            bool loop = cmd["loop"].asBool(true);
            bool playing = cmd["playing"].asBool(true);
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            bool found = false;
            for (auto& o : self->scene->objects) {
                if (o.name == name) {
                    o.animClip = clip;
                    o.animSpeed = speed;
                    o.animLoop = loop;
                    o.animPlaying = playing;
                    if (cmd.has("time")) o.animTime = cmd["time"].asFloat(0.0f);
                    found = true;
                    break;
                }
            }
            if (!found) { ok["ok"] = false; ok["error"] = "object not found"; }
            return ok.dump();
        }
        if (act == "undo") {
            ok["undone"] = self->scene->undo();
            return ok.dump();
        }
        if (act == "redo") {
            ok["redone"] = self->scene->redo();
            return ok.dump();
        }
        if (act == "playSound" && self->audioEngine) {
            std::string clip = cmd["clip"].asStr("beep");
            if (cmd.has("wavPath")) {
                self->audioEngine->loadWavClip(clip, cmd["wavPath"].asStr(""));
            } else if (cmd.has("synthFreq")) {
                self->audioEngine->registerSynthTone(clip, cmd["synthFreq"].asFloat(440.0f), cmd["synthDuration"].asFloat(0.25f));
            }
            bool spatial = cmd["spatial"].asBool(true);
            float vol = cmd["volume"].asFloat(1.0f);
            std::string group = cmd["group"].asStr(spatial ? "sfx" : "ui");
            bool loop = cmd["loop"].asBool(false);
            uint32_t vid = 0;
            if (spatial) {
                Vec3 pos = jsonToVec3(cmd["position"], {0, 0, 0});
                vid = self->audioEngine->play3D(clip, pos, vol, group, loop,
                                               cmd["minDist"].asFloat(1.0f), cmd["maxDist"].asFloat(40.0f));
            } else {
                vid = self->audioEngine->play2D(clip, vol, group, loop);
            }
            ok["voiceId"] = Json(int(vid));
            return ok.dump();
        }
        if (act == "setAudioVolume" && self->audioEngine) {
            self->audioEngine->setGroupVolume(cmd["group"].asStr("master"), cmd["volume"].asFloat(1.0f));
            return ok.dump();
        }
        if (self->addonHost) {
            std::string addonResp;
            if (self->addonHost->enqueueHttpCommand(act, body, addonResp)) {
                return addonResp;
            }
        }
        Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Unknown action: " + act);
        return err.dump();
    }

    void handleClient(SocketHandle cs) {
#ifdef _WIN32
        DWORD tv = 3000;
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
#else
        struct timeval tv{};
        tv.tv_sec = 3;
        tv.tv_usec = 0;
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif
        std::string req;
        char buf[4096];
        int headerEnd = -1, contentLen = 0;
        while (true) {
            auto n = ::recv(cs, buf, sizeof(buf), 0);
            if (n <= 0) break;
            req.append(buf, size_t(n));
            if (headerEnd < 0) {
                size_t pos = req.find("\r\n\r\n");
                if (pos != std::string::npos) {
                    headerEnd = int(pos + 4);
                    size_t clPos = req.find("Content-Length:");
                    if (clPos == std::string::npos) clPos = req.find("content-length:");
                    if (clPos != std::string::npos) contentLen = std::atoi(req.c_str() + clPos + 15);
                }
            }
            if (headerEnd >= 0 && int(req.size()) >= headerEnd + contentLen) break;
        }
        if (req.empty()) { closeClientSocket(cs); return; }
        std::istringstream iss(req);
        std::string method, path; iss >> method >> path;
        std::string body = (headerEnd >= 0 && headerEnd <= int(req.size())) ? req.substr(headerEnd) : "";

        if (method == "GET" && path == "/api/state") {
            Json st = Json::object();
            st["engine"] = Json("RaySeed");
            st["gpu"] = Json(gpuName);
            st["fps"] = Json(currentFps.load());
            st["baseFps"] = Json(currentFps.load());
            st["generatedFps"] = Json(generatedFps.load());
            st["frameMs"] = Json(currentFrameMs.load());
            st["outputFrameMs"] = Json(outputFrameMs.load());
            st["frameGenActive"] = Json(frameGenActive.load());
            st["latewarpDeg"] = Json(latewarpDeg.load());
            st["frameId"] = Json(double(frameId.load()));
            st["renderW"] = Json(int(renderW.load()));
            st["renderH"] = Json(int(renderH.load()));
            st["displayW"] = Json(int(displayW.load()));
            st["displayH"] = Json(int(displayH.load()));
            st["dlssMode"] = Json(dlssMode.load());
            st["reflexMode"] = Json(reflexMode.load());
            st["hwRt"] = Json(hwRtSupported.load());
            st["dlssRR"] = Json(dlssRRSupported.load());
            st["nrdSupported"] = Json(nrdSupported.load());
            st["fsrSupported"] = Json(fsrSupported.load());
            ReconstructMode curRm = ReconstructMode(reconstructMode.load());
            ReconstructMode effRm = ReconstructMode(effectiveReconstructMode.load());
            st["reconstructMode"] = Json(int(curRm));
            st["reconstructModeName"] = Json(reconstructModeId(curRm));
            st["requestedReconstructMode"] = Json(reconstructModeId(curRm));
            st["effectiveReconstructMode"] = Json(reconstructModeId(effRm));
            st["fallbackReason"] = Json(fallbackReasonFromCode(fallbackReasonCode.load()));

            UpscalerMode reqUm = UpscalerMode(upscalerMode.load());
            UpscalerMode effUm = UpscalerMode(effectiveUpscalerMode.load());
            UpscalerPreset uPr = UpscalerPreset(upscalerPreset.load());
            FrameGenMode reqFg = FrameGenMode(frameGenMode.load());
            FrameGenMode effFg = FrameGenMode(effectiveFrameGenMode.load());
            LatencyMode reqLm  = LatencyMode(latencyMode.load());
            std::string uFb, fgFb, effLatStr, latFb;
            {
                std::lock_guard<std::mutex> lk(layerStateMtx);
                uFb = upscalerFallbackReason;
                fgFb = frameGenFallbackReason;
                effLatStr = effectiveLatencyModeStr;
                latFb = latencyFallbackReason;
            }
            st["requestedUpscalerMode"] = Json(upscalerModeId(reqUm));
            st["effectiveUpscalerMode"] = Json(upscalerModeId(effUm));
            st["upscalerPreset"]        = Json(upscalerPresetId(uPr));
            st["upscalerFallbackReason"] = Json(uFb);
            st["requestedFrameGenMode"] = Json(frameGenModeId(reqFg));
            st["effectiveFrameGenMode"] = Json(frameGenModeId(effFg));
            st["requestedFrameGenMult"] = Json(frameGenMult.load());
            st["effectiveFrameGenMult"] = Json(effectiveFrameGenMult.load());
            st["frameGenFallbackReason"] = Json(fgFb);
            st["requestedLatencyMode"]  = Json(latencyModeId(reqLm));
            st["effectiveLatencyMode"]  = Json(effLatStr);
            st["latencyFallbackReason"] = Json(latFb);

            Json caps = Json::object();
            caps["taa"]            = Json(true);
            caps["dlssRR"]         = Json(dlssRRSupported.load());
            caps["dlssSR"]         = Json(dlssSRSupported.load());
            caps["fsr"]            = Json(fsrSupported.load());
            caps["xess"]           = Json(xessSupported.load());
            caps["dlssG"]          = Json(dlssGSupported.load());
            caps["dlssGMaxMult"]   = Json(dlssGMaxMult.load());
            caps["mfgUnlocker"]    = Json(mfgUnlockerAvailable.load());
            caps["fsrFg"]          = Json(fsrFgSupported.load());
            caps["xessFg"]         = Json(xessFgSupported.load());
            caps["reflex1"]        = Json(reflexSupported.load());
            caps["antiLag2"]       = Json(antiLag2Supported.load());
            caps["latewarpNgx"]    = Json(latewarpNgxSupported.load());
            caps["latewarpShader"] = Json(latewarpShaderSupported.load());
            st["caps"] = caps;
            st["mfgUnlockerEnabled"] = Json(mfgUnlockerEnabled.load());
            st["mfgUnlockerLoaded"]  = Json(mfgUnlockerLoaded.load());

            st["paused"] = Json(paused.load());
            st["ptSpp"] = Json(ptSpp.load());
            st["ptBounces"] = Json(ptBounces.load());
            Json timings = Json::object();
            timings["valid"]        = Json(gpuTimingsValid.load());
            timings["GBuffer"]      = Json(gpuMsGBuffer.load());
            timings["PathTrace"]    = Json(gpuMsPathTrace.load());
            timings["Reconstruct"]  = Json(gpuMsReconstruct.load());
            timings["AutoExposure"] = Json(gpuMsAutoExp.load());
            timings["PostProcess"]  = Json(gpuMsPost.load());
            timings["Total"]        = Json(gpuMsTotal.load());
            st["gpuPassTimingsMs"]  = timings;
            st["vramAllocatedMb"]   = Json(vramAllocatedMb.load());
            if (inputMap) st["inputContext"] = Json(inputMap->getContext());
            if (scene) {
                std::lock_guard<std::mutex> lk(scene->mtx);
                st["title"] = Json(scene->title);
                st["objectCount"] = Json(int(scene->objects.size()));
                st["cameraPos"] = vec3ToJson(scene->camera.position);
                st["yaw"] = Json(scene->camera.yaw);
                st["pitch"] = Json(scene->camera.pitch);
                st["infiniteGround"] = Json(scene->env.infiniteGround);
            }
            std::string out = st.dump();
            sendHttp(cs, 200, "application/json", out.data(), out.size());
        } else if (method == "GET" && (path == "/api/objects" || path.rfind("/api/objects?", 0) == 0)) {
            bool full = (path.find("full=1") != std::string::npos || path.find("full=true") != std::string::npos);
            Json arr = Json::array();
            if (scene) {
                std::lock_guard<std::mutex> lk(scene->mtx);
                for (const auto& o : scene->objects) {
                    Json jo = Json::object();
                    jo["id"] = Json(int(o.id));
                    jo["name"] = Json(o.name); jo["type"] = Json(o.type);
                    jo["position"] = vec3ToJson(o.position); jo["material"] = Json(o.material);
                    jo["parentId"] = Json(int(o.parentId));
                    jo["visible"] = Json(o.visible);
                    if (!o.prefabPath.empty()) jo["prefab"] = Json(o.prefabPath);
                    if (!o.tags.empty()) {
                        Json jt = Json::array();
                        for (const auto& t : o.tags) jt.push(Json(t));
                        jo["tags"] = jt;
                    }
                    if (full) {
                        jo["size"] = vec3ToJson(o.size);
                        jo["rotation"] = vec3ToJson(o.rotation);
                        if (o.maxDrawDist > 0.0f) jo["maxDrawDist"] = Json(o.maxDrawDist);
                        if (!o.sourceChunkPath.empty()) jo["sourceChunk"] = Json(o.sourceChunkPath);
                        if (!o.procSpecJson.empty()) {
                            try { jo["procSpec"] = Json::parse(o.procSpecJson); } catch (...) {}
                        }
                        if (!o.components.empty()) {
                            Json jc = Json::object();
                            for (const auto& kv : o.components) {
                                try { jc[kv.first] = Json::parse(kv.second); }
                                catch (...) { jc[kv.first] = Json(kv.second); }
                            }
                            jo["components"] = jc;
                        }
                    }
                    arr.push(jo);
                }
            }
            std::string out = arr.dump();
            sendHttp(cs, 200, "application/json", out.data(), out.size());
        } else if (method == "GET" && (path == "/api/events" || path.rfind("/api/events?", 0) == 0)) {
            uint64_t sinceSeq = 0;
            std::string topic;
            size_t sq = path.find("since=");
            if (sq != std::string::npos) sinceSeq = uint64_t(std::strtoull(path.c_str() + sq + 6, nullptr, 10));
            size_t tq = path.find("topic=");
            if (tq != std::string::npos) {
                topic = path.substr(tq + 6);
                size_t amp = topic.find('&');
                if (amp != std::string::npos) topic = topic.substr(0, amp);
            }
            Json arr = Json::array();
            if (eventBus) {
                for (const auto& ev : eventBus->recent(sinceSeq, topic)) {
                    Json je = Json::object();
                    je["seq"] = Json(int(ev.seq));
                    je["topic"] = Json(ev.topic);
                    try { je["payload"] = Json::parse(ev.payloadJson); }
                    catch (...) { je["payload"] = Json(ev.payloadJson); }
                    arr.push(je);
                }
            }
            std::string out = arr.dump();
            sendHttp(cs, 200, "application/json", out.data(), out.size());
        } else if (method == "GET" && path == "/api/input") {
            std::string out = inputMap ? inputMap->toJson().dump() : "{}";
            sendHttp(cs, 200, "application/json", out.data(), out.size());
        } else if (method == "GET" && path == "/api/ui") {
            std::string out = htmlUi ? htmlUi->toDebugJson().dump() : "{\"loaded\":false}";
            sendHttp(cs, 200, "application/json", out.data(), out.size());
        } else if (method == "GET" && path == "/api/audio") {
            std::string out = audioEngine ? audioEngine->toStatusJson().dump() : "{\"activeVoices\":0}";
            sendHttp(cs, 200, "application/json", out.data(), out.size());
        } else if (method == "GET" && path.rfind("/api/screenshot", 0) == 0) {
            std::lock_guard<std::mutex> reqLk(screenshotReqMtx);
            int pass = -1;
            size_t qp = path.find("pass=");
            if (qp != std::string::npos) {
                std::string pv = path.substr(qp + 5);
                size_t amp = pv.find('&');
                if (amp != std::string::npos) pv = pv.substr(0, amp);
                if (pv == "final") pass = 0;
                else if (pv == "normals" || pv == "normal") pass = 3;
                else if (pv == "albedo") pass = 4;
                else if (pv == "roughness") pass = 5;
                else if (pv == "depth") pass = 6;
                else if (pv == "motion" || pv == "motion_vectors") pass = 7;
                else pass = std::atoi(pv.c_str());
            }
            uint64_t reqId = screenshotRequestId.fetch_add(1) + 1;
            screenshotPassOverride = pass;
            screenshotRequested = true;
            bool gotIt = false;
            for (int i = 0; i < 150 && running.load(); ++i) {
                if (screenshotCompletedId.load() >= reqId) { gotIt = true; break; }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            if (gotIt) {
                std::vector<uint8_t> bmp;
                { std::lock_guard<std::mutex> lk(shotMtx); bmp = latestBmp; }
                if (!bmp.empty()) {
                    sendHttp(cs, 200, "image/bmp", bmp.data(), bmp.size());
                } else {
                    std::string e = "{\"ok\":false,\"error\":\"empty screenshot\"}";
                    sendHttp(cs, 500, "application/json", e.data(), e.size());
                }
            } else {
                screenshotRequested = false;
                std::string e = "{\"ok\":false,\"error\":\"screenshot timeout\"}";
                sendHttp(cs, 504, "application/json", e.data(), e.size());
            }
        } else if (method == "POST" && path == "/api/command") {
            std::string out = handleCommand(this, body);
            sendHttp(cs, 200, "application/json", out.data(), out.size());
        } else {
            std::string e = "{\"error\":\"not found\"}";
            sendHttp(cs, 404, "application/json", e.data(), e.size());
        }
        closeClientSocket(cs);
    }

    void serveLoop() {
        while (running) {
            sockaddr_in cli{};
            SockLenType clen = sizeof(cli);
            SocketHandle cs = ::accept(listenSock, reinterpret_cast<sockaddr*>(&cli), &clen);
            if (cs == kInvalidSocket) break;
            reapFinishedClients();
            auto entry = std::make_unique<ClientThread>();
            ClientThread* entryPtr = entry.get();
            {
                std::lock_guard<std::mutex> lk(clientsMtx);
                openClientSocks.push_back(cs);
                entry->thr = std::thread([this, cs, entryPtr]() {
                    handleClient(cs);
                    entryPtr->done.store(true);
                });
                clientThreads.push_back(std::move(entry));
            }
        }
    }
};

} // namespace aether
