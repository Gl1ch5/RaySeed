#pragma once
#include "json_lite.hpp"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace aether {

// ---------------- Thread-safe Event Bus ----------------
struct BusEvent {
    uint64_t seq = 0;
    std::string topic;
    std::string payloadJson; // serialized JSON payload
    double timestampSec = 0.0;
};

class EventBus {
public:
    using Callback = std::function<void(const BusEvent&)>;

    uint64_t subscribe(const std::string& topic, Callback cb) {
        std::lock_guard<std::mutex> lk(mtx);
        uint64_t id = ++nextSubId;
        subs[topic].push_back({id, std::move(cb)});
        return id;
    }

    bool unsubscribe(uint64_t subId) {
        std::lock_guard<std::mutex> lk(mtx);
        for (auto& kv : subs) {
            auto& vec = kv.second;
            auto it = std::remove_if(vec.begin(), vec.end(),
                                     [subId](const SubEntry& e) { return e.id == subId; });
            if (it != vec.end()) {
                vec.erase(it, vec.end());
                return true;
            }
        }
        return false;
    }

    uint64_t emit(const std::string& topic, const std::string& payloadJson = "{}", double timestampSec = 0.0) {
        BusEvent ev;
        std::vector<Callback> toInvoke;
        {
            std::lock_guard<std::mutex> lk(mtx);
            ev.seq = ++nextSeq;
            ev.topic = topic;
            ev.payloadJson = payloadJson.empty() ? "{}" : payloadJson;
            ev.timestampSec = timestampSec;
            history.push_back(ev);
            if (history.size() > MAX_HISTORY) history.pop_front();
            auto collect = [&](const std::string& key) {
                auto it = subs.find(key);
                if (it != subs.end()) {
                    for (const auto& s : it->second) toInvoke.push_back(s.cb);
                }
            };
            collect(topic);
            collect("*");
        }
        for (const auto& cb : toInvoke) {
            if (cb) cb(ev);
        }
        return ev.seq;
    }

    std::vector<BusEvent> recent(uint64_t sinceSeq = 0, const std::string& topicFilter = "", size_t maxCount = 64) const {
        std::lock_guard<std::mutex> lk(mtx);
        std::vector<BusEvent> out;
        for (const auto& ev : history) {
            if (ev.seq <= sinceSeq) continue;
            if (!topicFilter.empty() && ev.topic != topicFilter) continue;
            out.push_back(ev);
        }
        if (out.size() > maxCount) {
            out.erase(out.begin(), out.begin() + (out.size() - maxCount));
        }
        return out;
    }

    void clearHistory() {
        std::lock_guard<std::mutex> lk(mtx);
        history.clear();
    }

private:
    static constexpr size_t MAX_HISTORY = 128;
    struct SubEntry {
        uint64_t id = 0;
        Callback cb;
    };
    mutable std::mutex mtx;
    uint64_t nextSubId = 0;
    uint64_t nextSeq = 0;
    std::unordered_map<std::string, std::vector<SubEntry>> subs;
    std::deque<BusEvent> history;
};

// ---------------- Context-Aware Input Action Map ----------------
// Supports named contexts (e.g. "default", "menu", "vehicle", "editor") with
// keyboard/mouse virtual key bindings and positive/negative axis pairs.
class InputActionMap {
public:
    InputActionMap() {
        // Default universal bindings (Windows VK / ASCII uppercase codes)
        bindAction("default", "move_forward",  'W');
        bindAction("default", "move_backward", 'S');
        bindAction("default", "move_left",     'A');
        bindAction("default", "move_right",    'D');
        bindAction("default", "move_up",       'E');
        bindAction("default", "move_down",     'Q');
        bindAction("default", "sprint",        0x10); // Shift
        bindAction("default", "jump",          0x20); // Space
        bindAction("default", "interact",      'F');
        bindAction("default", "cancel",        0x1B); // Esc
    }

    void setContext(const std::string& ctx) {
        std::lock_guard<std::mutex> lk(mtx);
        activeContext = ctx.empty() ? "default" : ctx;
    }

    std::string getContext() const {
        std::lock_guard<std::mutex> lk(mtx);
        return activeContext;
    }

    void bindAction(const std::string& ctx, const std::string& action, int keyCode) {
        std::lock_guard<std::mutex> lk(mtx);
        auto& keys = bindings[ctx.empty() ? "default" : ctx][action];
        if (std::find(keys.begin(), keys.end(), keyCode) == keys.end()) {
            keys.push_back(keyCode);
        }
    }

    void clearAction(const std::string& ctx, const std::string& action) {
        std::lock_guard<std::mutex> lk(mtx);
        auto cit = bindings.find(ctx.empty() ? "default" : ctx);
        if (cit != bindings.end()) cit->second.erase(action);
    }

    void setKeyState(int keyCode, bool down) {
        if (keyCode < 0 || keyCode >= 512) return;
        std::lock_guard<std::mutex> lk(mtx);
        currKeys[keyCode] = down;
    }

    void beginFrame() {
        std::lock_guard<std::mutex> lk(mtx);
        for (int i = 0; i < 512; ++i) prevKeys[i] = currKeys[i];
    }

    bool isActionDown(const std::string& action) const {
        std::lock_guard<std::mutex> lk(mtx);
        return queryActionLocked(action, false);
    }

    bool wasActionPressed(const std::string& action) const {
        std::lock_guard<std::mutex> lk(mtx);
        return queryActionLocked(action, true);
    }

    float getAxis(const std::string& positiveAction, const std::string& negativeAction) const {
        std::lock_guard<std::mutex> lk(mtx);
        float v = 0.0f;
        if (queryActionLocked(positiveAction, false)) v += 1.0f;
        if (queryActionLocked(negativeAction, false)) v -= 1.0f;
        return v;
    }

    Json toJson() const {
        std::lock_guard<std::mutex> lk(mtx);
        Json root = Json::object();
        root["activeContext"] = Json(activeContext);
        Json ctxs = Json::object();
        for (const auto& ckv : bindings) {
            Json acts = Json::object();
            for (const auto& akv : ckv.second) {
                Json arr = Json::array();
                for (int k : akv.second) arr.push(Json(k));
                acts[akv.first] = arr;
            }
            ctxs[ckv.first] = acts;
        }
        root["contexts"] = ctxs;
        return root;
    }

private:
    bool queryActionLocked(const std::string& action, bool edgePressedOnly) const {
        auto checkCtx = [&](const std::string& ctxName) -> int {
            auto cit = bindings.find(ctxName);
            if (cit == bindings.end()) return -1;
            auto ait = cit->second.find(action);
            if (ait == cit->second.end()) return -1;
            for (int k : ait->second) {
                if (k >= 0 && k < 512) {
                    if (edgePressedOnly ? (currKeys[k] && !prevKeys[k]) : currKeys[k]) return 1;
                }
            }
            return 0;
        };
        int res = checkCtx(activeContext);
        if (res != -1) return res == 1;
        if (activeContext != "default") {
            return checkCtx("default") == 1;
        }
        return false;
    }

    mutable std::mutex mtx;
    std::string activeContext = "default";
    std::unordered_map<std::string, std::unordered_map<std::string, std::vector<int>>> bindings;
    bool currKeys[512]{};
    bool prevKeys[512]{};
};

} // namespace aether
