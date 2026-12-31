#pragma once
// RaySeed Universal Zero-Dependency Physics Abstraction (IPhysicsWorld + Built-in Rigid Body Solver)
// Supports static/dynamic/kinematic bodies, AABB & sphere colliders, trigger volumes (emitting to EventBus),
// character controller moveAndSlide, and swept sphereCast. External backends (e.g. Jolt) can implement IPhysicsWorld.
#include "event_input.hpp"
#include "math_types.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace aether {

enum class BodyMotionType : int {
    Static = 0,
    Dynamic = 1,
    Kinematic = 2
};

struct PhysicsBodyDef {
    uint32_t objectId = 0;
    BodyMotionType motion = BodyMotionType::Dynamic;
    bool isTrigger = false;
    bool isSphere = false;
    Vec3 position{0, 0, 0};
    Vec3 halfExtents{0.5f, 0.5f, 0.5f};
    float radius = 0.5f;
    float mass = 1.0f;
    float restitution = 0.25f;
    float friction = 0.5f;
    float linearDamping = 0.05f;
    Vec3 velocity{0, 0, 0};
    Vec3 force{0, 0, 0};
    bool grounded = false;
};

struct ShapeCastHit {
    uint32_t objectId = 0;
    float distance = 0.0f;
    Vec3 point{0, 0, 0};
    Vec3 normal{0, 1, 0};
};

class IPhysicsWorld {
public:
    virtual ~IPhysicsWorld() = default;
    virtual void setGravity(const Vec3& g) = 0;
    virtual Vec3 getGravity() const = 0;
    virtual void upsertBody(const PhysicsBodyDef& def) = 0;
    virtual void removeBody(uint32_t objectId) = 0;
    virtual bool applyImpulse(uint32_t objectId, const Vec3& impulse) = 0;
    virtual bool setVelocity(uint32_t objectId, const Vec3& vel) = 0;
    virtual bool getBody(uint32_t objectId, PhysicsBodyDef& out) const = 0;
    virtual void step(float dt, EventBus* bus = nullptr) = 0;
    virtual bool sphereCast(const Vec3& origin, const Vec3& dir, float radius, float maxDist, ShapeCastHit& outHit, uint32_t ignoreId = 0) const = 0;
    virtual Vec3 moveCharacter(uint32_t objectId, const Vec3& delta, float radius, float halfHeight, bool& outGrounded) = 0;
};

class SimplePhysicsWorld : public IPhysicsWorld {
public:
    void setGravity(const Vec3& g) override {
        std::lock_guard<std::mutex> lk(mtx);
        gravity = g;
    }

    Vec3 getGravity() const override {
        std::lock_guard<std::mutex> lk(mtx);
        return gravity;
    }

    void setGroundPlane(bool enabled, float y = 0.0f) {
        std::lock_guard<std::mutex> lk(mtx);
        groundPlaneEnabled = enabled;
        groundPlaneY = y;
    }

    void clear() {
        std::lock_guard<std::mutex> lk(mtx);
        bodies.clear();
        activeTriggers.clear();
    }

    void upsertBody(const PhysicsBodyDef& def) override {
        std::lock_guard<std::mutex> lk(mtx);
        bodies[def.objectId] = def;
    }

    void removeBody(uint32_t objectId) override {
        std::lock_guard<std::mutex> lk(mtx);
        bodies.erase(objectId);
    }

    bool applyImpulse(uint32_t objectId, const Vec3& impulse) override {
        std::lock_guard<std::mutex> lk(mtx);
        auto it = bodies.find(objectId);
        if (it == bodies.end() || it->second.motion != BodyMotionType::Dynamic) return false;
        float invM = (it->second.mass > 1e-4f) ? (1.0f / it->second.mass) : 0.0f;
        it->second.velocity = it->second.velocity + impulse * invM;
        return true;
    }

    bool setVelocity(uint32_t objectId, const Vec3& vel) override {
        std::lock_guard<std::mutex> lk(mtx);
        auto it = bodies.find(objectId);
        if (it == bodies.end()) return false;
        it->second.velocity = vel;
        return true;
    }

    bool getBody(uint32_t objectId, PhysicsBodyDef& out) const override {
        std::lock_guard<std::mutex> lk(mtx);
        auto it = bodies.find(objectId);
        if (it == bodies.end()) return false;
        out = it->second;
        return true;
    }

    std::vector<PhysicsBodyDef> snapshotDynamicBodies() const {
        std::lock_guard<std::mutex> lk(mtx);
        std::vector<PhysicsBodyDef> out;
        for (const auto& kv : bodies) {
            if (kv.second.motion == BodyMotionType::Dynamic) out.push_back(kv.second);
        }
        return out;
    }

    size_t bodyCount() const {
        std::lock_guard<std::mutex> lk(mtx);
        return bodies.size();
    }

    void step(float dt, EventBus* bus = nullptr) override {
        if (dt <= 0.0f) return;
        float subDt = std::min(dt, 0.05f);
        std::vector<std::pair<uint32_t, uint32_t>> triggerEvents;

        {
            std::lock_guard<std::mutex> lk(mtx);
            // 1. Integrate dynamic bodies
            for (auto& kv : bodies) {
                auto& b = kv.second;
                if (b.motion != BodyMotionType::Dynamic || b.isTrigger) continue;
                b.grounded = false;
                float invM = (b.mass > 1e-4f) ? (1.0f / b.mass) : 0.0f;
                Vec3 acc = gravity + b.force * invM;
                b.velocity = b.velocity + acc * subDt;
                float damp = std::max(0.0f, 1.0f - b.linearDamping * subDt);
                b.velocity = b.velocity * damp;
                b.position = b.position + b.velocity * subDt;
                b.force = {0, 0, 0};

                if (groundPlaneEnabled) {
                    float minY = b.isSphere ? (b.position.y - b.radius) : (b.position.y - b.halfExtents.y);
                    if (minY < groundPlaneY) {
                        b.position.y += (groundPlaneY - minY);
                        if (b.velocity.y < 0.0f) {
                            b.velocity.y = (std::fabs(b.velocity.y) > 0.3f) ? (-b.velocity.y * b.restitution) : 0.0f;
                        }
                        float fr = std::max(0.0f, 1.0f - b.friction * subDt * 6.0f);
                        b.velocity.x *= fr;
                        b.velocity.z *= fr;
                        b.grounded = true;
                    }
                }
            }

            // 2. Pairwise AABB/sphere collision & trigger resolution
            std::vector<uint32_t> ids;
            ids.reserve(bodies.size());
            for (const auto& kv : bodies) ids.push_back(kv.first);

            for (size_t i = 0; i < ids.size(); ++i) {
                for (size_t j = i + 1; j < ids.size(); ++j) {
                    auto& a = bodies[ids[i]];
                    auto& b = bodies[ids[j]];
                    if (a.motion == BodyMotionType::Static && b.motion == BodyMotionType::Static) continue;

                    Vec3 n{0, 1, 0};
                    float pen = 0.0f;
                    if (!testOverlap(a, b, n, pen)) continue;

                    if (a.isTrigger || b.isTrigger) {
                        uint64_t pairKey = (uint64_t(std::min(a.objectId, b.objectId)) << 32) | std::max(a.objectId, b.objectId);
                        if (activeTriggers.insert(pairKey).second) {
                            triggerEvents.push_back({a.objectId, b.objectId});
                        }
                        continue;
                    }

                    float invA = (a.motion == BodyMotionType::Dynamic && a.mass > 1e-4f) ? (1.0f / a.mass) : 0.0f;
                    float invB = (b.motion == BodyMotionType::Dynamic && b.mass > 1e-4f) ? (1.0f / b.mass) : 0.0f;
                    float invSum = invA + invB;
                    if (invSum <= 0.0f) continue;

                    // Positional separation
                    Vec3 corr = n * (pen / invSum);
                    if (invA > 0.0f) a.position = a.position - corr * invA;
                    if (invB > 0.0f) b.position = b.position + corr * invB;

                    if (n.y > 0.5f && invB > 0.0f) b.grounded = true;
                    if (n.y < -0.5f && invA > 0.0f) a.grounded = true;

                    // Impulse resolution
                    Vec3 rv = b.velocity - a.velocity;
                    float velAlongN = dot(rv, n);
                    if (velAlongN < 0.0f) {
                        float e = std::min(a.restitution, b.restitution);
                        float jImp = -(1.0f + e) * velAlongN / invSum;
                        Vec3 imp = n * jImp;
                        if (invA > 0.0f) a.velocity = a.velocity - imp * invA;
                        if (invB > 0.0f) b.velocity = b.velocity + imp * invB;
                    }
                }
            }
        }

        if (bus) {
            for (const auto& pr : triggerEvents) {
                Json p = Json::object();
                p["bodyA"] = Json(int(pr.first));
                p["bodyB"] = Json(int(pr.second));
                bus->emit("physics.trigger", p.dump());
            }
        }
    }

    bool sphereCast(const Vec3& origin, const Vec3& dir, float radius, float maxDist, ShapeCastHit& outHit, uint32_t ignoreId = 0) const override {
        std::lock_guard<std::mutex> lk(mtx);
        Vec3 d = normalize(dir);
        bool hitAny = false;
        float bestT = maxDist;
        for (const auto& kv : bodies) {
            const auto& b = kv.second;
            if (b.objectId == ignoreId || b.isTrigger) continue;
            Vec3 ext = (b.isSphere ? Vec3(b.radius, b.radius, b.radius) : b.halfExtents) + Vec3(radius, radius, radius);
            Vec3 bmin = b.position - ext;
            Vec3 bmax = b.position + ext;
            float tmin = 0.0f, tmax = bestT;
            Vec3 nrm{0, 1, 0};
            bool ok = true;
            for (int ax = 0; ax < 3; ++ax) {
                float o = (ax == 0) ? origin.x : ((ax == 1) ? origin.y : origin.z);
                float di = (ax == 0) ? d.x : ((ax == 1) ? d.y : d.z);
                float mn = (ax == 0) ? bmin.x : ((ax == 1) ? bmin.y : bmin.z);
                float mx = (ax == 0) ? bmax.x : ((ax == 1) ? bmax.y : bmax.z);
                if (std::fabs(di) < 1e-6f) {
                    if (o < mn || o > mx) { ok = false; break; }
                } else {
                    float t1 = (mn - o) / di;
                    float t2 = (mx - o) / di;
                    float sign = -1.0f;
                    if (t1 > t2) { std::swap(t1, t2); sign = 1.0f; }
                    if (t1 > tmin) {
                        tmin = t1;
                        nrm = {ax == 0 ? sign : 0.0f, ax == 1 ? sign : 0.0f, ax == 2 ? sign : 0.0f};
                    }
                    tmax = std::min(tmax, t2);
                    if (tmin > tmax) { ok = false; break; }
                }
            }
            if (ok && tmin >= 0.0f && tmin < bestT) {
                bestT = tmin;
                hitAny = true;
                outHit.objectId = b.objectId;
                outHit.distance = tmin;
                outHit.point = origin + d * tmin;
                outHit.normal = nrm;
            }
        }
        return hitAny;
    }

    Vec3 moveCharacter(uint32_t objectId, const Vec3& delta, float radius, float halfHeight, bool& outGrounded) override {
        std::lock_guard<std::mutex> lk(mtx);
        outGrounded = false;
        auto it = bodies.find(objectId);
        if (it == bodies.end()) return delta;
        auto& ch = it->second;
        ch.position = ch.position + delta;
        if (groundPlaneEnabled && ch.position.y - halfHeight < groundPlaneY) {
            ch.position.y = groundPlaneY + halfHeight;
            outGrounded = true;
        }
        PhysicsBodyDef tmp = ch;
        tmp.isSphere = false;
        tmp.halfExtents = {radius, halfHeight, radius};
        for (const auto& kv : bodies) {
            if (kv.first == objectId || kv.second.isTrigger) continue;
            Vec3 n{0, 1, 0};
            float pen = 0.0f;
            if (testOverlap(tmp, kv.second, n, pen)) {
                ch.position = ch.position - n * pen;
                tmp.position = ch.position;
                if (n.y < -0.5f) outGrounded = true;
            }
        }
        return ch.position;
    }

private:
    static bool testOverlap(const PhysicsBodyDef& a, const PhysicsBodyDef& b, Vec3& outNormal, float& outPen) {
        if (a.isSphere && b.isSphere) {
            Vec3 d = b.position - a.position;
            float dist2 = dot(d, d);
            float rSum = a.radius + b.radius;
            if (dist2 >= rSum * rSum) return false;
            float dist = std::sqrt(std::max(dist2, 1e-8f));
            outNormal = (dist > 1e-4f) ? (d / dist) : Vec3(0, 1, 0);
            outPen = rSum - dist;
            return true;
        }
        Vec3 extA = a.isSphere ? Vec3(a.radius, a.radius, a.radius) : a.halfExtents;
        Vec3 extB = b.isSphere ? Vec3(b.radius, b.radius, b.radius) : b.halfExtents;
        Vec3 d = b.position - a.position;
        float ox = (extA.x + extB.x) - std::fabs(d.x);
        if (ox <= 0.0f) return false;
        float oy = (extA.y + extB.y) - std::fabs(d.y);
        if (oy <= 0.0f) return false;
        float oz = (extA.z + extB.z) - std::fabs(d.z);
        if (oz <= 0.0f) return false;
        if (ox <= oy && ox <= oz) {
            outPen = ox; outNormal = {d.x >= 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f};
        } else if (oy <= oz) {
            outPen = oy; outNormal = {0.0f, d.y >= 0.0f ? 1.0f : -1.0f, 0.0f};
        } else {
            outPen = oz; outNormal = {0.0f, 0.0f, d.z >= 0.0f ? 1.0f : -1.0f};
        }
        return true;
    }

    mutable std::mutex mtx;
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    bool groundPlaneEnabled = true;
    float groundPlaneY = 0.0f;
    std::unordered_map<uint32_t, PhysicsBodyDef> bodies;
    std::unordered_map<uint64_t, bool> activeTriggersDummy; // reserved
    std::set<uint64_t> activeTriggers;
};

} // namespace aether
