#pragma once
#include "scene.hpp"
#include <algorithm>
#include <cmath>

namespace aether {

struct NoclipInput {
    bool forward  = false;
    bool backward = false;
    bool left     = false;
    bool right    = false;
    bool up       = false;
    bool down     = false;
    bool sprint   = false;
};

// Pure smooth noclip flying camera — zero game-specific coupling.
class NoclipCamera {
public:
    Vec3 position{0.0f, 3.2f, 10.5f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;
    float pitch = -0.18f;
    float roll = 0.0f;
    float fovDeg = 70.0f;
    float lastFovDeg = 70.0f;
    float moveSpeed = 7.5f;
    float sprintMult = 3.0f;
    float mouseSens = 0.0022f;
    float damping = 12.0f;

    void initFromScene(const CameraDef& cam) {
        position = cam.position;
        yaw = cam.yaw;
        pitch = cam.pitch;
        roll = cam.roll;
        fovDeg = cam.fovDeg;
        lastFovDeg = cam.fovDeg;
        velocity = {0.0f, 0.0f, 0.0f};
    }

    void addMouseDelta(float dx, float dy) {
        yaw += dx * mouseSens;
        pitch = std::clamp(pitch - dy * mouseSens, -1.53f, 1.53f);
    }

    void adjustSpeed(float wheelSteps) {
        moveSpeed = std::clamp(moveSpeed * std::pow(1.22f, wheelSteps), 1.0f, 80.0f);
    }

    void getBasis(Vec3& fwd, Vec3& right, Vec3& up) const {
        fwd = normalize(Vec3(std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)));
        right = normalize(cross(fwd, Vec3(0.0f, 1.0f, 0.0f)));
        up = normalize(cross(right, fwd));
    }

    void update(float dt, const NoclipInput& in, Scene& scene) {
        Vec3 forward(std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch));
        forward = normalize(forward);
        Vec3 right = normalize(cross(forward, Vec3(0.0f, 1.0f, 0.0f)));

        Vec3 wish{0.0f, 0.0f, 0.0f};
        if (in.forward)  wish += forward;
        if (in.backward) wish -= forward;
        if (in.right)    wish += right;
        if (in.left)     wish -= right;
        if (in.up)       wish += Vec3(0.0f, 1.0f, 0.0f);
        if (in.down)     wish -= Vec3(0.0f, 1.0f, 0.0f);
        if (length(wish) > 1e-4f) wish = normalize(wish);

        float spd = moveSpeed * (in.sprint ? sprintMult : 1.0f);
        Vec3 targetVel = wish * spd;
        float blend = 1.0f - std::exp(-damping * dt);
        velocity += (targetVel - velocity) * blend;
        position += velocity * dt;

        std::lock_guard<std::mutex> lk(scene.mtx);
        scene.camera.position = position;
        scene.camera.yaw = yaw;
        scene.camera.pitch = pitch;
        if (fovDeg != lastFovDeg) {
            scene.camera.fovDeg = fovDeg;
            lastFovDeg = fovDeg;
        } else {
            fovDeg = lastFovDeg = scene.camera.fovDeg;
        }
        roll = scene.camera.roll;
    }
};

} // namespace aether
