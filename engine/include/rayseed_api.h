#ifndef RAYSEED_API_H
#define RAYSEED_API_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RAYSEED_API_VERSION 1u

typedef enum RaySeedRenderStage {
    RS_STAGE_PRE_GBUFFER  = 0,
    RS_STAGE_POST_PT      = 1,
    RS_STAGE_POST_TONEMAP = 2,
    RS_STAGE_PRE_IMGUI    = 3,
    RS_STAGE_COUNT        = 4
} RaySeedRenderStage;

typedef struct RaySeedPassCtx {
    uint32_t struct_size;
    void*    cmd_buffer;          /* VkCommandBuffer */
    void*    device;              /* VkDevice */
    void*    physical_device;     /* VkPhysicalDevice */
    void*    graphics_queue;      /* VkQueue */
    uint32_t queue_family_index;
    uint32_t width;               /* renderW */
    uint32_t height;              /* renderH */
    uint32_t display_width;       /* displayW */
    uint32_t display_height;      /* displayH */
    uint32_t frame_index;
    float    dt;
    float    time;
    void*    color_view;          /* VkImageView: HDR color (renderW x renderH or displayW x displayH) */
    void*    color_image;         /* VkImage */
    void*    depth_view;          /* VkImageView: planar depth (R32F) */
    void*    normal_view;         /* VkImageView: world normal + roughness (RGBA16F) */
    void*    motion_view;         /* VkImageView: motion vectors (RG16F) */
    void*    reactive_mask_view;  /* VkImageView: DLSS-RR reactive mask (R8_UNORM) */
    void*    post_view;           /* VkImageView: post-tonemap LDR storage image (RGBA8_UNORM, displayW x displayH) */
    void*    post_image;          /* VkImage */
    void*    vk_get_device_proc_addr; /* PFN_vkGetDeviceProcAddr */
    void*    _reserved[8];
} RaySeedPassCtx;

typedef void (*RaySeedUpdateFn)(float dt, void* ud);
typedef void (*RaySeedShutdownFn)(void* ud);
typedef void (*RaySeedImguiFn)(void* ud);
typedef int  (*RaySeedHttpCmdFn)(const char* args_json, char* out_buf, size_t out_cap, void* ud);
typedef void (*RaySeedPassFn)(const RaySeedPassCtx* ctx, void* ud);

typedef struct RaySeedAPI {
    uint32_t api_version;
    uint32_t struct_size;

    /* Core utilities */
    void        (*log)(const char* addon_id, const char* msg);
    int         (*has_feature)(const char* name);

    /* Scene manipulation via opaque uint32_t object IDs (0 = invalid) */
    uint32_t    (*spawn_object)(const char* json_str);
    int         (*destroy_object)(uint32_t id);
    int         (*set_transform)(uint32_t id, const float pos[3], const float rot[3], const float scale[3]);
    const char* (*get_addon_scene_json)(const char* addon_id);

    /* Lifecycle, UI, HTTP & Render Pass hooks */
    void        (*on_update)(RaySeedUpdateFn fn, void* ud);
    void        (*on_imgui)(RaySeedImguiFn fn, void* ud);
    /* HTTP command handler; queued by AgentServer and always invoked on the main thread before on_update/render */
    void        (*on_http_command)(const char* cmd_name, RaySeedHttpCmdFn fn, void* ud);
    void        (*register_pass)(RaySeedRenderStage stage, RaySeedPassFn fn, void* ud);

    /* Minimal Obsidian Mono UI widgets so addons need ZERO internal ImGui headers */
    int         (*ui_collapsing_header)(const char* label);
    void        (*ui_text)(const char* text);
    int         (*ui_slider_float)(const char* label, float* value, float min_val, float max_val);
    int         (*ui_checkbox)(const char* label, int* value);

    void        (*on_shutdown)(RaySeedShutdownFn fn, void* ud);
    void*       _reserved[15];
} RaySeedAPI;

#ifdef __cplusplus
}
#endif

#endif /* RAYSEED_API_H */
