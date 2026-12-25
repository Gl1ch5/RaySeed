# Recipe: Rigid-Body Physics via Jolt Physics (Addon)

Add deterministic rigid-body simulation to RaySeed without bloating the core renderer. Objects are controlled strictly via opaque `uint32_t` IDs (`spawn_object`, `set_transform`, `destroy_object`).

## 1. Directory Layout
```
addons/jolt_physics/
  addon.json
  jolt_bridge.cpp      # Includes <Jolt/Jolt.h> and "rayseed_api.h"
```

## 2. `addons/jolt_physics/addon.json`
```json
{
  "id": "jolt_physics",
  "version": "1.0.0",
  "api_version": 1,
  "enabled": true,
  "sources": ["jolt_bridge.cpp"],
  "shaders": []
}
```

## 3. Core Integration Pattern (`jolt_bridge.cpp`)
1. On `rayseed_addon_jolt_physics_init(const RaySeedAPI* api)`:
   - Read `"addons": { "jolt_physics": { "gravity": -9.81 } }` via `api->get_addon_scene_json("jolt_physics")`.
   - Initialize `JPH::PhysicsSystem` and spawn dynamic objects with `uint32_t id = api->spawn_object(json)`.
   - Store `struct BodyLink { uint32_t sceneId; JPH::BodyID bodyId; };`.
2. In `on_update(float dt, void*)`:
   - Step `PhysicsSystem::Update(dt, 1, tempAlloc, jobSystem)`.
   - For each active `BodyLink`, read Jolt position + Euler rotation and call:
     ```cpp
     api->set_transform(link.sceneId, pos, rotEuler, scale);
     ```
   - RaySeed automatically updates `prevModel` -> `objPrevFromCurr`, so **Object Motion Vectors** stay sharp under DLSS Ray Reconstruction without ghosting.
3. Expose HTTP commands (`"spawnRigidBody"`, `"applyImpulse"`) via `api->on_http_command(...)` so AI agents can test physics deterministically with `{"action":"step","dt":0.016,"frames":60}`.
