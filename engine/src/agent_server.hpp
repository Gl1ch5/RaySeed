#pragma once
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include "json_lite.hpp"
#include "scene.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace aether {

// Clean zero-dependency HTTP/JSON-RPC server for AI agents (http://127.0.0.1:7777).
// Endpoints:
//   GET  /api/state       -> telemetry, camera, environment, renderer status
//   GET  /api/objects     -> compact list of scene objects
//   GET  /api/screenshot  -> BMP frame (optional ?pass=0..6)
//   POST /api/command     -> {"action":"setCamera|spawn|remove|reloadShaders|setDlss|setSpp|setBounces|setDebug|setEnv|setScene", ...}
class AgentServer {
public:
    Scene* scene = nullptr;
    std::atomic<bool> running{false};
    std::atomic<float> currentFps{0.0f};
    std::atomic<float> currentFrameMs{0.0f};
    std::atomic<uint32_t> renderW{1280}, renderH{720}, displayW{1280}, displayH{720};
    std::atomic<int> dlssMode{1}, reflexMode{2}, reconstructMode{0}, rrPreset{0}, ptSpp{1}, ptBounces{2};
    std::atomic<bool> reflexSupported{false}, dlssRRSupported{false}, hwRtSupported{false};

    std::atomic<bool> reloadShadersRequested{false};
    std::atomic<int> requestedDlssMode{-1};
    std::atomic<int> requestedReflexMode{-1};
    std::atomic<int> requestedReconstructMode{-1};
    std::atomic<int> requestedRrPreset{-1};
    std::atomic<int> requestedPtSpp{-1};
    std::atomic<int> requestedPtBounces{-1};
    std::atomic<bool> cameraOverridePending{false};
    std::atomic<float> camOverrideX{0}, camOverrideY{3.2f}, camOverrideZ{10.5f};
    std::atomic<float> camOverrideYaw{0}, camOverridePitch{-0.18f};

    std::atomic<bool> screenshotRequested{false};
    std::atomic<int> screenshotPassOverride{-1};
    std::atomic<bool> screenshotReady{false};
    std::mutex shotMtx;
    std::vector<uint8_t> latestBmp;
    std::string gpuName = "Vulkan GPU";
    int port = 7777;

    bool start(Scene* s, const std::string& gpu, int listenPort = 7777) {
        scene = s; gpuName = gpu; port = listenPort;
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
        listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listenSock == INVALID_SOCKET) return false;
        int opt = 1;
        setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(uint16_t(port));
        if (bind(listenSock, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR || listen(listenSock, 16) == SOCKET_ERROR) {
            closesocket(listenSock); listenSock = INVALID_SOCKET; return false;
        }
        running = true;
        worker = std::thread([this]() { serveLoop(); });
        return true;
    }

    void stop() {
        running = false;
        if (listenSock != INVALID_SOCKET) { closesocket(listenSock); listenSock = INVALID_SOCKET; }
        if (worker.joinable()) worker.join();
        for (int i = 0; i < 100 && activeClients.load() > 0; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        WSACleanup();
    }

    void deliverScreenshot(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h) {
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
        screenshotReady = true;
    }

private:
    SOCKET listenSock = INVALID_SOCKET;
    std::thread worker;
    std::atomic<int> activeClients{0};

    static void sendAll(SOCKET s, const char* ptr, size_t len) {
        size_t sent = 0;
        while (sent < len) {
            int chunk = int(std::min<size_t>(len - sent, 65536));
            int n = send(s, ptr + sent, chunk, 0);
            if (n <= 0) break;
            sent += size_t(n);
        }
    }

    static void sendHttp(SOCKET s, int code, const std::string& ctype, const void* data, size_t len) {
        std::ostringstream hdr;
        hdr << "HTTP/1.1 " << code << " " << (code == 200 ? "OK" : "Bad Request") << "\r\n"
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
        if (act == "setReconstruct" && cmd.has("mode")) { self->requestedReconstructMode = std::clamp(cmd["mode"].asInt(0), 0, 2); return ok.dump(); }
        if (act == "setSpp" && cmd.has("spp")) { self->requestedPtSpp = std::clamp(cmd["spp"].asInt(1), 1, 8); return ok.dump(); }
        if (act == "setBounces" && cmd.has("bounces")) { self->requestedPtBounces = std::clamp(cmd["bounces"].asInt(2), 1, 4); return ok.dump(); }
        if (act == "setDebug" && cmd.has("mode") && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            self->scene->env.debugMode = std::clamp(cmd["mode"].asInt(0), 0, 6);
            return ok.dump();
        }
        if (act == "setCamera" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            Vec3 p = cmd.has("position") ? jsonToVec3(cmd["position"], self->scene->camera.position) : self->scene->camera.position;
            float y = cmd.has("yaw") ? cmd["yaw"].asFloat(self->scene->camera.yaw) : self->scene->camera.yaw;
            float pt = cmd.has("pitch") ? cmd["pitch"].asFloat(self->scene->camera.pitch) : self->scene->camera.pitch;
            self->camOverrideX = p.x; self->camOverrideY = p.y; self->camOverrideZ = p.z;
            self->camOverrideYaw = y; self->camOverridePitch = pt;
            self->cameraOverridePending = true;
            self->scene->camera.position = p; self->scene->camera.yaw = y; self->scene->camera.pitch = pt;
            if (cmd.has("fov")) self->scene->camera.fovDeg = cmd["fov"].asFloat(70.0f);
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
            self->scene->resetHistory = true;
            return ok.dump();
        }
        if (act == "spawn" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            ObjectDef o;
            o.name = cmd["name"].asStr("obj_" + std::to_string(self->scene->objects.size()));
            o.type = cmd["type"].asStr("box");
            o.position = jsonToVec3(cmd["position"], {0, 1, 0});
            o.size = jsonToVec3(cmd["size"], {0.5f, 0.5f, 0.5f});
            o.rotation = jsonToVec3(cmd["rotation"], {0, 0, 0});
            o.material = cmd["material"].asStr("default");
            self->scene->objects.push_back(o);
            self->scene->dirty = true; self->scene->resetHistory = true;
            return ok.dump();
        }
        if (act == "remove" && self->scene) {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            std::string name = cmd["name"].asStr("");
            self->scene->objects.erase(std::remove_if(self->scene->objects.begin(), self->scene->objects.end(),
                [&](const ObjectDef& o) { return o.name == name; }), self->scene->objects.end());
            self->scene->dirty = true; self->scene->resetHistory = true;
            return ok.dump();
        }
        Json err = Json::object(); err["ok"] = Json(false); err["error"] = Json("Unknown action: " + act);
        return err.dump();
    }

    void handleClient(SOCKET cs) {
        DWORD tv = 3000;
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
        std::string req;
        char buf[4096];
        int headerEnd = -1, contentLen = 0;
        while (true) {
            int n = recv(cs, buf, sizeof(buf), 0);
            if (n <= 0) break;
            req.append(buf, n);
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
        if (req.empty()) { closesocket(cs); return; }
        std::istringstream iss(req);
        std::string method, path; iss >> method >> path;
        std::string body = (headerEnd >= 0 && headerEnd <= int(req.size())) ? req.substr(headerEnd) : "";

        if (method == "GET" && path == "/api/state") {
            Json st = Json::object();
            st["engine"] = Json("RaySeed");
            st["gpu"] = Json(gpuName);
            st["fps"] = Json(currentFps.load());
            st["frameMs"] = Json(currentFrameMs.load());
            st["hwRt"] = Json(hwRtSupported.load());
            st["dlssRR"] = Json(dlssRRSupported.load());
            st["reconstructMode"] = Json(reconstructMode.load());
            st["ptSpp"] = Json(ptSpp.load());
            st["ptBounces"] = Json(ptBounces.load());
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
        } else if (method == "GET" && path == "/api/objects") {
            Json arr = Json::array();
            if (scene) {
                std::lock_guard<std::mutex> lk(scene->mtx);
                for (const auto& o : scene->objects) {
                    Json jo = Json::object();
                    jo["name"] = Json(o.name); jo["type"] = Json(o.type);
                    jo["position"] = vec3ToJson(o.position); jo["material"] = Json(o.material);
                    arr.push(jo);
                }
            }
            std::string out = arr.dump();
            sendHttp(cs, 200, "application/json", out.data(), out.size());
        } else if (method == "GET" && path.rfind("/api/screenshot", 0) == 0) {
            int pass = -1;
            size_t qp = path.find("pass=");
            if (qp != std::string::npos) pass = std::atoi(path.c_str() + qp + 5);
            screenshotReady = false;
            screenshotPassOverride = pass;
            screenshotRequested = true;
            for (int i = 0; i < 150 && !screenshotReady; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            std::vector<uint8_t> bmp;
            { std::lock_guard<std::mutex> lk(shotMtx); bmp = latestBmp; }
            if (!bmp.empty()) sendHttp(cs, 200, "image/bmp", bmp.data(), bmp.size());
            else { std::string e = "{\"ok\":false}"; sendHttp(cs, 500, "application/json", e.data(), e.size()); }
        } else if (method == "POST" && path == "/api/command") {
            std::string out = handleCommand(this, body);
            sendHttp(cs, 200, "application/json", out.data(), out.size());
        } else {
            std::string e = "{\"error\":\"not found\"}";
            sendHttp(cs, 404, "application/json", e.data(), e.size());
        }
        closesocket(cs);
    }

    void serveLoop() {
        while (running) {
            sockaddr_in cli{}; int clen = sizeof(cli);
            SOCKET cs = accept(listenSock, (sockaddr*)&cli, &clen);
            if (cs == INVALID_SOCKET) break;
            activeClients.fetch_add(1);
            std::thread([this, cs]() {
                handleClient(cs);
                activeClients.fetch_sub(1);
            }).detach();
        }
    }
};

} // namespace aether
#endif
