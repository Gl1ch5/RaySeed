// Reference RaySeed Addon: Vignette Example
// Demonstrates all 4 hooks (on_update, on_imgui, on_http_command, register_pass)
// using ONLY the stable C contract "rayseed_api.h" (zero internal engine headers).
#include "rayseed_api.h"

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

namespace {

struct VignetteState {
    const RaySeedAPI* api = nullptr;
    int   enabled = 1;
    float targetStrength = 0.25f;
    float currentStrength = 0.25f;

    // Lazy Vulkan compute resources
    VkDevice              device = VK_NULL_HANDLE;
    VkDescriptorSetLayout descLayout = VK_NULL_HANDLE;
    VkPipelineLayout      pipeLayout = VK_NULL_HANDLE;
    VkPipeline            pipeline = VK_NULL_HANDLE;
    VkDescriptorPool      descPool = VK_NULL_HANDLE;
    VkDescriptorSet       descSet = VK_NULL_HANDLE;
    VkImageView           boundView = VK_NULL_HANDLE;
    bool                  initTried = false;

    PFN_vkCreateShaderModule        pCreateShaderModule = nullptr;
    PFN_vkDestroyShaderModule       pDestroyShaderModule = nullptr;
    PFN_vkCreateDescriptorSetLayout pCreateDescLayout = nullptr;
    PFN_vkCreatePipelineLayout      pCreatePipeLayout = nullptr;
    PFN_vkCreateComputePipelines    pCreateComputePipelines = nullptr;
    PFN_vkCreateDescriptorPool      pCreateDescPool = nullptr;
    PFN_vkAllocateDescriptorSets    pAllocDescSets = nullptr;
    PFN_vkUpdateDescriptorSets      pUpdateDescSets = nullptr;
    PFN_vkCmdBindPipeline           pCmdBindPipeline = nullptr;
    PFN_vkCmdBindDescriptorSets     pCmdBindDescSets = nullptr;
    PFN_vkCmdPushConstants          pCmdPushConstants = nullptr;
    PFN_vkCmdDispatch               pCmdDispatch = nullptr;
    PFN_vkDestroyPipeline           pDestroyPipeline = nullptr;
    PFN_vkDestroyPipelineLayout     pDestroyPipeLayout = nullptr;
    PFN_vkDestroyDescriptorSetLayout pDestroyDescLayout = nullptr;
    PFN_vkDestroyDescriptorPool     pDestroyDescPool = nullptr;
};

static VignetteState g_vig;

static bool parseJsonFloat(const char* json, const char* key, float& out) {
    if (!json || !key) return false;
    char pat[64];
    std::snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* p = std::strstr(json, pat);
    if (!p) return false;
    p = std::strchr(p + std::strlen(pat), ':');
    if (!p) return false;
    char* end = nullptr;
    float v = std::strtof(p + 1, &end);
    if (end == p + 1) return false;
    out = v;
    return true;
}

static bool parseJsonBool(const char* json, const char* key, int& out) {
    if (!json || !key) return false;
    char pat[64];
    std::snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* p = std::strstr(json, pat);
    if (!p) return false;
    p = std::strchr(p + std::strlen(pat), ':');
    if (!p) return false;
    ++p;
    while (*p == ' ' || *p == '\t') ++p;
    if (std::strncmp(p, "true", 4) == 0) { out = 1; return true; }
    if (std::strncmp(p, "false", 5) == 0) { out = 0; return true; }
    return false;
}

static bool initVulkanPass(VignetteState& st, const RaySeedPassCtx* ctx) {
    st.initTried = true;
    auto gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(ctx->vk_get_device_proc_addr);
    VkDevice dev = reinterpret_cast<VkDevice>(ctx->device);
    if (!gdpa || !dev) return false;
    st.device = dev;

    #define LOAD_FN(field, name) st.field = reinterpret_cast<decltype(st.field)>(gdpa(dev, #name)); if (!st.field) return false
    LOAD_FN(pCreateShaderModule, vkCreateShaderModule);
    LOAD_FN(pDestroyShaderModule, vkDestroyShaderModule);
    LOAD_FN(pCreateDescLayout, vkCreateDescriptorSetLayout);
    LOAD_FN(pCreatePipeLayout, vkCreatePipelineLayout);
    LOAD_FN(pCreateComputePipelines, vkCreateComputePipelines);
    LOAD_FN(pCreateDescPool, vkCreateDescriptorPool);
    LOAD_FN(pAllocDescSets, vkAllocateDescriptorSets);
    LOAD_FN(pUpdateDescSets, vkUpdateDescriptorSets);
    LOAD_FN(pCmdBindPipeline, vkCmdBindPipeline);
    LOAD_FN(pCmdBindDescSets, vkCmdBindDescriptorSets);
    LOAD_FN(pCmdPushConstants, vkCmdPushConstants);
    LOAD_FN(pCmdDispatch, vkCmdDispatch);
    LOAD_FN(pDestroyPipeline, vkDestroyPipeline);
    LOAD_FN(pDestroyPipeLayout, vkDestroyPipelineLayout);
    LOAD_FN(pDestroyDescLayout, vkDestroyDescriptorSetLayout);
    LOAD_FN(pDestroyDescPool, vkDestroyDescriptorPool);
    #undef LOAD_FN

    std::ifstream f("engine/build/addons/vignette_example/shaders/vignette.comp.spv", std::ios::binary | std::ios::ate);
    if (!f.is_open()) return false;
    size_t sz = size_t(f.tellg());
    if (sz < 4 || (sz % 4) != 0) return false;
    f.seekg(0);
    std::vector<uint32_t> code(sz / 4);
    f.read(reinterpret_cast<char*>(code.data()), std::streamsize(sz));

    VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smci.codeSize = sz;
    smci.pCode = code.data();
    VkShaderModule mod = VK_NULL_HANDLE;
    if (st.pCreateShaderModule(dev, &smci, nullptr, &mod) != VK_SUCCESS) return false;

    VkDescriptorSetLayoutBinding b{};
    b.binding = 0;
    b.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    b.descriptorCount = 1;
    b.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

    VkDescriptorSetLayoutCreateInfo dlci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dlci.bindingCount = 1;
    dlci.pBindings = &b;
    if (st.pCreateDescLayout(dev, &dlci, nullptr, &st.descLayout) != VK_SUCCESS) {
        st.pDestroyShaderModule(dev, mod, nullptr);
        return false;
    }

    VkPushConstantRange pcr{VK_SHADER_STAGE_COMPUTE_BIT, 0, 12};
    VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &st.descLayout;
    plci.pushConstantRangeCount = 1;
    plci.pPushConstantRanges = &pcr;
    if (st.pCreatePipeLayout(dev, &plci, nullptr, &st.pipeLayout) != VK_SUCCESS) {
        st.pDestroyShaderModule(dev, mod, nullptr);
        return false;
    }

    VkComputePipelineCreateInfo cpci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cpci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    cpci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    cpci.stage.module = mod;
    cpci.stage.pName = "main";
    cpci.layout = st.pipeLayout;
    VkResult res = st.pCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, nullptr, &st.pipeline);
    st.pDestroyShaderModule(dev, mod, nullptr);
    if (res != VK_SUCCESS) return false;

    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1};
    VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpci.maxSets = 1;
    dpci.poolSizeCount = 1;
    dpci.pPoolSizes = &ps;
    if (st.pCreateDescPool(dev, &dpci, nullptr, &st.descPool) != VK_SUCCESS) return false;

    VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dsai.descriptorPool = st.descPool;
    dsai.descriptorSetCount = 1;
    dsai.pSetLayouts = &st.descLayout;
    return st.pAllocDescSets(dev, &dsai, &st.descSet) == VK_SUCCESS;
}

static void onUpdate(float dt, void* ud) {
    auto* st = static_cast<VignetteState*>(ud);
    float goal = st->enabled ? st->targetStrength : 0.0f;
    float alpha = 1.0f - std::exp(-dt * 12.0f);
    st->currentStrength += (goal - st->currentStrength) * alpha;
}

static void onImgui(void* ud) {
    auto* st = static_cast<VignetteState*>(ud);
    if (!st->api || !st->api->ui_collapsing_header) return;
    if (st->api->ui_collapsing_header("Vignette Addon")) {
        st->api->ui_checkbox("Enable Vignette", &st->enabled);
        st->api->ui_slider_float("Vignette Strength", &st->targetStrength, 0.0f, 1.0f);
    }
}

static int onSetVignette(const char* args_json, char* out_buf, size_t out_cap, void* ud) {
    auto* st = static_cast<VignetteState*>(ud);
    float s = st->targetStrength;
    if (parseJsonFloat(args_json, "strength", s)) {
        if (s < 0.0f) s = 0.0f;
        if (s > 1.0f) s = 1.0f;
        st->targetStrength = s;
        st->currentStrength = s;
    }
    parseJsonBool(args_json, "enabled", st->enabled);
    std::snprintf(out_buf, out_cap, "{\"ok\":true,\"enabled\":%s,\"strength\":%.3f}",
                  st->enabled ? "true" : "false", st->targetStrength);
    return 1;
}

static void onShutdown(void* ud) {
    auto* st = static_cast<VignetteState*>(ud);
    if (!st || !st->device) return;
    if (st->pipeline && st->pDestroyPipeline) { st->pDestroyPipeline(st->device, st->pipeline, nullptr); st->pipeline = VK_NULL_HANDLE; }
    if (st->pipeLayout && st->pDestroyPipeLayout) { st->pDestroyPipeLayout(st->device, st->pipeLayout, nullptr); st->pipeLayout = VK_NULL_HANDLE; }
    if (st->descPool && st->pDestroyDescPool) { st->pDestroyDescPool(st->device, st->descPool, nullptr); st->descPool = VK_NULL_HANDLE; st->descSet = VK_NULL_HANDLE; }
    if (st->descLayout && st->pDestroyDescLayout) { st->pDestroyDescLayout(st->device, st->descLayout, nullptr); st->descLayout = VK_NULL_HANDLE; }
    st->boundView = VK_NULL_HANDLE;
    st->device = VK_NULL_HANDLE;
    st->initTried = false;
}

static void onPostTonemap(const RaySeedPassCtx* ctx, void* ud) {
    auto* st = static_cast<VignetteState*>(ud);
    if (!ctx || !ctx->post_view || st->currentStrength <= 0.0005f) return;
    if (!st->pipeline && !st->initTried) initVulkanPass(*st, ctx);
    if (!st->pipeline || !st->descSet) return;

    VkImageView view = reinterpret_cast<VkImageView>(ctx->post_view);
    if (view != st->boundView) {
        VkDescriptorImageInfo ii{VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_GENERAL};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = st->descSet;
        w.dstBinding = 0;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        w.pImageInfo = &ii;
        st->pUpdateDescSets(st->device, 1, &w, 0, nullptr);
        st->boundView = view;
    }

    VkCommandBuffer cmd = reinterpret_cast<VkCommandBuffer>(ctx->cmd_buffer);
    struct { float strength; uint32_t w; uint32_t h; } pc{
        st->currentStrength, ctx->display_width, ctx->display_height
    };
    st->pCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, st->pipeline);
    st->pCmdBindDescSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, st->pipeLayout, 0, 1, &st->descSet, 0, nullptr);
    st->pCmdPushConstants(cmd, st->pipeLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
    st->pCmdDispatch(cmd, (ctx->display_width + 7) / 8, (ctx->display_height + 7) / 8, 1);
}

} // namespace

extern "C" void rayseed_addon_vignette_example_init(const RaySeedAPI* api) {
    if (!api || api->api_version != RAYSEED_API_VERSION) return;
    g_vig.api = api;

    const char* cfg = api->get_addon_scene_json ? api->get_addon_scene_json("vignette_example") : nullptr;
    parseJsonFloat(cfg, "strength", g_vig.targetStrength);
    parseJsonBool(cfg, "enabled", g_vig.enabled);
    g_vig.currentStrength = g_vig.enabled ? g_vig.targetStrength : 0.0f;

    api->on_update(&onUpdate, &g_vig);
    api->on_imgui(&onImgui, &g_vig);
    api->on_http_command("setVignette", &onSetVignette, &g_vig);
    api->register_pass(RS_STAGE_POST_TONEMAP, &onPostTonemap, &g_vig);
    if (api->on_shutdown) api->on_shutdown(&onShutdown, &g_vig);
    if (api->log) api->log("vignette_example", "Initialized (v1.0.0)");
}
