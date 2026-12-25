# Recipe: GPU Smoke / Fluid Pass via `register_pass` & `gReactiveMask`

Inject a custom Vulkan compute pass (volumetric smoke, water caustics, particles) directly into RaySeed's render graph with automatic pipeline barriers and DLSS-RR reactive-mask protection.

## 1. Directory Layout
```
addons/fluid_smoke/
  addon.json
  smoke_sim.comp       # Compiled automatically to engine/build/addons/fluid_smoke/shaders/smoke_sim.comp.spv
  fluid_smoke.cpp
```

## 2. Choose the Right `RaySeedRenderStage`
- `RS_STAGE_POST_PT`: Composite volumetric smoke into `ctx->color_view` (`RGBA16F` HDR) **before** DLSS-RR / SVGF, and write high opacity (`0.8..1.0`) into `ctx->reactive_mask_view` (`R16F`) so DLSS Ray Reconstruction does not smear moving smoke trails.
- `RS_STAGE_POST_TONEMAP`: Screen-space overlays or post effects on `ctx->post_view` (`RGBA8_UNORM`, `display_width x display_height`).

## 3. Key `RaySeedPassCtx` Fields
```cpp
static void on_smoke_pass(const RaySeedPassCtx* ctx, void* ud) {
    VkCommandBuffer cmd = (VkCommandBuffer)ctx->cmd_buffer;
    VkDevice dev        = (VkDevice)ctx->device;
    // Load Vulkan functions via (PFN_vkGetDeviceProcAddr)ctx->vk_get_device_proc_addr
    // Bind ctx->color_view (HDR), ctx->depth_view (R32F planar depth), ctx->reactive_mask_view (R16F)
    // Dispatch compute shader: ((ctx->width + 7) / 8, (ctx->height + 7) / 8, 1)
    // Core automatically inserts compute memory barriers before and after this callback!
}
```

## 4. Register in `rayseed_addon_fluid_smoke_init`
```cpp
extern "C" void rayseed_addon_fluid_smoke_init(const RaySeedAPI* api) {
    if (!api || api->api_version != RAYSEED_API_VERSION) return;
    if (api->has_feature("reactive_mask")) {
        api->register_pass(RS_STAGE_POST_PT, on_smoke_pass, nullptr);
    }
    api->on_imgui(on_smoke_ui, nullptr);
    api->on_http_command("setSmokeDensity", on_smoke_cmd, nullptr);
}
```
