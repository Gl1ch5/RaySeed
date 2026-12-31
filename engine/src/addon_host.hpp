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
    std::function<bool(int)> inputKeyCheck;
    std::function<void(float&, float&)> mouseDeltaQuery;
    std::function<bool(int)> mouseButtonCheck;
    std::function<void(const CameraDef&)> onCameraChanged;
    std::function<bool(const std::string&)> actionDownCheck;
    std::function<uint64_t(const std::string&, const std::string&)> eventEmitFn;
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
        api.get_transform = &cbGetTransform;
        api.find_object = &cbFindObject;
        api.set_parent = &cbSetParent;
        api.set_visible = &cbSetVisible;
        api.set_material = &cbSetMaterial;
        api.get_camera = &cbGetCamera;
        api.set_camera = &cbSetCamera;
        api.is_key_down = &cbIsKeyDown;
        api.get_mouse_delta = &cbGetMouseDelta;
        api.is_mouse_button_down = &cbIsMouseButtonDown;
        api.raycast = &cbRaycast;
        api.save_scene = &cbSaveScene;
        api.ui_button = &cbUiButton;
        api.ui_drag_float3 = &cbUiDragFloat3;
        api.spawn_prefab = &cbSpawnPrefab;
        api.set_component = &cbSetComponent;
        api.get_component = &cbGetComponent;
        api.has_tag = &cbHasTag;
        api.add_tag = &cbAddTag;
        api.spawn_proc_mesh = &cbSpawnProcMesh;
        api.is_action_down = &cbIsActionDown;
        api.emit_event = &cbEmitEvent;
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

    static int cbGetTransform(uint32_t id, float out_pos[3], float out_rot[3], float out_scale[3]) {
        auto* self = instance();
        if (!self || !self->scene || id == 0) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        for (const auto& o : self->scene->objects) {
            if (o.id == id) {
                if (out_pos)   { out_pos[0] = o.position.x; out_pos[1] = o.position.y; out_pos[2] = o.position.z; }
                if (out_rot)   { out_rot[0] = o.rotation.x; out_rot[1] = o.rotation.y; out_rot[2] = o.rotation.z; }
                if (out_scale) { out_scale[0] = o.size.x;   out_scale[1] = o.size.y;   out_scale[2] = o.size.z; }
                return 1;
            }
        }
        return 0;
    }

    static uint32_t cbFindObject(const char* name) {
        auto* self = instance();
        if (!self || !self->scene || !name) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        for (const auto& o : self->scene->objects) {
            if (o.name == name) return o.id;
        }
        return 0;
    }

    static int cbSetParent(uint32_t child_id, uint32_t parent_id) {
        auto* self = instance();
        if (!self || !self->scene || child_id == 0 || child_id == parent_id) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        if (parent_id != 0 && !self->scene->findObjectByIdLocked(parent_id)) return 0;
        // Cycle check: ensure child_id is not an ancestor of parent_id
        uint32_t cur = parent_id;
        for (int depth = 0; depth < 16 && cur != 0; ++depth) {
            if (cur == child_id) return 0;
            const ObjectDef* p = self->scene->findObjectByIdLocked(cur);
            if (!p) break;
            cur = p->parentId;
        }
        for (auto& o : self->scene->objects) {
            if (o.id == child_id) {
                o.parentId = parent_id;
                self->scene->dirty = true;
                self->scene->geometryDirty = true;
                return 1;
            }
        }
        return 0;
    }

    static int cbSetVisible(uint32_t id, int visible) {
        auto* self = instance();
        if (!self || !self->scene || id == 0) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        for (auto& o : self->scene->objects) {
            if (o.id == id) {
                bool nv = (visible != 0);
                if (o.visible != nv) {
                    o.visible = nv;
                    self->scene->dirty = true;
                    self->scene->geometryDirty = true;
                    self->scene->resetHistory = true;
                }
                return 1;
            }
        }
        return 0;
    }

    static int cbSetMaterial(uint32_t id, const char* material_name) {
        auto* self = instance();
        if (!self || !self->scene || id == 0 || !material_name) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        for (auto& o : self->scene->objects) {
            if (o.id == id) {
                o.material = material_name;
                o.hasMaterialOverride = !o.material.empty();
                if (!o.hasMaterialOverride) o.material = "default";
                self->scene->dirty = true;
                self->scene->geometryDirty = true;
                return 1;
            }
        }
        return 0;
    }

    static int cbGetCamera(float out_pos[3], float* out_yaw, float* out_pitch, float* out_roll, float* out_fov_deg) {
        auto* self = instance();
        if (!self || !self->scene) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        const auto& c = self->scene->camera;
        if (out_pos)     { out_pos[0] = c.position.x; out_pos[1] = c.position.y; out_pos[2] = c.position.z; }
        if (out_yaw)     *out_yaw = c.yaw;
        if (out_pitch)   *out_pitch = c.pitch;
        if (out_roll)    *out_roll = c.roll;
        if (out_fov_deg) *out_fov_deg = c.fovDeg;
        return 1;
    }

    static int cbSetCamera(const float pos[3], float yaw, float pitch, float roll, float fov_deg) {
        auto* self = instance();
        if (!self || !self->scene) return 0;
        CameraDef updated;
        {
            std::lock_guard<std::mutex> lk(self->scene->mtx);
            if (pos) self->scene->camera.position = Vec3(pos[0], pos[1], pos[2]);
            self->scene->camera.yaw = yaw;
            self->scene->camera.pitch = pitch;
            self->scene->camera.roll = roll;
            if (fov_deg >= 10.0f && fov_deg <= 160.0f) self->scene->camera.fovDeg = fov_deg;
            self->scene->dirty = true;
            updated = self->scene->camera;
        }
        if (self->onCameraChanged) self->onCameraChanged(updated);
        return 1;
    }

    static int cbIsKeyDown(int key_code) {
        auto* self = instance();
        if (!self || !self->inputKeyCheck) return 0;
        return self->inputKeyCheck(key_code) ? 1 : 0;
    }

    static void cbGetMouseDelta(float* out_dx, float* out_dy) {
        float dx = 0.0f, dy = 0.0f;
        if (auto* self = instance(); self && self->mouseDeltaQuery) {
            self->mouseDeltaQuery(dx, dy);
        }
        if (out_dx) *out_dx = dx;
        if (out_dy) *out_dy = dy;
    }

    static int cbIsMouseButtonDown(int button) {
        auto* self = instance();
        if (!self || !self->mouseButtonCheck) return 0;
        return self->mouseButtonCheck(button) ? 1 : 0;
    }

    static int cbRaycast(const float origin[3], const float dir[3], float max_dist, uint32_t layer_mask,
                         uint32_t* out_obj_id, float* out_dist, float out_pos[3], float out_normal[3]) {
        auto* self = instance();
        if (!self || !self->scene || !origin || !dir) return 0;
        RaycastHit hit{};
        if (!self->scene->raycast(Vec3(origin[0], origin[1], origin[2]),
                                  Vec3(dir[0], dir[1], dir[2]),
                                  max_dist, layer_mask == 0u ? 0xFFFFFFFFu : layer_mask, hit)) {
            return 0;
        }
        if (out_obj_id) *out_obj_id = hit.objectId;
        if (out_dist)   *out_dist = hit.distance;
        if (out_pos)    { out_pos[0] = hit.position.x; out_pos[1] = hit.position.y; out_pos[2] = hit.position.z; }
        if (out_normal) { out_normal[0] = hit.normal.x; out_normal[1] = hit.normal.y; out_normal[2] = hit.normal.z; }
        return 1;
    }

    static int cbSaveScene(const char* path) {
        auto* self = instance();
        if (!self || !self->scene || !path) return 0;
        return self->scene->saveToFile(path) ? 1 : 0;
    }

    static int cbUiButton(const char* label) {
#ifdef AETHER_ENABLE_IMGUI
        return ImGui::Button(label ? label : "Action") ? 1 : 0;
#else
        (void)label; return 0;
#endif
    }

    static int cbUiDragFloat3(const char* label, float value[3], float speed) {
#ifdef AETHER_ENABLE_IMGUI
        if (!value) return 0;
        return ImGui::DragFloat3(label ? label : "", value, speed > 0.0f ? speed : 0.05f) ? 1 : 0;
#else
        (void)label; (void)value; (void)speed; return 0;
#endif
    }

    static uint32_t cbSpawnPrefab(const char* prefab_path, const char* name,
                                  const float pos[3], const float rot[3], const float scale[3]) {
        auto* self = instance();
        if (!self || !self->scene || !prefab_path) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        Json inst = Json::object();
        if (name && name[0]) inst["name"] = Json(std::string(name));
        if (pos)   inst["position"] = vec3ToJson({pos[0], pos[1], pos[2]});
        if (rot)   inst["rotation"] = vec3ToJson({rot[0], rot[1], rot[2]});
        if (scale) inst["size"]     = vec3ToJson({scale[0], scale[1], scale[2]});
        uint32_t rootId = 0;
        std::string perr;
        if (!self->scene->instantiatePrefabLocked(prefab_path, inst, self->scene->sceneBaseDir, rootId, &perr)) {
            return 0;
        }
        return rootId;
    }

    static int cbSetComponent(uint32_t id, const char* comp_name, const char* comp_json) {
        auto* self = instance();
        if (!self || !self->scene || id == 0 || !comp_name || !comp_json) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        for (auto& o : self->scene->objects) {
            if (o.id == id) {
                o.components[comp_name] = comp_json;
                return 1;
            }
        }
        return 0;
    }

    static const char* cbGetComponent(uint32_t id, const char* comp_name) {
        auto* self = instance();
        if (!self || !self->scene || id == 0 || !comp_name) return nullptr;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        for (const auto& o : self->scene->objects) {
            if (o.id == id) {
                auto it = o.components.find(comp_name);
                return (it != o.components.end()) ? it->second.c_str() : nullptr;
            }
        }
        return nullptr;
    }

    static int cbHasTag(uint32_t id, const char* tag) {
        auto* self = instance();
        if (!self || !self->scene || id == 0 || !tag) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        for (const auto& o : self->scene->objects) {
            if (o.id == id) {
                for (const auto& t : o.tags) if (t == tag) return 1;
                return 0;
            }
        }
        return 0;
    }

    static int cbAddTag(uint32_t id, const char* tag) {
        auto* self = instance();
        if (!self || !self->scene || id == 0 || !tag || !tag[0]) return 0;
        std::lock_guard<std::mutex> lk(self->scene->mtx);
        for (auto& o : self->scene->objects) {
            if (o.id == id) {
                for (const auto& t : o.tags) if (t == tag) return 1;
                o.tags.push_back(tag);
                return 1;
            }
        }
        return 0;
    }

    static uint32_t cbSpawnProcMesh(const char* spec_json) {
        return cbSpawnObject(spec_json);
    }

    static int cbIsActionDown(const char* action_name) {
        auto* self = instance();
        if (!self || !self->actionDownCheck || !action_name || !action_name[0]) return 0;
        return self->actionDownCheck(action_name) ? 1 : 0;
    }

    static uint64_t cbEmitEvent(const char* topic, const char* payload_json) {
        auto* self = instance();
        if (!self || !self->eventEmitFn || !topic || !topic[0]) return 0;
        return self->eventEmitFn(topic, payload_json ? payload_json : "{}");
    }
};

} // namespace aether
