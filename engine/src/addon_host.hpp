#pragma once
#include "../include/rayseed_api.h"
#include "scene.hpp"
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#ifdef AETHER_ENABLE_IMGUI
#include "imgui.h"
#endif

namespace aether {

class AddonHost {
public:
    struct UpdateEntry  { RaySeedUpdateFn fn; void* ud; };
    struct ShutdownEntry { RaySeedShutdownFn fn; void* ud; };
    struct ImguiEntry   { RaySeedImguiFn fn; void* ud; };
    struct HttpCmdEntry { std::string name; RaySeedHttpCmdFn fn; void* ud; };
    struct PassEntry    { RaySeedPassFn fn; void* ud; };

    Scene* scene = nullptr;
    std::function<bool(const std::string&)> featureCheck;
    std::vector<UpdateEntry> updates;
    std::vector<ShutdownEntry> shutdowns;
    std::vector<ImguiEntry> imguis;
    std::vector<HttpCmdEntry> httpCmds;
    std::vector<PassEntry> passes[RS_STAGE_COUNT];
    RaySeedAPI api{};

    static AddonHost*& instance() {
        static AddonHost* inst = nullptr;
        return inst;
    }

    void init(Scene* sc, std::function<bool(const std::string&)> featFn) {
        scene = sc;
        featureCheck = std::move(featFn);
        instance() = this;

        std::memset(&api, 0, sizeof(api));
        api.api_version = RAYSEED_API_VERSION;
        api.struct_size = uint32_t(sizeof(RaySeedAPI));
        api.log = &cbLog;
        api.has_feature = &cbHasFeature;
        api.spawn_object = &cbSpawnObject;
        api.destroy_object = &cbDestroyObject;
        api.set_transform = &cbSetTransform;
        api.get_addon_scene_json = &cbGetAddonSceneJson;
        api.on_update = &cbOnUpdate;
        api.on_imgui = &cbOnImgui;
        api.on_http_command = &cbOnHttpCommand;
        api.register_pass = &cbRegisterPass;
        api.ui_collapsing_header = &cbUiCollapsingHeader;
        api.ui_text = &cbUiText;
        api.ui_slider_float = &cbUiSliderFloat;
        api.ui_checkbox = &cbUiCheckbox;
        api.on_shutdown = &cbOnShutdown;
    }

    void shutdown() {
        for (auto it = shutdowns.rbegin(); it != shutdowns.rend(); ++it) {
            if (it->fn) it->fn(it->ud);
        }
        shutdowns.clear();
        updates.clear();
        imguis.clear();
        httpCmds.clear();
        for (int i = 0; i < RS_STAGE_COUNT; ++i) passes[i].clear();
        if (instance() == this) instance() = nullptr;
    }

    void dispatchUpdate(float dt) {
        for (const auto& u : updates) {
            if (u.fn) u.fn(dt, u.ud);
        }
    }

    bool hasImguiHooks() const { return !imguis.empty(); }
    void dispatchImgui() {
        for (const auto& im : imguis) {
            if (im.fn) im.fn(im.ud);
        }
    }

    bool hasPasses(RaySeedRenderStage stage) const {
        int idx = int(stage);
        return idx >= 0 && idx < RS_STAGE_COUNT && !passes[idx].empty();
    }

    void dispatchPasses(RaySeedRenderStage stage, const RaySeedPassCtx& ctx) {
        int idx = int(stage);
        if (idx < 0 || idx >= RS_STAGE_COUNT) return;
        for (const auto& p : passes[idx]) {
            if (p.fn) p.fn(&ctx, p.ud);
        }
    }

    struct PendingHttpCmd {
        std::string cmd;
        std::string argsJson;
        std::string resp;
        bool handled = false;
        bool done = false;
        std::mutex mtx;
        std::condition_variable cv;
    };

    std::mutex httpQueueMtx;
    std::deque<std::shared_ptr<PendingHttpCmd>> httpQueue;

    bool hasHttpCommand(const std::string& cmd) const {
        for (const auto& h : httpCmds) {
            if (h.name == cmd && h.fn) return true;
        }
        return false;
    }

    // Thread-safe entry point called by AgentServer HTTP worker threads.
    // Queues the command for execution on the main thread before on_update/render.
    bool enqueueHttpCommand(const std::string& cmd, const std::string& argsJson, std::string& outResp, int timeoutMs = 5000) {
        if (!hasHttpCommand(cmd)) return false;
        auto req = std::make_shared<PendingHttpCmd>();
        req->cmd = cmd;
        req->argsJson = argsJson;
        {
            std::lock_guard<std::mutex> qlk(httpQueueMtx);
            httpQueue.push_back(req);
        }
        std::unique_lock<std::mutex> rlk(req->mtx);
        bool finished = req->cv.wait_for(rlk, std::chrono::milliseconds(timeoutMs), [&]() { return req->done; });
        if (!finished) {
            outResp = "{\"ok\":false,\"error\":\"addon command timeout\"}";
            return true;
        }
        outResp = req->resp;
        return req->handled;
    }

    // Must be called on the main thread before on_update() and rendering.
    void drainHttpCommands() {
        std::deque<std::shared_ptr<PendingHttpCmd>> batch;
        {
            std::lock_guard<std::mutex> qlk(httpQueueMtx);
            batch.swap(httpQueue);
        }
        for (auto& req : batch) {
            std::string resp;
            bool handled = dispatchHttpCommand(req->cmd, req->argsJson, resp);
            {
                std::lock_guard<std::mutex> rlk(req->mtx);
                req->handled = handled;
                req->resp = std::move(resp);
                req->done = true;
            }
            req->cv.notify_one();
        }
    }

    bool dispatchHttpCommand(const std::string& cmd, const std::string& argsJson, std::string& outResp) {
        for (const auto& h : httpCmds) {
            if (h.name == cmd && h.fn) {
                char buf[4096];
                buf[0] = '\0';
                int ok = h.fn(argsJson.c_str(), buf, sizeof(buf), h.ud);
                if (buf[0] != '\0') {
                    outResp = buf;
                } else {
                    outResp = ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"addon command failed\"}";
                }
                return true;
            }
        }
        return false;
    }

private:
    static void cbLog(const char* addon_id, const char* msg) {
        std::cout << "[Addon:" << (addon_id ? addon_id : "unknown") << "] "
                  << (msg ? msg : "") << "\n";
    }

    static int cbHasFeature(const char* name) {
        auto* self = instance();
        if (!self || !name || !self->featureCheck) return 0;
        return self->featureCheck(name) ? 1 : 0;
    }

    static uint32_t cbSpawnObject(const char* json_str) {
        auto* self = instance();
        if (!self || !self->scene || !json_str) return 0;
        try {
            Json j = Json::parse(json_str);
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            if (self->scene->objects.size() >= MAX_OBJECTS) return 0;
            ObjectDef o;
            std::string oerr;
            if (!self->scene->tryParseObjectJson(j, o, &oerr)) return 0;
            uint32_t id = o.id;
            self->scene->objects.push_back(std::move(o));
            self->scene->dirty = true;
            self->scene->geometryDirty = true;
            self->scene->resetHistory = true;
            return id;
        } catch (...) {
            return 0;
        }
    }

    static int cbDestroyObject(uint32_t id) {
        auto* self = instance();
        if (!self || !self->scene || id == 0) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        auto& objs = self->scene->objects;
        for (auto it = objs.begin(); it != objs.end(); ++it) {
            if (it->id == id) {
                objs.erase(it);
                self->scene->dirty = true;
                self->scene->geometryDirty = true;
                self->scene->resetHistory = true;
                return 1;
            }
        }
        return 0;
    }

    static int cbSetTransform(uint32_t id, const float pos[3], const float rot[3], const float scale[3]) {
        auto* self = instance();
        if (!self || !self->scene || id == 0) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        for (auto& o : self->scene->objects) {
            if (o.id == id) {
                if (pos)   o.position = Vec3(pos[0], pos[1], pos[2]);
                if (rot)   o.rotation = Vec3(rot[0], rot[1], rot[2]);
                if (scale) o.size  = Vec3(scale[0], scale[1], scale[2]);
                self->scene->dirty = true;
                self->scene->geometryDirty = true;
                return 1;
            }
        }
        return 0;
    }

    static const char* cbGetAddonSceneJson(const char* addon_id) {
        auto* self = instance();
        if (!self || !self->scene || !addon_id) return "{}";
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        auto it = self->scene->addonConfigs.find(addon_id);
        if (it == self->scene->addonConfigs.end()) return "{}";
        return it->second.c_str();
    }

    static void cbOnUpdate(RaySeedUpdateFn fn, void* ud) {
        auto* self = instance();
        if (self && fn) self->updates.push_back({fn, ud});
    }
    static void cbOnShutdown(RaySeedShutdownFn fn, void* ud) {
        if (auto* h = instance(); h && fn) h->shutdowns.push_back({fn, ud});
    }

    static void cbOnImgui(RaySeedImguiFn fn, void* ud) {
        auto* self = instance();
        if (self && fn) self->imguis.push_back({fn, ud});
    }

    static void cbOnHttpCommand(const char* cmd_name, RaySeedHttpCmdFn fn, void* ud) {
        auto* self = instance();
        if (self && cmd_name && fn) self->httpCmds.push_back({cmd_name, fn, ud});
    }

    static void cbRegisterPass(RaySeedRenderStage stage, RaySeedPassFn fn, void* ud) {
        auto* self = instance();
        int idx = int(stage);
        if (self && fn && idx >= 0 && idx < RS_STAGE_COUNT) {
            self->passes[idx].push_back({fn, ud});
        }
    }

    static int cbUiCollapsingHeader(const char* label) {
#ifdef AETHER_ENABLE_IMGUI
        return ImGui::CollapsingHeader(label ? label : "Addon") ? 1 : 0;
#else
        (void)label; return 0;
#endif
    }

    static void cbUiText(const char* text) {
#ifdef AETHER_ENABLE_IMGUI
        ImGui::TextUnformatted(text ? text : "");
#else
        (void)text;
#endif
    }

    static int cbUiSliderFloat(const char* label, float* value, float min_val, float max_val) {
#ifdef AETHER_ENABLE_IMGUI
        if (!value) return 0;
        return ImGui::SliderFloat(label ? label : "", value, min_val, max_val) ? 1 : 0;
#else
        (void)label; (void)value; (void)min_val; (void)max_val; return 0;
#endif
    }

    static int cbUiCheckbox(const char* label, int* value) {
#ifdef AETHER_ENABLE_IMGUI
        if (!value) return 0;
        bool b = (*value != 0);
        if (ImGui::Checkbox(label ? label : "", &b)) {
            *value = b ? 1 : 0;
            return 1;
        }
        return 0;
#else
        (void)label; (void)value; return 0;
#endif
    }
};

} // namespace aether
