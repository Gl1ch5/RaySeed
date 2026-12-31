#pragma once
#include "hdr_loader.hpp"
#include "lut_loader.hpp"
#include "math_types.hpp"
#include "hud_overlay.hpp"
#include "scene.hpp"
#include "addon_host.hpp"
#include "streamline_bridge.hpp"
#include "nrd_bridge.hpp"
#include "upscaler_bridge.hpp"
#include "fg_bridge.hpp"
#include "latency_bridge.hpp"
#include "vk_loader.hpp"
#include "rt_accel.hpp"
#include "raster_gbuffer.hpp"
#if defined(_WIN32) && defined(AETHER_ENABLE_IMGUI)
  #ifndef IMGUI_IMPL_VULKAN_NO_PROTOTYPES
    #define IMGUI_IMPL_VULKAN_NO_PROTOTYPES
  #endif
  #include "imgui.h"
  #include "backends/imgui_impl_win32.h"
  #include "backends/imgui_impl_vulkan.h"
#endif
#include <functional>
#include <future>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace aether {

struct GpuImage {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    uint32_t width = 0;
    uint32_t height = 0;
    VkDeviceSize allocBytes = 0;
};

struct GpuBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceSize size = 0;
    VkDeviceSize allocBytes = 0;
};

struct RendererInitOptions {
    bool forceSwBvh = false;
    bool enableValidation = false;
    bool headless = false;
    bool enableMfgUnlocker = false;
};

class VulkanRenderer {
public:
    VkApi vk;
    StreamlineBridge sl;
    NrdBridge nrd;
    UpscalerBridge upscaler;
    FgBridge fg;
    LatencyBridge latency;

    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queueFamily = 0;
    std::string gpuName = "Unknown GPU";

    uint32_t displayW = 1280;
    uint32_t displayH = 720;
    uint32_t renderW = 1280;
    uint32_t renderH = 720;
    std::string shaderDir = "shaders";

#ifdef _WIN32
    HWND nativeHwnd = nullptr;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat swapFormat = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D swapExtent{1280, 720};
    std::vector<VkImage> swapImages;
    std::vector<VkImageView> swapImageViews;
    std::vector<VkFramebuffer> swapFramebuffers;
    VkRenderPass imguiRenderPass = VK_NULL_HANDLE;
    VkDescriptorPool imguiDescPool = VK_NULL_HANDLE;
    bool imguiInitialized = false;
    bool swapchainNeedsRecreate = false;
    bool dlssGConfigurePending = false;
    VkPresentModeKHR swapPresentMode = VK_PRESENT_MODE_FIFO_KHR;
    VkSemaphore semImageAvail = VK_NULL_HANDLE;
    std::vector<VkSemaphore> semRenderDone;
#endif

    VkCommandPool cmdPool = VK_NULL_HANDLE;
    VkCommandBuffer cmdBuf = VK_NULL_HANDLE;
    VkFence renderFence = VK_NULL_HANDLE;
    bool fenceInFlight = false;
    bool deviceLost = false;
    bool dlssResetPending = true;
    bool nrdResetPending = true;
    bool nrdDeferred = false;
    bool taaResetPending = true;
    bool headlessMode = false;
    bool extAntiLag2Enabled = false;
    bool extNvLowLatency2Enabled = false;
    UpscalerMode upscalerMode = UpscalerMode::Taa;
    UpscalerPreset upscalerPreset = UpscalerPreset::NativeAA;
    FrameGenMode frameGenMode = FrameGenMode::Off;
    int frameGenMult = 2;
    LatencyMode latencyMode = LatencyMode::Off;
    bool latewarpMouseCaptured = false;
    float latewarpMouseSens = 0.0022f;
    float lastLatewarpDeg = 0.0f;
    bool validationEnabled = false;

    // Buffers
    GpuBuffer uboBuf;
    GpuBuffer objBuf;
    GpuBuffer matBuf;
    GpuBuffer lightBuf;
    GpuBuffer bvhBuf; // Lumen-style 16x16 Screen Probes (up to 128x72 = 9,216 probes)
    GpuBuffer readbackBuf;
    GpuBuffer hudStagingBuf;
    GpuBuffer autoExpBuf; // 16-byte SSBO: adaptedExposure, avgLuminance
    GpuBuffer objMotionBuf; // per-object prevFromCurr Mat4 for motion vectors
    GpuBuffer swMeshVertBuf;
    GpuBuffer swMeshNormalBuf;
    GpuBuffer swMeshUvBuf;
    GpuBuffer swMeshIndexBuf;
    bool hasUploadedGeometryOnce = false;

    // Render-resolution images (renderW x renderH)
    GpuImage gAlbedoMetal;
    GpuImage gNormalRough;
    GpuImage gWorldPosDepth;
    GpuImage gEmissiveCoat;
    GpuImage imgDummy; // 1x1 placeholder for legacy unused descriptor slots 8..10, 14 (saves ~15-60 MB VRAM)
    GpuImage gDepth;
    GpuImage gMotionVec;
    GpuImage gReactiveMask; // Direct R16_SFLOAT (compatible with both gbuffer.comp and Streamline DLSS-RR, zero blit!)

    VkPipelineCache pipelineCache = VK_NULL_HANDLE;
    VkQueryPool tsQueryPool = VK_NULL_HANDLE;
    float timestampPeriodNs = 0.0f;
    bool gpuTimingsValid = false;
    float gpuMsGBuffer = 0.0f, gpuMsPathTrace = 0.0f, gpuMsReconstruct = 0.0f;
    float gpuMsAutoExp = 0.0f, gpuMsPost = 0.0f, gpuMsTotal = 0.0f;
    uint64_t vramAllocatedBytes = 0;
    float vramAllocatedMb() const {
        return float(double(vramAllocatedBytes + rtAccel.rtVramAllocatedBytes) / (1024.0 * 1024.0));
    }
    GpuImage imgHistRefl[2];
    GpuImage imgTaaHist[2];
    GpuImage imgRestirRes[2];
    GpuImage imgRestirGeom[2];
    GpuImage imgRestirGi[2];
    GpuImage imgRestirGiMeta[2];
    GpuImage imgBindlessWhite;
    std::vector<GpuImage> bindlessTextures;
    GpuImage imgHdrInput;
    GpuImage gRrAlbedo;
    GpuImage gRrSpecAlbedo;
    GpuImage gRrNormals;
    GpuImage gRrRoughness;
    GpuImage gSpecHitDist;
    // NVIDIA NRD buffers (renderW x renderH)
    GpuImage gNrdViewZ;
    GpuImage gNrdNormalRough;
    GpuImage gNrdDiffIn;
    GpuImage gNrdSpecIn;
    GpuImage gNrdDiffOut;
    GpuImage gNrdSpecOut;

    // Display-resolution images (displayW x displayH)
    GpuImage imgHdrOutput; // DLSS SR output
    GpuImage imgHud;       // PS1-Era Minimalist HUD overlay
    GpuImage imgFinal;     // Final swapchain output
    GpuImage imgPreWarp;   // Pre-Latewarp LDR copy (displayW x displayH)

    // Poly Haven HDRI
    GpuImage imgHdri;
    VkSampler hdriSampler = VK_NULL_HANDLE;
    std::string loadedHdriPath;

    // Poly Haven PBR Material Texture2DArrays (5 layers x 10 mip levels: Fabric, Wood, Brick, Metal, Leather)
    GpuImage imgPbrAlbedo;
    GpuImage imgPbrNormal;
    GpuImage imgPbrRough;
    VkSampler pbrSampler = VK_NULL_HANDLE;

    bool lodEnabled = true;
    bool enableJitter = true;
    ReconstructMode reconstructMode = ReconstructMode::DlssRR;
    RrPreset rrPreset = RrPreset::Default;
    int lightingMode = 0; // 0 = Path Tracing, 1 = Hybrid RTX (Cyberpunk), 2 = Screen-Space (GTAO+SSR+SSGI), 3 = Raster Only (Direct+Sky)
    int hybridPreset = 1; // 0 = Medium (RTAO), 1 = Ultra (0.5 rpp 1-bounce GI), 2 = Psycho (1 rpp 1-bounce GI)
    bool hybridRtShadows = true;
    bool hybridRtRefl = true;
    float hybridRoughCutoff = 0.55f;
    int ptSpp = 1;
    int ptBounces = 2;
    bool restirGiEnabled = false; // OFF by default for sharpest DLSS-RR / NRD; toggle in Studio UI for RTXDI-style ReSTIR GI
    bool restirDiEnabled = true;  // Used only when scene has >4 lights
    bool restirResetPending = true;
    bool hwRtSupported = false;
    RtAccelManager rtAccel;
    std::vector<GpuObject> cachedGpuObjs;
    std::vector<GpuMaterial> cachedGpuMats;
    bool tlasUpdatePending = false;
    uint32_t pendingTlasCount = 0;

    // Mini-ReShade (Color Grading, Auto-Exposure, 3D LUT)
    ColorGradingSettings colorGrading;
    GpuImage imgLut3D;
    VkSampler lutSampler = VK_NULL_HANDLE;
    uint32_t activeLutSize = 0;
    std::vector<std::string> lutFiles;
    float lastDeltaTime = 0.016f;

    // Pipelines & Descriptors (Pure Path Tracing v4.3 — legacy hybrid archived in legacy_hybrid/)
    VkDescriptorSetLayout descLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    VkDescriptorSet descSets[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};

    VkPipeline pipeGBuffer = VK_NULL_HANDLE;
    VkPipeline pipeRasterGBuffer = VK_NULL_HANDLE;
    VkPipeline pipeRasterResolve = VK_NULL_HANDLE;
    GpuImage gRasterDepth;
    VkRenderPass rasterRenderPass = VK_NULL_HANDLE;
    VkFramebuffer rasterFramebuffer = VK_NULL_HANDLE;
    GpuBuffer rasterVB;
    GpuBuffer rasterIB;
    uint32_t rasterIndexCount = 0;
    bool rasterGeomDirty = true;
    bool lastRasterInfiniteGround = false;
    VkPipeline pipePathTrace = VK_NULL_HANDLE;
    VkPipeline pipePtDenoise = VK_NULL_HANDLE;
    VkPipeline pipeNrdComposite = VK_NULL_HANDLE;
    VkPipeline pipeAutoExp = VK_NULL_HANDLE;
    VkPipeline pipeTaa = VK_NULL_HANDLE;
    VkPipeline pipePost = VK_NULL_HANDLE;
    VkPipeline pipeLatewarp = VK_NULL_HANDLE;

    uint32_t frameIndex = 0;
    int pingPong = 0;
    Mat4 prevViewProj{};
    Mat4 prevWorldToView{};
    Mat4 prevViewToClip{};
    float prevJitterX = 0.0f;
    float prevJitterY = 0.0f;

    static constexpr size_t MAX_OBJECTS = aether::MAX_OBJECTS;
    static constexpr size_t MAX_MATERIALS = aether::MAX_MATERIALS;
    static constexpr size_t MAX_LIGHTS = aether::MAX_LIGHTS;
    static constexpr size_t MAX_BVH_NODES = aether::MAX_BVH_NODES;

    static float halton(uint32_t idx, uint32_t base) {
        float f = 1.0f, r = 0.0f;
        while (idx > 0) {
            f /= float(base);
            r += f * float(idx % base);
            idx /= base;
        }
        return r;
    }

    uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) {
        VkPhysicalDeviceMemoryProperties mp{};
        vk.vkGetPhysicalDeviceMemoryProperties(physDevice, &mp);
        for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
            if ((typeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props) {
                return i;
            }
        }
        return 0;
    }

    bool createBuffer(GpuBuffer& buf, VkDeviceSize sz, VkBufferUsageFlags usage,
                      VkMemoryPropertyFlags props, bool mapIt = true) {
        VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        ci.size = sz;
        ci.usage = usage;
        ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vk.vkCreateBuffer(device, &ci, nullptr, &buf.buffer) != VK_SUCCESS) return false;

        VkMemoryRequirements mr{};
        vk.vkGetBufferMemoryRequirements(device, buf.buffer, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size;
        ai.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, props);
        if (vk.vkAllocateMemory(device, &ai, nullptr, &buf.memory) != VK_SUCCESS) return false;
        vk.vkBindBufferMemory(device, buf.buffer, buf.memory, 0);
        buf.size = sz;
        buf.allocBytes = mr.size;
        vramAllocatedBytes += uint64_t(mr.size);
        if (mapIt) {
            vk.vkMapMemory(device, buf.memory, 0, sz, 0, &buf.mapped);
        }
        return true;
    }

    void destroyBuffer(GpuBuffer& buf) {
        if (buf.mapped) { vk.vkUnmapMemory(device, buf.memory); buf.mapped = nullptr; }
        if (buf.buffer) { vk.vkDestroyBuffer(device, buf.buffer, nullptr); buf.buffer = VK_NULL_HANDLE; }
        if (buf.memory) {
            vk.vkFreeMemory(device, buf.memory, nullptr);
            buf.memory = VK_NULL_HANDLE;
            vramAllocatedBytes = (vramAllocatedBytes >= uint64_t(buf.allocBytes)) ? (vramAllocatedBytes - uint64_t(buf.allocBytes)) : 0;
            buf.allocBytes = 0;
        }
    }

    bool createImage2D(GpuImage& img, uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags usage) {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = fmt;
        ci.extent = {w, h, 1};
        ci.mipLevels = 1;
        ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = usage;
        ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vk.vkCreateImage(device, &ci, nullptr, &img.image) != VK_SUCCESS) return false;

        VkMemoryRequirements mr{};
        vk.vkGetImageMemoryRequirements(device, img.image, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size;
        ai.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (vk.vkAllocateMemory(device, &ai, nullptr, &img.memory) != VK_SUCCESS) return false;
        vk.vkBindImageMemory(device, img.image, img.memory, 0);

        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = img.image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = fmt;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vk.vkCreateImageView(device, &vi, nullptr, &img.view) != VK_SUCCESS) return false;
        img.format = fmt;
        img.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        img.width = w;
        img.height = h;
        img.allocBytes = mr.size;
        vramAllocatedBytes += uint64_t(mr.size);
        return true;
    }

    bool createStorageImage(GpuImage& img, uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags extra = 0) {
        return createImage2D(img, w, h, fmt, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | extra);
    }

    bool createDepthImage(GpuImage& img, uint32_t w, uint32_t h) {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = VK_FORMAT_D32_SFLOAT;
        ci.extent = {w, h, 1};
        ci.mipLevels = 1;
        ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vk.vkCreateImage(device, &ci, nullptr, &img.image) != VK_SUCCESS) return false;

        VkMemoryRequirements mr{};
        vk.vkGetImageMemoryRequirements(device, img.image, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size;
        ai.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (vk.vkAllocateMemory(device, &ai, nullptr, &img.memory) != VK_SUCCESS) return false;
        vk.vkBindImageMemory(device, img.image, img.memory, 0);

        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = img.image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = VK_FORMAT_D32_SFLOAT;
        vi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        if (vk.vkCreateImageView(device, &vi, nullptr, &img.view) != VK_SUCCESS) return false;

        img.format = VK_FORMAT_D32_SFLOAT;
        img.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        img.width = w;
        img.height = h;
        img.allocBytes = mr.size;
        vramAllocatedBytes += uint64_t(mr.size);
        return true;
    }

    bool createRasterRenderPass() {
        if (rasterRenderPass) return true;
        VkFormat colorFmts[5] = {
            VK_FORMAT_R16G16B16A16_SFLOAT,
            VK_FORMAT_R16G16B16A16_SFLOAT,
            VK_FORMAT_R32G32B32A32_SFLOAT,
            VK_FORMAT_R16G16B16A16_SFLOAT,
            VK_FORMAT_R16G16_SFLOAT
        };
        VkAttachmentDescription atts[6]{};
        VkAttachmentReference colorRefs[5]{};
        for (int i = 0; i < 5; ++i) {
            atts[i].format = colorFmts[i];
            atts[i].samples = VK_SAMPLE_COUNT_1_BIT;
            atts[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            atts[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            atts[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            atts[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            atts[i].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            atts[i].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
            colorRefs[i] = {uint32_t(i), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        }
        atts[5].format = VK_FORMAT_D32_SFLOAT;
        atts[5].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[5].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[5].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[5].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        atts[5].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[5].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[5].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference depthRef = {5, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 5;
        subpass.pColorAttachments = colorRefs;
        subpass.pDepthStencilAttachment = &depthRef;

        VkSubpassDependency deps[2]{};
        deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        deps[0].dstSubpass = 0;
        deps[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        deps[0].srcAccessMask = 0;
        deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

        deps[1].srcSubpass = 0;
        deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        deps[1].dstStageMask = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
        deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        deps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rpci.attachmentCount = 6;
        rpci.pAttachments = atts;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &subpass;
        rpci.dependencyCount = 2;
        rpci.pDependencies = deps;
        return vk.vkCreateRenderPass(device, &rpci, nullptr, &rasterRenderPass) == VK_SUCCESS;
    }

    bool createRasterFramebuffer() {
        if (rasterFramebuffer) {
            vk.vkDestroyFramebuffer(device, rasterFramebuffer, nullptr);
            rasterFramebuffer = VK_NULL_HANDLE;
        }
        if (!rasterRenderPass || !gRasterDepth.view) return false;
        VkImageView views[6] = {
            gAlbedoMetal.view, gNormalRough.view, gWorldPosDepth.view,
            gEmissiveCoat.view, gMotionVec.view, gRasterDepth.view
        };
        VkFramebufferCreateInfo fbci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fbci.renderPass = rasterRenderPass;
        fbci.attachmentCount = 6;
        fbci.pAttachments = views;
        fbci.width = renderW;
        fbci.height = renderH;
        fbci.layers = 1;
        return vk.vkCreateFramebuffer(device, &fbci, nullptr, &rasterFramebuffer) == VK_SUCCESS;
    }

    bool createRasterGraphicsPipeline(const std::string& vertPath, const std::string& fragPath) {
        if (!rasterRenderPass || !pipeLayout || !vk.vkCreateGraphicsPipelines) return false;
        auto vBytes = readFileBytesAsync(vertPath);
        auto fBytes = readFileBytesAsync(fragPath);
        if (vBytes.empty() || fBytes.empty() || (vBytes.size() % 4) != 0 || (fBytes.size() % 4) != 0) {
            std::cerr << "[RaySeed] Hybrid RTX raster shaders missing: " << vertPath << " / " << fragPath << "\n";
            return false;
        }
        VkShaderModule vMod = VK_NULL_HANDLE, fMod = VK_NULL_HANDLE;
        VkShaderModuleCreateInfo vci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        vci.codeSize = vBytes.size();
        vci.pCode = reinterpret_cast<const uint32_t*>(vBytes.data());
        VkShaderModuleCreateInfo fci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        fci.codeSize = fBytes.size();
        fci.pCode = reinterpret_cast<const uint32_t*>(fBytes.data());
        if (vk.vkCreateShaderModule(device, &vci, nullptr, &vMod) != VK_SUCCESS ||
            vk.vkCreateShaderModule(device, &fci, nullptr, &fMod) != VK_SUCCESS) {
            if (vMod) vk.vkDestroyShaderModule(device, vMod, nullptr);
            if (fMod) vk.vkDestroyShaderModule(device, fMod, nullptr);
            return false;
        }

        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vMod;
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fMod;
        stages[1].pName = "main";

        VkVertexInputBindingDescription vBind{};
        vBind.binding = 0;
        vBind.stride = sizeof(RasterVertex);
        vBind.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

        VkVertexInputAttributeDescription vAttrs[5]{};
        vAttrs[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, uint32_t(offsetof(RasterVertex, px))};
        vAttrs[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, uint32_t(offsetof(RasterVertex, nx))};
        vAttrs[2] = {2, 0, VK_FORMAT_R32G32_SFLOAT,    uint32_t(offsetof(RasterVertex, u))};
        vAttrs[3] = {3, 0, VK_FORMAT_R32_SINT,         uint32_t(offsetof(RasterVertex, objId))};
        vAttrs[4] = {4, 0, VK_FORMAT_R32_SINT,         uint32_t(offsetof(RasterVertex, matId))};

        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &vBind;
        vi.vertexAttributeDescriptionCount = 5;
        vi.pVertexAttributeDescriptions = vAttrs;

        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_TRUE;
        ds.depthWriteEnable = VK_TRUE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS;

        VkPipelineColorBlendAttachmentState cbAtts[5]{};
        for (int i = 0; i < 5; ++i) {
            cbAtts[i].blendEnable = VK_FALSE;
            cbAtts[i].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                       VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 5;
        cb.pAttachments = cbAtts;

        VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates = dynStates;

        VkGraphicsPipelineCreateInfo gpci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gpci.stageCount = 2;
        gpci.pStages = stages;
        gpci.pVertexInputState = &vi;
        gpci.pInputAssemblyState = &ia;
        gpci.pViewportState = &vp;
        gpci.pRasterizationState = &rs;
        gpci.pMultisampleState = &ms;
        gpci.pDepthStencilState = &ds;
        gpci.pColorBlendState = &cb;
        gpci.pDynamicState = &dyn;
        gpci.layout = pipeLayout;
        gpci.renderPass = rasterRenderPass;
        gpci.subpass = 0;

        VkPipeline newPipe = VK_NULL_HANDLE;
        VkResult r = vk.vkCreateGraphicsPipelines(device, pipelineCache, 1, &gpci, nullptr, &newPipe);
        vk.vkDestroyShaderModule(device, vMod, nullptr);
        vk.vkDestroyShaderModule(device, fMod, nullptr);
        if (r != VK_SUCCESS) return false;
        if (pipeRasterGBuffer) vk.vkDestroyPipeline(device, pipeRasterGBuffer, nullptr);
        pipeRasterGBuffer = newPipe;
        return true;
    }

    void uploadRasterGeometry(Scene& scene, bool infiniteGround) {
        std::vector<Vec4> mVerts, mNormals, mUvs;
        std::vector<uint32_t> mIndices;
        {
            std::lock_guard<std::mutex> lock(scene.mtx);
            mVerts = scene.meshVerts;
            mNormals = scene.meshNormals;
            mUvs = scene.meshUvs;
            mIndices = scene.meshIndices;
        }
        std::vector<RasterVertex> verts;
        std::vector<uint32_t> idx;
        buildRasterGeometry(cachedGpuObjs, mVerts, mNormals, mUvs, mIndices, infiniteGround, verts, idx);
        rasterIndexCount = uint32_t(idx.size());
        rasterGeomDirty = false;
        lastRasterInfiniteGround = infiniteGround;
        if (verts.empty() || idx.empty()) return;

        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        VkDeviceSize vbBytes = VkDeviceSize(verts.size()) * sizeof(RasterVertex);
        if (rasterVB.size < vbBytes) {
            destroyBuffer(rasterVB);
            createBuffer(rasterVB, std::max<VkDeviceSize>(vbBytes, vbBytes * 3 / 2), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, hostProps);
        }
        if (rasterVB.mapped) std::memcpy(rasterVB.mapped, verts.data(), size_t(vbBytes));

        VkDeviceSize ibBytes = VkDeviceSize(idx.size()) * sizeof(uint32_t);
        if (rasterIB.size < ibBytes) {
            destroyBuffer(rasterIB);
            createBuffer(rasterIB, std::max<VkDeviceSize>(ibBytes, ibBytes * 3 / 2), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, hostProps);
        }
        if (rasterIB.mapped) std::memcpy(rasterIB.mapped, idx.data(), size_t(ibBytes));
    }

    void destroyImage(GpuImage& img) {
        if (img.view) { vk.vkDestroyImageView(device, img.view, nullptr); img.view = VK_NULL_HANDLE; }
        if (img.image) { vk.vkDestroyImage(device, img.image, nullptr); img.image = VK_NULL_HANDLE; }
        if (img.memory) {
            vk.vkFreeMemory(device, img.memory, nullptr);
            img.memory = VK_NULL_HANDLE;
            vramAllocatedBytes = (vramAllocatedBytes >= uint64_t(img.allocBytes)) ? (vramAllocatedBytes - uint64_t(img.allocBytes)) : 0;
            img.allocBytes = 0;
        }
        img.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    }

    void transitionImage(VkCommandBuffer cmd, VkImage image, VkImageLayout oldL, VkImageLayout newL,
                         VkAccessFlags srcA, VkAccessFlags dstA,
                         VkPipelineStageFlags srcS, VkPipelineStageFlags dstS) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.oldLayout = oldL;
        b.newLayout = newL;
        b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        b.srcAccessMask = srcA;
        b.dstAccessMask = dstA;
        vk.vkCmdPipelineBarrier(cmd, srcS, dstS, 0, 0, nullptr, 0, nullptr, 1, &b);
    }


    bool createPbrArrayImage(GpuImage& img, uint32_t baseSize, uint32_t layers, uint32_t mips) {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = VK_FORMAT_R8G8B8A8_UNORM;
        ci.extent = {baseSize, baseSize, 1};
        ci.mipLevels = mips;
        ci.arrayLayers = layers;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vk.vkCreateImage(device, &ci, nullptr, &img.image) != VK_SUCCESS) return false;

        VkMemoryRequirements mr{};
        vk.vkGetImageMemoryRequirements(device, img.image, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size;
        ai.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (vk.vkAllocateMemory(device, &ai, nullptr, &img.memory) != VK_SUCCESS) return false;
        vk.vkBindImageMemory(device, img.image, img.memory, 0);

        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = img.image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        vi.format = VK_FORMAT_R8G8B8A8_UNORM;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, layers};
        if (vk.vkCreateImageView(device, &vi, nullptr, &img.view) != VK_SUCCESS) return false;
        img.format = VK_FORMAT_R8G8B8A8_UNORM;
        img.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        img.width = baseSize;
        img.height = baseSize;
        return true;
    }

    static std::vector<uint8_t> readFileBytesAsync(const std::string& path) {
        std::vector<uint8_t> out;
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f.is_open()) return out;
        auto sz = f.tellg();
        if (sz <= 0) return out;
        out.resize(size_t(sz));
        f.seekg(0);
        f.read(reinterpret_cast<char*>(out.data()), sz);
        if (f.gcount() != sz) out.clear();
        return out;
    }

    bool uploadRgbaTexture2D(GpuImage& dst, uint32_t w, uint32_t h, const uint8_t* rgba) {
        if (!rgba || w == 0 || h == 0) return false;
        destroyImage(dst);
        if (!createImage2D(dst, w, h, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)) return false;
        VkDeviceSize bytes = VkDeviceSize(w) * VkDeviceSize(h) * 4;
        GpuBuffer stg{};
        if (!createBuffer(stg, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true)) {
            destroyImage(dst);
            return false;
        }
        std::memcpy(stg.mapped, rgba, size_t(bytes));
        vk.vkResetCommandBuffer(cmdBuf, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk.vkBeginCommandBuffer(cmdBuf, &bi);
        transitionImage(cmdBuf, dst.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {w, h, 1};
        vk.vkCmdCopyBufferToImage(cmdBuf, stg.buffer, dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        transitionImage(cmdBuf, dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        vk.vkEndCommandBuffer(cmdBuf);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmdBuf;
        vk.vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        vk.vkQueueWaitIdle(queue);
        dst.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        destroyBuffer(stg);
        return true;
    }

    static bool decodeSimpleTexture(const std::string& uri, uint32_t& outW, uint32_t& outH, std::vector<uint8_t>& outRgba) {
        outRgba.clear();
        if (uri.rfind("proc:", 0) == 0) {
            outW = 128; outH = 128;
            outRgba.resize(outW * outH * 4, 255);
            for (uint32_t y = 0; y < outH; ++y) {
                for (uint32_t x = 0; x < outW; ++x) {
                    uint8_t r = 220, g = 220, b = 220;
                    if (uri == "proc:checker") {
                        bool c = (((x >> 4) + (y >> 4)) & 1) != 0;
                        r = g = b = c ? 235 : 55;
                    } else if (uri == "proc:grid") {
                        bool line = (x % 32) < 2 || (y % 32) < 2;
                        r = g = b = line ? 60 : 225;
                    } else if (uri == "proc:brick") {
                        uint32_t row = y / 16;
                        uint32_t bx = (x + (row & 1 ? 16 : 0)) % 32;
                        uint32_t by = y % 16;
                        bool mortar = (bx < 2 || by < 2);
                        r = mortar ? 185 : 175; g = mortar ? 180 : 72; b = mortar ? 172 : 54;
                    } else if (uri == "proc:wood") {
                        float v = std::sin(float(y) * 0.25f + std::sin(float(x) * 0.08f) * 2.5f) * 0.5f + 0.5f;
                        r = uint8_t(110 + v * 65); g = uint8_t(72 + v * 45); b = uint8_t(42 + v * 28);
                    }
                    size_t idx = (size_t(y) * outW + x) * 4;
                    outRgba[idx] = r; outRgba[idx + 1] = g; outRgba[idx + 2] = b; outRgba[idx + 3] = 255;
                }
            }
            return true;
        }
        std::ifstream f(uri, std::ios::binary);
        if (!f.is_open()) return false;
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (data.size() >= 54 && data[0] == 'B' && data[1] == 'M') {
            uint32_t off = data[10] | (data[11] << 8) | (data[12] << 16) | (data[13] << 24);
            int32_t bw = int32_t(data[18] | (data[19] << 8) | (data[20] << 16) | (data[21] << 24));
            int32_t bh = int32_t(data[22] | (data[23] << 8) | (data[24] << 16) | (data[25] << 24));
            uint16_t bpp = uint16_t(data[28] | (data[29] << 8));
            if (bw <= 0 || bh == 0 || (bpp != 24 && bpp != 32)) return false;
            bool topDown = bh < 0;
            uint32_t ah = uint32_t(topDown ? -bh : bh);
            outW = uint32_t(bw); outH = ah;
            uint32_t stride = ((outW * (bpp / 8) + 3) & ~3u);
            if (off + size_t(stride) * outH > data.size()) return false;
            outRgba.resize(size_t(outW) * outH * 4, 255);
            for (uint32_t y = 0; y < outH; ++y) {
                uint32_t sy = topDown ? y : (outH - 1 - y);
                const uint8_t* row = data.data() + off + size_t(sy) * stride;
                for (uint32_t x = 0; x < outW; ++x) {
                    const uint8_t* p = row + size_t(x) * (bpp / 8);
                    size_t di = (size_t(y) * outW + x) * 4;
                    outRgba[di] = p[2]; outRgba[di + 1] = p[1]; outRgba[di + 2] = p[0];
                    outRgba[di + 3] = (bpp == 32) ? p[3] : 255;
                }
            }
            return true;
        }
        return false;
    }

    void createBindlessFallback() {
        uint8_t white[4] = {255, 255, 255, 255};
        uploadRgbaTexture2D(imgBindlessWhite, 1, 1, white);
    }

    void syncBindlessTextures(Scene& scene) {
        if (!scene.texturesDirty) return;
        std::vector<std::string> paths;
        {
            std::lock_guard<std::mutex> lk(scene.mtx);
            paths = scene.texturePaths;
            scene.texturesDirty = false;
        }
        if (paths.size() > 64) paths.resize(64);
        if (paths.size() < bindlessTextures.size()) {
            for (size_t i = paths.size(); i < bindlessTextures.size(); ++i) destroyImage(bindlessTextures[i]);
            bindlessTextures.resize(paths.size());
        } else if (paths.size() > bindlessTextures.size()) {
            bindlessTextures.resize(paths.size());
        }
        for (size_t i = 0; i < paths.size(); ++i) {
            if (bindlessTextures[i].image != VK_NULL_HANDLE) continue;
            uint32_t w = 0, h = 0;
            std::vector<uint8_t> rgba;
            if (decodeSimpleTexture(paths[i], w, h, rgba)) {
                uploadRgbaTexture2D(bindlessTextures[i], w, h, rgba.data());
            }
        }
        updateAllDescriptorSets();
    }

    bool loadPbrPack(const std::string& path = "engine/assets/pbr/pbr_pack.bin",
                     const std::vector<uint8_t>* preloadedFile = nullptr) {
        uint32_t layers = 5, baseSize = 4, mips = 1;
        std::vector<uint8_t> raw;
        bool okFile = false;
        std::vector<uint8_t> localBuf;
        const std::vector<uint8_t>* fileData = preloadedFile;
        if (!fileData) {
            localBuf = readFileBytesAsync(path);
            fileData = &localBuf;
        }
        if (fileData && fileData->size() >= 20) {
            const uint8_t* ptr = fileData->data();
            uint32_t ver = 0;
            std::memcpy(&ver, ptr + 4, 4);
            std::memcpy(&layers, ptr + 8, 4);
            std::memcpy(&baseSize, ptr + 12, 4);
            std::memcpy(&mips, ptr + 16, 4);
            if (std::memcmp(ptr, "APBR", 4) == 0 && ver == 1 &&
                layers >= 5 && layers <= 64 && baseSize >= 4 && baseSize <= 4096 && mips >= 1 && mips <= 13) {
                size_t perLayerBytes = 0;
                for (uint32_t m = 0; m < mips; ++m) {
                    uint32_t sz = std::max(1u, baseSize >> m);
                    perLayerBytes += size_t(sz) * sz * 4;
                }
                size_t expectedBytes = 3 * size_t(layers) * perLayerBytes;
                size_t total = fileData->size() - 20;
                if (expectedBytes > 0 && total >= expectedBytes) {
                    raw.assign(ptr + 20, ptr + 20 + expectedBytes);
                    okFile = true;
                    std::cout << "[RaySeed PBR] Loaded Poly Haven PBR pack: " << path
                              << " (v" << ver << ", " << layers << " materials, " << baseSize << "x" << baseSize
                              << ", " << mips << " mip LODs)\n";
                } else {
                    std::cerr << "[RaySeed PBR] Invalid PBR pack size in " << path
                              << " (got " << total << " bytes, expected " << expectedBytes << ") — using fallback.\n";
                }
            } else {
                std::cerr << "[RaySeed PBR] Unsupported or corrupt PBR pack header in " << path
                          << " (ver=" << ver << ", layers=" << layers << ", size=" << baseSize << ", mips=" << mips << ") — using fallback.\n";
            }
        }
        if (!okFile) {
            layers = 6; baseSize = 4; mips = 1;
            size_t mapBytes = size_t(layers) * baseSize * baseSize * 4;
            raw.assign(3 * mapBytes, 180);
            // Map 1 is tangent-space normal: neutral flat normal is (0, 0, 1) -> (128, 128, 255, 255)
            for (size_t i = 0; i < mapBytes; i += 4) {
                raw[mapBytes + i + 0] = 128;
                raw[mapBytes + i + 1] = 128;
                raw[mapBytes + i + 2] = 255;
                raw[mapBytes + i + 3] = 255;
            }
            std::cout << "[RaySeed PBR] Using fallback neutral PBR textures (flat tangent normals).\n";
        }

        if (!pbrSampler) {
            VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            sci.magFilter = VK_FILTER_LINEAR;
            sci.minFilter = VK_FILTER_LINEAR;
            sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sci.maxLod = float(mips);
            vk.vkCreateSampler(device, &sci, nullptr, &pbrSampler);
        }

        GpuImage* targets[3] = {&imgPbrAlbedo, &imgPbrNormal, &imgPbrRough};
        for (int t = 0; t < 3; ++t) {
            createPbrArrayImage(*targets[t], baseSize, layers, mips);
        }

        GpuBuffer staging;
        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        createBuffer(staging, raw.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, hostProps, true);
        std::memcpy(staging.mapped, raw.data(), raw.size());

        vk.vkResetCommandBuffer(cmdBuf, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk.vkBeginCommandBuffer(cmdBuf, &bi);

        size_t byteOffset = 0;
        for (int t = 0; t < 3; ++t) {
            VkImageMemoryBarrier b1{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            b1.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            b1.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            b1.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b1.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b1.image = targets[t]->image;
            b1.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, layers};
            b1.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            vk.vkCmdPipelineBarrier(cmdBuf, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b1);

            std::vector<VkBufferImageCopy> copies;
            for (uint32_t layer = 0; layer < layers; ++layer) {
                for (uint32_t m = 0; m < mips; ++m) {
                    uint32_t sz = std::max(1u, baseSize >> m);
                    VkBufferImageCopy c{};
                    c.bufferOffset = byteOffset;
                    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, layer, 1};
                    c.imageExtent = {sz, sz, 1};
                    copies.push_back(c);
                    byteOffset += size_t(sz) * sz * 4;
                }
            }
            vk.vkCmdCopyBufferToImage(cmdBuf, staging.buffer, targets[t]->image,
                                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(copies.size()), copies.data());

            VkImageMemoryBarrier b2{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            b2.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            b2.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            b2.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b2.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b2.image = targets[t]->image;
            b2.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, layers};
            b2.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            b2.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vk.vkCmdPipelineBarrier(cmdBuf, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b2);
            targets[t]->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }

        vk.vkEndCommandBuffer(cmdBuf);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmdBuf;
        vk.vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        vk.vkQueueWaitIdle(queue);
        destroyBuffer(staging);
        return true;
    }

    bool uploadHdriTexture(const std::string& path) {
        HdriImage hdr;
        if (path.empty() || !hdr.loadRadianceHdr(path)) {
            hdr.createFallbackSky(256, 128);
        }
        vk.vkDeviceWaitIdle(device);
        destroyImage(imgHdri);

        if (!createImage2D(imgHdri, hdr.width, hdr.height, VK_FORMAT_R32G32B32A32_SFLOAT,
                           VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
            return false;
        }

        VkDeviceSize sz = VkDeviceSize(hdr.width) * hdr.height * 4 * sizeof(float);
        GpuBuffer staging;
        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        if (!createBuffer(staging, sz, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, hostProps, true)) return false;
        std::memcpy(staging.mapped, hdr.rgba.data(), size_t(sz));

        vk.vkResetCommandBuffer(cmdBuf, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk.vkBeginCommandBuffer(cmdBuf, &bi);

        transitionImage(cmdBuf, imgHdri.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        0, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {hdr.width, hdr.height, 1};
        vk.vkCmdCopyBufferToImage(cmdBuf, staging.buffer, imgHdri.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        transitionImage(cmdBuf, imgHdri.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        imgHdri.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        vk.vkEndCommandBuffer(cmdBuf);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmdBuf;
        vk.vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        vk.vkQueueWaitIdle(queue);

        destroyBuffer(staging);
        loadedHdriPath = path;

        if (descSets[0] != VK_NULL_HANDLE) {
            updateAllDescriptorSets();
        }
        return true;
    }

    void scanLutDirectory() {
        lutFiles = CubeLut3D::scanLutDirectory("engine/assets/luts");
    }

    bool loadLut3D(int index) {
        CubeLut3D lut;
        bool useLut = false;
        if (index > 0 && index <= int(lutFiles.size())) {
            if (lut.loadCubeFile(lutFiles[index - 1])) {
                useLut = true;
            }
        }
        if (!useLut) {
            lut.makeIdentity(2);
            activeLutSize = 0; // Disabled in shader
            colorGrading.selectedLutIndex = 0;
        } else {
            activeLutSize = lut.size;
            colorGrading.selectedLutIndex = index;
        }

        vk.vkDeviceWaitIdle(device);
        destroyImage(imgLut3D);

        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_3D;
        ci.format = VK_FORMAT_R8G8B8A8_UNORM;
        ci.extent = {lut.size, lut.size, lut.size};
        ci.mipLevels = 1;
        ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vk.vkCreateImage(device, &ci, nullptr, &imgLut3D.image) != VK_SUCCESS) return false;

        VkMemoryRequirements mr{};
        vk.vkGetImageMemoryRequirements(device, imgLut3D.image, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size;
        ai.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (vk.vkAllocateMemory(device, &ai, nullptr, &imgLut3D.memory) != VK_SUCCESS) return false;
        vk.vkBindImageMemory(device, imgLut3D.image, imgLut3D.memory, 0);

        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = imgLut3D.image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_3D;
        vi.format = VK_FORMAT_R8G8B8A8_UNORM;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vk.vkCreateImageView(device, &vi, nullptr, &imgLut3D.view) != VK_SUCCESS) return false;
        imgLut3D.format = VK_FORMAT_R8G8B8A8_UNORM;
        imgLut3D.width = lut.size;
        imgLut3D.height = lut.size;

        if (!lutSampler) {
            VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            sci.magFilter = VK_FILTER_LINEAR;
            sci.minFilter = VK_FILTER_LINEAR;
            sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
            sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            vk.vkCreateSampler(device, &sci, nullptr, &lutSampler);
        }

        GpuBuffer staging;
        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        createBuffer(staging, lut.rgba8.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, hostProps, true);
        std::memcpy(staging.mapped, lut.rgba8.data(), lut.rgba8.size());

        vk.vkResetCommandBuffer(cmdBuf, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk.vkBeginCommandBuffer(cmdBuf, &bi);

        transitionImage(cmdBuf, imgLut3D.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        0, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {lut.size, lut.size, lut.size};
        vk.vkCmdCopyBufferToImage(cmdBuf, staging.buffer, imgLut3D.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        transitionImage(cmdBuf, imgLut3D.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        imgLut3D.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        vk.vkEndCommandBuffer(cmdBuf);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmdBuf;
        vk.vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        vk.vkQueueWaitIdle(queue);
        destroyBuffer(staging);

        if (descSets[0] != VK_NULL_HANDLE) {
            updateAllDescriptorSets();
        }
        return true;
    }

    float getAdaptedExposure() const {
        if (!autoExpBuf.mapped) return 1.0f;
        const float* p = static_cast<const float*>(autoExpBuf.mapped);
        return p[0];
    }

    float getAvgLuminance() const {
        if (!autoExpBuf.mapped) return 0.18f;
        const float* p = static_cast<const float*>(autoExpBuf.mapped);
        return p[1];
    }

    bool loadSpvPipeline(const std::string& path, VkPipeline& outPipe) {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f.is_open()) {
            std::cerr << "[RaySeed] Missing SPIR-V shader: " << path << "\n";
            return false;
        }
        size_t sz = size_t(f.tellg());
        f.seekg(0);
        std::vector<uint32_t> code((sz + 3) / 4);
        f.read(reinterpret_cast<char*>(code.data()), std::streamsize(sz));

        VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        smi.codeSize = sz;
        smi.pCode = code.data();
        VkShaderModule mod = VK_NULL_HANDLE;
        if (vk.vkCreateShaderModule(device, &smi, nullptr, &mod) != VK_SUCCESS) return false;

        VkComputePipelineCreateInfo pci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pci.layout = pipeLayout;
        pci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pci.stage.module = mod;
        pci.stage.pName = "main";

        VkPipeline newPipe = VK_NULL_HANDLE;
        VkResult r = vk.vkCreateComputePipelines(device, pipelineCache, 1, &pci, nullptr, &newPipe);
        vk.vkDestroyShaderModule(device, mod, nullptr);
        if (r != VK_SUCCESS) return false;

        if (outPipe) vk.vkDestroyPipeline(device, outPipe, nullptr);
        outPipe = newPipe;
        return true;
    }

    bool reloadShaders() {
        vk.vkDeviceWaitIdle(device);
        std::string sdir = hwRtSupported ? (shaderDir + "/rt") : shaderDir;
        struct ShaderJob {
            std::string path;
            VkPipeline* target;
        };
        ShaderJob jobs[9] = {
            { sdir + "/gbuffer.comp.spv",           &pipeGBuffer },
            { sdir + "/raster_gbuf_resolve.comp.spv",&pipeRasterResolve },
            { sdir + "/pathtrace.comp.spv",         &pipePathTrace },
            { sdir + "/pt_denoise.comp.spv",        &pipePtDenoise },
            { sdir + "/nrd_composite.comp.spv",     &pipeNrdComposite },
            { sdir + "/taa.comp.spv",               &pipeTaa },
            { sdir + "/auto_exposure.comp.spv",     &pipeAutoExp },
            { sdir + "/postprocess.comp.spv",       &pipePost },
            { sdir + "/latewarp.comp.spv",          &pipeLatewarp }
        };

        // Read all 9 SPIR-V binaries in parallel
        std::array<std::future<std::vector<uint8_t>>, 9> futs;
        for (size_t i = 0; i < 9; ++i) {
            futs[i] = std::async(std::launch::async, readFileBytesAsync, jobs[i].path);
        }

        std::vector<VkShaderModule> mods;
        std::vector<VkComputePipelineCreateInfo> cpcis;
        std::vector<size_t> validIdx;
        mods.reserve(9);
        cpcis.reserve(9);
        validIdx.reserve(9);
        bool ok = true;

        for (size_t i = 0; i < 9; ++i) {
            std::vector<uint8_t> bytes = futs[i].get();
            if (bytes.empty() || (bytes.size() % 4) != 0) {
                std::cerr << "[RaySeed] Failed to open shader: " << jobs[i].path << "\n";
                ok = false;
                continue;
            }
            VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            smi.codeSize = bytes.size();
            smi.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
            VkShaderModule mod = VK_NULL_HANDLE;
            if (vk.vkCreateShaderModule(device, &smi, nullptr, &mod) != VK_SUCCESS) {
                ok = false;
                continue;
            }
            VkComputePipelineCreateInfo pci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            pci.layout = pipeLayout;
            pci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            pci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
            pci.stage.module = mod;
            pci.stage.pName = "main";
            mods.push_back(mod);
            cpcis.push_back(pci);
            validIdx.push_back(i);
        }

        // Compile all compute pipelines in a single batched Vulkan call (driver parallelizes + uses pipelineCache)
        if (!cpcis.empty()) {
            std::vector<VkPipeline> newPipes(cpcis.size(), VK_NULL_HANDLE);
            VkResult r = vk.vkCreateComputePipelines(device, pipelineCache, uint32_t(cpcis.size()), cpcis.data(), nullptr, newPipes.data());
            for (VkShaderModule m : mods) vk.vkDestroyShaderModule(device, m, nullptr);
            if (r == VK_SUCCESS) {
                for (size_t k = 0; k < validIdx.size(); ++k) {
                    VkPipeline* dst = jobs[validIdx[k]].target;
                    if (*dst) vk.vkDestroyPipeline(device, *dst, nullptr);
                    *dst = newPipes[k];
                }
            } else {
                ok = false;
                for (VkPipeline p : newPipes) {
                    if (p) vk.vkDestroyPipeline(device, p, nullptr);
                }
            }
        }
        createRasterGraphicsPipeline(sdir + "/raster_gbuffer.vert.spv", sdir + "/raster_gbuffer.frag.spv");
        return ok;
    }

    UpscalerMode effectiveUpscalerMode() const {
        if (effectiveReconstructMode() == ReconstructMode::DlssRR) {
            return UpscalerMode::Off;
        }
        switch (upscalerMode) {
            case UpscalerMode::Off:
                return UpscalerMode::Off;
            case UpscalerMode::Taa:
                return UpscalerMode::Taa;
            case UpscalerMode::DlssSR:
                return sl.isDlssSRActive() ? UpscalerMode::DlssSR : UpscalerMode::Taa;
            case UpscalerMode::Fsr:
                return upscaler.isFsrAvailable() ? UpscalerMode::Fsr : UpscalerMode::Taa;
            case UpscalerMode::XeSS:
                return upscaler.isXessAvailable() ? UpscalerMode::XeSS : UpscalerMode::Taa;
        }
        return UpscalerMode::Taa;
    }

    std::string upscalerFallbackReason() const {
        if (effectiveReconstructMode() == ReconstructMode::DlssRR) {
            return "handled_by_dlss_rr";
        }
        if (upscalerMode == UpscalerMode::DlssSR && !sl.isDlssSRActive()) {
            return headlessMode ? "headless" : (sl.initialized ? "dlss_sr_unavailable" : "missing_dll");
        }
        if (upscalerMode == UpscalerMode::Fsr && !upscaler.isFsrAvailable()) {
            return upscaler.fsrFallbackReason;
        }
        if (upscalerMode == UpscalerMode::XeSS && !upscaler.isXessAvailable()) {
            return upscaler.xessFallbackReason;
        }
        return "";
    }

    FrameGenMode effectiveFrameGenMode() const {
        if (headlessMode) return FrameGenMode::Off;
        switch (frameGenMode) {
            case FrameGenMode::Off:    return FrameGenMode::Off;
            case FrameGenMode::DlssG:  return sl.isDlssGActive() ? FrameGenMode::DlssG : FrameGenMode::Off;
            case FrameGenMode::FsrFg:  return fg.isFsrFgAvailable() ? FrameGenMode::FsrFg : FrameGenMode::Off;
            case FrameGenMode::XeSSFg: return fg.isXessFgAvailable() ? FrameGenMode::XeSSFg : FrameGenMode::Off;
        }
        return FrameGenMode::Off;
    }

    int effectiveFrameGenMult() const {
        FrameGenMode eff = effectiveFrameGenMode();
        if (eff == FrameGenMode::Off) return 1;
        if (eff == FrameGenMode::DlssG) return std::max(2, sl.dlssGActiveMult);
        return 2;
    }

    uint32_t consumePresentedFramesForTick() {
        FrameGenMode eff = effectiveFrameGenMode();
        if (eff == FrameGenMode::DlssG) {
            return sl.pollDlssGPresentedFrames();
        }
        return uint32_t(std::max(1, effectiveFrameGenMult()));
    }

    std::string frameGenFallbackReason() const {
        if (frameGenMode == FrameGenMode::Off) return "";
        if (headlessMode) return "headless";
        if (frameGenMode == FrameGenMode::DlssG && !sl.isDlssGActive()) {
            return sl.dlssGFallbackReason.empty() ? "dlss_g_unavailable" : sl.dlssGFallbackReason;
        }
        if (frameGenMode == FrameGenMode::FsrFg && !fg.isFsrFgAvailable()) {
            return fg.fsrFgFallbackReason;
        }
        if (frameGenMode == FrameGenMode::XeSSFg && !fg.isXessFgAvailable()) {
            return fg.xessFgFallbackReason;
        }
        return "";
    }

    std::string effectiveLatencyModeName() const {
        std::string reason;
        return latency.resolveEffectiveName(latencyMode, reason);
    }

    std::string latencyFallbackReason() const {
        std::string reason;
        latency.resolveEffectiveName(latencyMode, reason);
        return reason;
    }

    void setUpscalerMode(UpscalerMode mode) {
        if (upscalerMode == mode) return;
        upscalerMode = mode;
        upscaler.activeMode = mode;
        dlssResetPending = true;
        taaResetPending = true;
        nrdResetPending = true;
        syncRenderResolution();
        frameIndex = 0;
    }

    void setUpscalerPreset(UpscalerPreset preset) {
        if (upscalerPreset == preset) return;
        upscalerPreset = preset;
        upscaler.preset = preset;
        dlssResetPending = true;
        taaResetPending = true;
        nrdResetPending = true;
        syncRenderResolution();
        frameIndex = 0;
    }

    void setFrameGenMode(FrameGenMode mode) {
        FrameGenMode prev = frameGenMode;
        frameGenMode = mode;
#ifdef _WIN32
        bool willRecreateSwapchain = false;
        // Switching to/from AMD FSR FG requires recreating the swapchain with/without FFX replacement swapchain.
        // Switching to DLSS-G on a non-IMMEDIATE swapchain also recreates swapchain to disable VSync (SyncInterval=1 is unsupported by DLSS-G Vulkan).
        if (!headlessMode) {
            if (fg.isFsrFgDllReady() && ((prev == FrameGenMode::FsrFg) != (frameGenMode == FrameGenMode::FsrFg))) {
                willRecreateSwapchain = true;
            } else if (frameGenMode == FrameGenMode::DlssG && sl.dlssGSupported &&
                       swapPresentMode != VK_PRESENT_MODE_IMMEDIATE_KHR) {
                willRecreateSwapchain = true;
            }
        }
        if (willRecreateSwapchain) {
            swapchainNeedsRecreate = true;
            // Defer sl.configureDlssG() until resizeDisplay() recreates the swapchain so slDLSSGSetOptions()
            // is called once with the final swapchain image count and render resolution (avoids duplicate-frame warning & 0xbad00001).
            if (frameGenMode != FrameGenMode::DlssG) {
                sl.configureDlssG(false, frameGenMult, headlessMode,
                                  uint32_t(swapImages.size()), swapFormat, gDepth.format, gMotionVec.format, imgFinal.format);
            }
        } else {
            sl.configureDlssG(frameGenMode == FrameGenMode::DlssG, frameGenMult, headlessMode,
                              uint32_t(swapImages.size()), swapFormat, gDepth.format, gMotionVec.format, imgFinal.format);
        }
#else
        (void)prev;
        sl.configureDlssG(frameGenMode == FrameGenMode::DlssG, frameGenMult, headlessMode);
#endif
    }

    void setFrameGenMult(int mult) {
        frameGenMult = sanitizeFrameGenMult(mult);
        if (frameGenMode == FrameGenMode::DlssG) {
#ifdef _WIN32
            sl.configureDlssG(true, frameGenMult, headlessMode,
                              uint32_t(swapImages.size()), swapFormat, gDepth.format, gMotionVec.format, imgFinal.format);
#else
            sl.configureDlssG(true, frameGenMult, headlessMode);
#endif
        }
    }

    void setLatencyMode(LatencyMode mode) {
        latencyMode = mode;
        if (mode == LatencyMode::Reflex || mode == LatencyMode::Reflex2Latewarp) sl.reflexMode = ReflexMode::OnBoost;
        else sl.reflexMode = ReflexMode::Off;
        sl.applyReflexOptions();
    }

    void syncRenderResolution(bool clearEvalFailure = true) {
        uint32_t targetW = displayW;
        uint32_t targetH = displayH;
        if (reconstructMode == ReconstructMode::DlssRR && sl.dlssRRSupported) {
            sl.updateDlssResolution(reconstructMode, clearEvalFailure);
            targetW = sl.renderW;
            targetH = sl.renderH;
        } else if (upscalerMode == UpscalerMode::DlssSR && sl.dlssSRSupported) {
            sl.updateDlssSRResolution(upscalerPreset, clearEvalFailure);
            targetW = sl.renderW;
            targetH = sl.renderH;
        } else if ((upscalerMode == UpscalerMode::Fsr && upscaler.isFsrAvailable()) ||
                   (upscalerMode == UpscalerMode::XeSS && upscaler.isXessAvailable())) {
            upscaler.computeRenderResolution(upscalerMode, upscalerPreset, displayW, displayH, targetW, targetH);
            sl.renderW = targetW;
            sl.renderH = targetH;
        } else {
            sl.renderW = displayW;
            sl.renderH = displayH;
        }
        dlssResetPending = true;
        nrdResetPending = true;
        taaResetPending = true;
        if (targetW != renderW || targetH != renderH) {
            vk.vkDeviceWaitIdle(device);
            destroyRenderResTargets();
            renderW = targetW;
            renderH = targetH;
            createRenderResTargets();
            if (nrd.isAvailable()) nrd.resize(renderW, renderH);
#ifdef _WIN32
        if (frameGenMode == FrameGenMode::DlssG) {
            sl.configureDlssG(true, frameGenMult, headlessMode,
                              uint32_t(swapImages.size()), swapFormat, gDepth.format, gMotionVec.format, imgFinal.format);
        }
#endif
            updateAllDescriptorSets();
            frameIndex = 0;
        }
    }

    void setDlssMode(DlssMode mode) {
        if (sl.dlssMode == mode) return;
        sl.dlssMode = mode;
        dlssResetPending = true;
        nrdResetPending = true;
        syncRenderResolution();
    }

    bool isNrdSupported() const {
        return nrd.isAvailable() || (nrdDeferred && NrdBridge::isCompiled());
    }

    bool ensureNrdReady() {
        if (nrd.isAvailable()) return true;
        if (!nrdDeferred || !NrdBridge::isCompiled() || !device) return false;
        nrdDeferred = false;
        vk.vkDeviceWaitIdle(device);
        bool ok = nrd.init(&vk, physDevice, device, renderW, renderH, pipelineCache);
        if (!ok) {
            std::cerr << "[RaySeed NRD] Deferred init failed — falling back to SVGF.\n";
        }
        return ok;
    }

    void setReconstructMode(ReconstructMode mode) {
        if (reconstructMode == mode) return;
        reconstructMode = mode;
        if (mode == ReconstructMode::NrdRelax) nrd.settings.useRelax = true;
        else if (mode == ReconstructMode::NrdReblur) nrd.settings.useRelax = false;
        dlssResetPending = true;
        nrdResetPending = true;
        syncRenderResolution();
        if (reconstructMode == ReconstructMode::NrdReblur || reconstructMode == ReconstructMode::NrdRelax) {
            ensureNrdReady();
        }
        frameIndex = 0;
        const char* fb = "";
        if (reconstructMode == ReconstructMode::DlssRR && !sl.dlssRRSupported) fb = " (fallback -> SVGF)";
        else if ((reconstructMode == ReconstructMode::NrdReblur || reconstructMode == ReconstructMode::NrdRelax) && !nrd.isAvailable()) fb = " (NRD not built -> fallback SVGF)";
        std::cout << "[RaySeed] Reconstruct switched to: " << reconstructModeName(reconstructMode) << fb << "\n";
    }

    ReconstructMode effectiveReconstructMode() const {
        if (reconstructMode == ReconstructMode::DlssRR && !sl.isDlssRRActive()) {
            return ReconstructMode::Svgf;
        }
        if ((reconstructMode == ReconstructMode::NrdReblur || reconstructMode == ReconstructMode::NrdRelax) && !isNrdSupported()) {
            return ReconstructMode::Svgf;
        }
        return reconstructMode;
    }

    const char* reconstructFallbackReason() const {
        if (reconstructMode == ReconstructMode::DlssRR && !sl.isDlssRRActive()) {
            return "dlss_rr_unavailable";
        }
        if ((reconstructMode == ReconstructMode::NrdReblur || reconstructMode == ReconstructMode::NrdRelax) && !isNrdSupported()) {
            return "nrd_unavailable";
        }
        return "";
    }

    void setRrPreset(RrPreset preset) {
        if (rrPreset == preset) return;
        rrPreset = preset;
        sl.rrPreset = preset;
        syncRenderResolution();
        frameIndex = 0;
    }

    void setPtSpp(int spp) {
        ptSpp = std::clamp(spp, 1, 8);
        frameIndex = 0;
    }

    void setPtBounces(int b) {
        ptBounces = std::clamp(b, 1, 4);
        frameIndex = 0;
    }

    void setReflexMode(ReflexMode mode) {
        sl.reflexMode = mode;
        sl.applyReflexOptions();
    }

    bool init(uint32_t w, uint32_t h, const std::string& shadersPath
#ifdef _WIN32
              , HINSTANCE hInst = nullptr, HWND hwnd = nullptr
#endif
              , const RendererInitOptions& opts = {}
    ) {
        displayW = renderW = w;
        displayH = renderH = h;
        shaderDir = shadersPath;
        headlessMode = opts.headless;
#ifdef _WIN32
        nativeHwnd = hwnd;
#endif
        validationEnabled = false;

        // 0. Kick off background disk I/O (PBR texture pack + Vulkan pipeline cache) in parallel with Streamline & Vulkan init
        auto pbrPackFut   = std::async(std::launch::async, readFileBytesAsync, std::string("engine/assets/pbr/pbr_pack.bin"));
        auto pipeCacheFut = std::async(std::launch::async, readFileBytesAsync, std::string("engine/build/pipeline_cache.bin"));

        // 1. Initialize NVIDIA Streamline STRICTLY BEFORE vkCreateInstance!
        if (!headlessMode) {
            sl.initPreVulkan(opts.enableMfgUnlocker);
        }
        if (!vk.loadLibrary(headlessMode ? nullptr : sl.getInterposedVkProcAddr(),
                            headlessMode ? nullptr : sl.getInterposerModule())) {
            // Fallback to direct Vulkan loader if interposer failed
            if (!vk.loadLibrary(nullptr, nullptr)) return false;
        }

        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "RaySeed Engine";
        app.applicationVersion = VK_MAKE_VERSION(4, 3, 0);
        app.pEngineName = "Aether";
        app.engineVersion = VK_MAKE_VERSION(4, 3, 0);
        app.apiVersion = VK_API_VERSION_1_2;

        std::vector<const char*> instExts;
#ifdef _WIN32
        if (!headlessMode && hwnd) {
            instExts.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
            instExts.push_back(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
        }
#endif
        std::vector<const char*> instLayers;
        if (opts.enableValidation && vk.vkEnumerateInstanceLayerProperties) {
            uint32_t lCount = 0;
            vk.vkEnumerateInstanceLayerProperties(&lCount, nullptr);
            std::vector<VkLayerProperties> availLayers(lCount);
            if (lCount > 0) vk.vkEnumerateInstanceLayerProperties(&lCount, availLayers.data());
            bool foundVal = false;
            for (const auto& lp : availLayers) {
                if (std::strcmp(lp.layerName, "VK_LAYER_KHRONOS_validation") == 0) {
                    foundVal = true;
                    break;
                }
            }
            if (foundVal) {
                instLayers.push_back("VK_LAYER_KHRONOS_validation");
                validationEnabled = true;
                std::cout << "[RaySeed] Enabled VK_LAYER_KHRONOS_validation\n";
            } else {
                std::cout << "[RaySeed] VK_LAYER_KHRONOS_validation not installed — continuing without validation layer.\n";
            }
        }

        VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ici.pApplicationInfo = &app;
        ici.enabledExtensionCount = uint32_t(instExts.size());
        ici.ppEnabledExtensionNames = instExts.data();
        ici.enabledLayerCount = uint32_t(instLayers.size());
        ici.ppEnabledLayerNames = instLayers.empty() ? nullptr : instLayers.data();
        if (vk.vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS) {
            std::cerr << "[RaySeed] vkCreateInstance failed\n";
            return false;
        }
        vk.loadInstance(instance);

#ifdef _WIN32
        if (!headlessMode && hwnd) {
            VkWin32SurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
            sci.hinstance = hInst;
            sci.hwnd = hwnd;
            if (vk.vkCreateWin32SurfaceKHR(instance, &sci, nullptr, &surface) != VK_SUCCESS) return false;
        }
#endif

        uint32_t devCount = 0;
        vk.vkEnumeratePhysicalDevices(instance, &devCount, nullptr);
        if (devCount == 0) return false;
        std::vector<VkPhysicalDevice> devs(devCount);
        vk.vkEnumeratePhysicalDevices(instance, &devCount, devs.data());

        int bestScore = -1;
        for (auto d : devs) {
            VkPhysicalDeviceProperties props{};
            vk.vkGetPhysicalDeviceProperties(d, &props);
            int score = 10;
            if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score = 1000;
            else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score = 500;
            if (score > bestScore) {
                bestScore = score;
                physDevice = d;
                gpuName = props.deviceName;
            }
        }
        std::cout << "[RaySeed] Selected Vulkan GPU: " << gpuName << "\n";

        uint32_t qfCount = 0;
        vk.vkGetPhysicalDeviceQueueFamilyProperties(physDevice, &qfCount, nullptr);
        std::vector<VkQueueFamilyProperties> qfs(qfCount);
        vk.vkGetPhysicalDeviceQueueFamilyProperties(physDevice, &qfCount, qfs.data());
        bool foundQ = false;
        for (uint32_t i = 0; i < qfCount; ++i) {
            bool ok = (qfs[i].queueFlags & (VK_QUEUE_COMPUTE_BIT | VK_QUEUE_GRAPHICS_BIT)) ==
                      (VK_QUEUE_COMPUTE_BIT | VK_QUEUE_GRAPHICS_BIT);
#ifdef _WIN32
            if (ok && surface) {
                VkBool32 sup = VK_FALSE;
                vk.vkGetPhysicalDeviceSurfaceSupportKHR(physDevice, i, surface, &sup);
                ok = (sup == VK_TRUE);
            }
#endif
            if (ok) { queueFamily = i; foundQ = true; break; }
        }
        if (!foundQ) return false;
        uint32_t queueTimestampValidBits = qfs[queueFamily].timestampValidBits;

        float prio = 1.0f;
        VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qci.queueFamilyIndex = queueFamily;
        qci.queueCount = 1;
        qci.pQueuePriorities = &prio;

        std::vector<const char*> devExts;
#ifdef _WIN32
        if (surface) devExts.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
#endif
        // Probe physical device for Hardware RT-Core extensions (VK_KHR_ray_query + VK_KHR_acceleration_structure)
        hwRtSupported = false;
        if (vk.vkEnumerateDeviceExtensionProperties) {
            uint32_t extCount = 0;
            vk.vkEnumerateDeviceExtensionProperties(physDevice, nullptr, &extCount, nullptr);
            std::vector<VkExtensionProperties> availExts(extCount);
            vk.vkEnumerateDeviceExtensionProperties(physDevice, nullptr, &extCount, availExts.data());
            auto hasExt = [&](const char* name) {
                for (const auto& e : availExts) {
                    if (std::strcmp(e.extensionName, name) == 0) return true;
                }
                return false;
            };
            if (!opts.forceSwBvh &&
                hasExt(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) &&
                hasExt(VK_KHR_RAY_QUERY_EXTENSION_NAME) &&
                hasExt(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME)) {
                hwRtSupported = true;
                devExts.push_back(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);
                devExts.push_back(VK_KHR_RAY_QUERY_EXTENSION_NAME);
                devExts.push_back(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
            }
            // Required by NVIDIA NGX / DLSS Ray Reconstruction (nvngx_dlssd.dll -> vkCreateCuModuleNVX)
            const char* ngxExts[3] = {
                "VK_NVX_binary_import",
                "VK_NVX_image_view_handle",
                "VK_KHR_push_descriptor"
            };
            std::string enabledNgx;
            for (const char* ne : ngxExts) {
                if (hasExt(ne)) {
                    devExts.push_back(ne);
                    if (!enabledNgx.empty()) enabledNgx += ", ";
                    enabledNgx += ne;
                }
            }
            if (!enabledNgx.empty()) {
                std::cout << "[RaySeed] Enabled NGX/DLSS-RR Vulkan extensions: " << enabledNgx << "\n";
            }
            if (hasExt(RS_VK_AMD_ANTI_LAG_EXTENSION_NAME)) {
                devExts.push_back(RS_VK_AMD_ANTI_LAG_EXTENSION_NAME);
                extAntiLag2Enabled = true;
            }
            if (hasExt(RS_VK_NV_LOW_LATENCY_2_EXTENSION_NAME)) {
                devExts.push_back(RS_VK_NV_LOW_LATENCY_2_EXTENSION_NAME);
                extNvLowLatency2Enabled = true;
            }
        }

        // Query physical device features via vkGetPhysicalDeviceFeatures2 (shaderStorageImageExtendedFormats + HW RT)
        VkPhysicalDeviceFeatures2 supportedFeats2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        VkPhysicalDeviceBufferDeviceAddressFeatures supportedBda{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
        VkPhysicalDeviceAccelerationStructureFeaturesKHR supportedAs{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
        VkPhysicalDeviceRayQueryFeaturesKHR supportedRq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
        if (hwRtSupported) {
            supportedFeats2.pNext = &supportedRq;
            supportedRq.pNext = &supportedAs;
            supportedAs.pNext = &supportedBda;
        }
        if (vk.vkGetPhysicalDeviceFeatures2) {
            vk.vkGetPhysicalDeviceFeatures2(physDevice, &supportedFeats2);
        } else if (vk.vkGetPhysicalDeviceFeatures) {
            vk.vkGetPhysicalDeviceFeatures(physDevice, &supportedFeats2.features);
        }
        if (!supportedFeats2.features.shaderStorageImageExtendedFormats) {
            std::cerr << "[RaySeed] Required Vulkan feature shaderStorageImageExtendedFormats is not supported by GPU.\n";
            return false;
        }
        if (hwRtSupported && (!supportedBda.bufferDeviceAddress || !supportedAs.accelerationStructure || !supportedRq.rayQuery)) {
            std::cerr << "[RaySeed] GPU exposes RT extensions but lacks required RT features (BDA/AS/RayQuery) — falling back to SW Linear BVH.\n";
            hwRtSupported = false;
            devExts.erase(std::remove_if(devExts.begin(), devExts.end(), [](const char* e) {
                return std::strcmp(e, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) == 0 ||
                       std::strcmp(e, VK_KHR_RAY_QUERY_EXTENSION_NAME) == 0 ||
                       std::strcmp(e, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME) == 0;
            }), devExts.end());
        }

        VkPhysicalDeviceFeatures enabledFeatures{};
        enabledFeatures.shaderStorageImageExtendedFormats = VK_TRUE;
        if (supportedFeats2.features.shaderStorageImageWriteWithoutFormat)
            enabledFeatures.shaderStorageImageWriteWithoutFormat = VK_TRUE;
        if (supportedFeats2.features.shaderStorageImageReadWithoutFormat)
            enabledFeatures.shaderStorageImageReadWithoutFormat = VK_TRUE;

        VkPhysicalDeviceBufferDeviceAddressFeatures bdaFeat{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
        bdaFeat.bufferDeviceAddress = VK_TRUE;
        VkPhysicalDeviceAccelerationStructureFeaturesKHR asFeat{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
        asFeat.accelerationStructure = VK_TRUE;
        asFeat.pNext = &bdaFeat;
        VkPhysicalDeviceRayQueryFeaturesKHR rqFeat{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
        rqFeat.rayQuery = VK_TRUE;
        rqFeat.pNext = &asFeat;

        VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        dci.enabledExtensionCount = uint32_t(devExts.size());
        dci.ppEnabledExtensionNames = devExts.data();
        dci.pEnabledFeatures = &enabledFeatures;
        if (hwRtSupported) dci.pNext = &rqFeat;
        if (vk.vkCreateDevice(physDevice, &dci, nullptr, &device) != VK_SUCCESS) {
            if (hwRtSupported) {
                std::cerr << "[RaySeed] HW RT device creation failed — retrying with SW Linear BVH fallback.\n";
                hwRtSupported = false;
                devExts.erase(std::remove_if(devExts.begin(), devExts.end(), [](const char* e) {
                    return std::strcmp(e, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) == 0 ||
                           std::strcmp(e, VK_KHR_RAY_QUERY_EXTENSION_NAME) == 0 ||
                           std::strcmp(e, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME) == 0;
                }), devExts.end());
                dci.enabledExtensionCount = uint32_t(devExts.size());
                dci.ppEnabledExtensionNames = devExts.data();
                dci.pNext = nullptr;
                if (vk.vkCreateDevice(physDevice, &dci, nullptr, &device) != VK_SUCCESS) return false;
            } else {
                return false;
            }
        }
        std::cout << "[RaySeed] Ray Tracing Backend: "
                  << (hwRtSupported ? "HARDWARE RT-CORES (VK_KHR_ray_query + BLAS/TLAS)" : "SOFTWARE LINEAR BVH (fallback)")
                  << "\n";
        vk.loadDevice(device);
        vk.vkGetDeviceQueue(device, queueFamily, 0, &queue);

        // Load persistent VkPipelineCache early so NRD, XeSS, and RaySeed compute pipelines all share it
        if (vk.vkCreatePipelineCache) {
            std::vector<uint8_t> cacheBytes = pipeCacheFut.get();
            VkPipelineCacheCreateInfo pcci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
            pcci.initialDataSize = cacheBytes.size();
            pcci.pInitialData = cacheBytes.empty() ? nullptr : cacheBytes.data();
            vk.vkCreatePipelineCache(device, &pcci, nullptr, &pipelineCache);
        }

        // 2. Hand Vulkan device to Streamline, cross-vendor Upscaler/FG/Latency bridges, and (lazily) NRD
        if (!headlessMode) {
            sl.initPostVulkan(instance, physDevice, device, queueFamily, displayW, displayH, vk.usingStreamlineInterposer);
        } else {
            sl.displayW = displayW;
            sl.displayH = displayH;
            sl.renderW = displayW;
            sl.renderH = displayH;
        }
        upscaler.init(instance, physDevice, device, vk.vkGetDeviceProcAddr, pipelineCache);
        fg.init(instance, physDevice, device, vk.vkGetDeviceProcAddr, queue, queueFamily, headlessMode);
        latency.init(device, vk.vkGetDeviceProcAddr, sl, extAntiLag2Enabled, extNvLowLatency2Enabled, headlessMode);

        // Auto-select denoiser: DLSS-RR (Windows RTX) -> NRD REBLUR (if compiled) -> SVGF
        // Defer NRD pipeline creation when DLSS-RR is active so startup stays instant on RTX GPUs!
        nrdDeferred = false;
        if (sl.dlssRRSupported) {
            reconstructMode = ReconstructMode::DlssRR;
            upscalerMode = UpscalerMode::Off;
            nrdDeferred = NrdBridge::isCompiled();
        } else if (NrdBridge::isCompiled()) {
            reconstructMode = ReconstructMode::NrdReblur;
            upscalerMode = UpscalerMode::Taa;
        } else {
            reconstructMode = ReconstructMode::Svgf;
            upscalerMode = UpscalerMode::Taa;
        }
        upscaler.activeMode = upscalerMode;
        if (!headlessMode && sl.reflexSupported) {
            latencyMode = LatencyMode::Reflex;
        } else {
            latencyMode = LatencyMode::Off;
        }
        sl.updateDlssResolution(reconstructMode);
        renderW = sl.renderW;
        renderH = sl.renderH;
        if (!nrdDeferred && NrdBridge::isCompiled()) {
            nrd.init(&vk, physDevice, device, renderW, renderH, pipelineCache);
            if (!nrd.isAvailable() && reconstructMode == ReconstructMode::NrdReblur) {
                reconstructMode = ReconstructMode::Svgf;
            }
        }
        std::cout << "[RaySeed] Pure Path Tracing v4.3 | Reconstruct: " << reconstructModeName(reconstructMode)
                  << " | NRD: " << (nrd.isAvailable() ? "READY" : (nrdDeferred ? "READY (lazy)" : "OFF"))
                  << " | SPP: " << ptSpp << " | Bounces: " << ptBounces << "\n";

        VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        cpci.queueFamilyIndex = queueFamily;
        vk.vkCreateCommandPool(device, &cpci, nullptr, &cmdPool);

        VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cbai.commandPool = cmdPool;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = 1;
        vk.vkAllocateCommandBuffers(device, &cbai, &cmdBuf);

        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vk.vkCreateFence(device, &fci, nullptr, &renderFence);

        // GPU Timestamp QueryPool (6 timestamps: start, post-GBuffer, post-PathTrace, post-Reconstruct, post-AutoExp, post-Post)
        {
            VkPhysicalDeviceProperties props{};
            vk.vkGetPhysicalDeviceProperties(physDevice, &props);
            timestampPeriodNs = props.limits.timestampPeriod;
            if (timestampPeriodNs > 0.0f && queueTimestampValidBits > 0 && vk.vkCreateQueryPool) {
                VkQueryPoolCreateInfo qpci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
                qpci.queryType = VK_QUERY_TYPE_TIMESTAMP;
                qpci.queryCount = 6;
                vk.vkCreateQueryPool(device, &qpci, nullptr, &tsQueryPool);
            }
        }

#ifdef _WIN32
        if (surface) {
            VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            vk.vkCreateSemaphore(device, &sci, nullptr, &semImageAvail);
            if (!createSwapchain()) return false;
        }
#endif

        VkSamplerCreateInfo sampInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampInfo.magFilter = VK_FILTER_LINEAR;
        sampInfo.minFilter = VK_FILTER_LINEAR;
        sampInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sampInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        vk.vkCreateSampler(device, &sampInfo, nullptr, &hdriSampler);

        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        createBuffer(uboBuf, sizeof(SceneUBO), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, hostProps);
        createBuffer(objBuf, sizeof(GpuObject) * MAX_OBJECTS, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        createBuffer(matBuf, sizeof(GpuMaterial) * MAX_MATERIALS, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        createBuffer(lightBuf, sizeof(GpuLight) * MAX_LIGHTS, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        createBuffer(bvhBuf, sizeof(GpuBvhNode) * MAX_BVH_NODES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        std::memset(bvhBuf.mapped, 0, sizeof(GpuBvhNode) * MAX_BVH_NODES);
        createBuffer(autoExpBuf, 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        {
            float initAE[4] = {1.0f, 0.18f, 0.0f, 0.0f};
            std::memcpy(autoExpBuf.mapped, initAE, sizeof(initAE));
        }
        createBuffer(objMotionBuf, sizeof(Mat4) * MAX_OBJECTS, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        {
            Mat4 ident{};
            auto* dst = static_cast<Mat4*>(objMotionBuf.mapped);
            for (size_t i = 0; i < MAX_OBJECTS; ++i) dst[i] = ident;
        }
        createBuffer(swMeshVertBuf,   sizeof(Vec4) * 4,     VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        createBuffer(swMeshNormalBuf, sizeof(Vec4) * 4,     VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        createBuffer(swMeshUvBuf,     sizeof(Vec4) * 4,     VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        createBuffer(swMeshIndexBuf,  sizeof(uint32_t) * 6, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        std::memset(swMeshVertBuf.mapped,   0, sizeof(Vec4) * 4);
        std::memset(swMeshNormalBuf.mapped, 0, sizeof(Vec4) * 4);
        std::memset(swMeshUvBuf.mapped,     0, sizeof(Vec4) * 4);
        std::memset(swMeshIndexBuf.mapped,  0, sizeof(uint32_t) * 6);

        createDisplayResTargets();
        createRenderResTargets();
        uploadHdriTexture("");
        {
            std::vector<uint8_t> preloadedPbr = pbrPackFut.get();
            loadPbrPack("engine/assets/pbr/pbr_pack.bin", preloadedPbr.empty() ? nullptr : &preloadedPbr);
            createBindlessFallback();
        }
        scanLutDirectory();
        loadLut3D(0);
        if (hwRtSupported) {
            if (!rtAccel.init(&vk, physDevice, device, queue, cmdPool, uint32_t(MAX_OBJECTS + 16))) {
                std::cerr << "[RaySeed RT] BLAS/TLAS init failed — falling back to Software Linear BVH.\n";
                hwRtSupported = false;
            }
        }
        createDescriptorsAndPipelines();
#if defined(_WIN32) && defined(AETHER_ENABLE_IMGUI)
        if (!headlessMode && hwnd && swapchain) {
            initImGui(hwnd);
        }
#endif
        return reloadShaders();
    }

#ifdef _WIN32
    bool createSwapchain() {
        VkSurfaceCapabilitiesKHR caps{};
        vk.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physDevice, surface, &caps);
        uint32_t fmtCount = 0;
        vk.vkGetPhysicalDeviceSurfaceFormatsKHR(physDevice, surface, &fmtCount, nullptr);
        std::vector<VkSurfaceFormatKHR> fmts(fmtCount);
        vk.vkGetPhysicalDeviceSurfaceFormatsKHR(physDevice, surface, &fmtCount, fmts.data());
        VkSurfaceFormatKHR chosen = fmts[0];
        for (auto& f : fmts) {
            if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) { chosen = f; break; }
        }
        swapFormat = chosen.format;
        swapExtent = (caps.currentExtent.width != 0xFFFFFFFF) ? caps.currentExtent : VkExtent2D{displayW, displayH};
        if (swapExtent.width == 0 || swapExtent.height == 0) swapExtent = {displayW, displayH};

        uint32_t pmCount = 0;
        vk.vkGetPhysicalDeviceSurfacePresentModesKHR(physDevice, surface, &pmCount, nullptr);
        std::vector<VkPresentModeKHR> pms(pmCount);
        vk.vkGetPhysicalDeviceSurfacePresentModesKHR(physDevice, surface, &pmCount, pms.data());
        bool fgWantsNoVsync = (frameGenMode == FrameGenMode::DlssG || frameGenMode == FrameGenMode::FsrFg);
        VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
        if (fgWantsNoVsync) {
            // DLSS-G on Vulkan does not support VSync (SyncInterval=1); prefer IMMEDIATE, fallback MAILBOX
            for (auto pm : pms) {
                if (pm == VK_PRESENT_MODE_IMMEDIATE_KHR) { presentMode = pm; break; }
                if (pm == VK_PRESENT_MODE_MAILBOX_KHR) presentMode = pm;
            }
        } else {
            for (auto pm : pms) {
                if (pm == VK_PRESENT_MODE_MAILBOX_KHR) { presentMode = pm; break; }
                if (pm == VK_PRESENT_MODE_IMMEDIATE_KHR) presentMode = pm;
            }
        }
        swapPresentMode = presentMode;

        uint32_t imgCount = caps.minImageCount + 1;
        if (caps.maxImageCount > 0 && imgCount > caps.maxImageCount) imgCount = caps.maxImageCount;

        VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        sci.surface = surface;
        sci.minImageCount = imgCount;
        sci.imageFormat = chosen.format;
        sci.imageColorSpace = chosen.colorSpace;
        sci.imageExtent = swapExtent;
        sci.imageArrayLayers = 1;
        sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        sci.preTransform = caps.currentTransform;
        sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        sci.presentMode = presentMode;
        sci.clipped = VK_TRUE;
        bool useFsrSwapchain = (!headlessMode && frameGenMode == FrameGenMode::FsrFg && fg.isFsrFgDllReady());
        if (useFsrSwapchain) {
            useFsrSwapchain = fg.createFsrSwapchain(sci, renderW, renderH, imgFinal.format, swapchain);
        }
        if (!useFsrSwapchain) {
            if (vk.vkCreateSwapchainKHR(device, &sci, nullptr, &swapchain) != VK_SUCCESS) return false;
        }

        uint32_t scCount = 0;
        if (fg.isFsrSwapchainActive()) {
            fg.vkGetSwapchainImages(&scCount, nullptr);
            swapImages.resize(scCount);
            fg.vkGetSwapchainImages(&scCount, swapImages.data());
        } else {
            vk.vkGetSwapchainImagesKHR(device, swapchain, &scCount, nullptr);
            swapImages.resize(scCount);
            vk.vkGetSwapchainImagesKHR(device, swapchain, &scCount, swapImages.data());
        }
        if (!imguiRenderPass) {
            createImGuiRenderPass();
        }
        createSwapchainViewsAndFramebuffers();
        return true;
    }

    void createImGuiRenderPass() {
        VkAttachmentDescription colorAtt{};
        colorAtt.format = swapFormat;
        colorAtt.samples = VK_SAMPLE_COUNT_1_BIT;
        colorAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; // Preserves postprocess.comp output!
        colorAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        colorAtt.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        colorAtt.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        colorAtt.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colorAtt.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

        VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &colorRef;

        VkSubpassDependency dep{};
        dep.srcSubpass = VK_SUBPASS_EXTERNAL;
        dep.dstSubpass = 0;
        dep.srcStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rpci.attachmentCount = 1;
        rpci.pAttachments = &colorAtt;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &subpass;
        rpci.dependencyCount = 1;
        rpci.pDependencies = &dep;
        vk.vkCreateRenderPass(device, &rpci, nullptr, &imguiRenderPass);
    }

    void destroySwapchainViewsAndFramebuffers() {
        for (auto sem : semRenderDone) {
            if (sem) vk.vkDestroySemaphore(device, sem, nullptr);
        }
        semRenderDone.clear();
        for (auto fb : swapFramebuffers) {
            if (fb) vk.vkDestroyFramebuffer(device, fb, nullptr);
        }
        swapFramebuffers.clear();
        for (auto iv : swapImageViews) {
            if (iv) vk.vkDestroyImageView(device, iv, nullptr);
        }
        swapImageViews.clear();
    }

    void createSwapchainViewsAndFramebuffers() {
        destroySwapchainViewsAndFramebuffers();
        swapImageViews.resize(swapImages.size(), VK_NULL_HANDLE);
        swapFramebuffers.resize(swapImages.size(), VK_NULL_HANDLE);
        semRenderDone.resize(swapImages.size(), VK_NULL_HANDLE);
        VkSemaphoreCreateInfo semCi{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for (size_t i = 0; i < swapImages.size(); ++i) {
            vk.vkCreateSemaphore(device, &semCi, nullptr, &semRenderDone[i]);
            VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vi.image = swapImages[i];
            vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vi.format = swapFormat;
            vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vk.vkCreateImageView(device, &vi, nullptr, &swapImageViews[i]);

            VkFramebufferCreateInfo fbi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            fbi.renderPass = imguiRenderPass;
            fbi.attachmentCount = 1;
            fbi.pAttachments = &swapImageViews[i];
            fbi.width = swapExtent.width;
            fbi.height = swapExtent.height;
            fbi.layers = 1;
            vk.vkCreateFramebuffer(device, &fbi, nullptr, &swapFramebuffers[i]);
        }
    }

#ifdef AETHER_ENABLE_IMGUI
    bool initImGui(HWND hwnd) {
        if (imguiInitialized || !imguiRenderPass) return imguiInitialized;

        VkDescriptorPoolSize poolSizes[] = {
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 16}
        };
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        dpci.maxSets = 16;
        dpci.poolSizeCount = 1;
        dpci.pPoolSizes = poolSizes;
        if (vk.vkCreateDescriptorPool(device, &dpci, nullptr, &imguiDescPool) != VK_SUCCESS) return false;

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        // Obsidian Mono v2.3: load bundled JetBrains Mono with full Cyrillic glyph ranges
        if (FILE* f = fopen("engine/assets/fonts/JetBrainsMono-Regular.ttf", "rb")) {
            fclose(f);
            io.Fonts->AddFontFromFileTTF("engine/assets/fonts/JetBrainsMono-Regular.ttf", 14.5f, nullptr, io.Fonts->GetGlyphRangesCyrillic());
        } else if (FILE* f2 = fopen("C:\\Windows\\Fonts\\segoeui.ttf", "rb")) {
            fclose(f2);
            io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 15.0f, nullptr, io.Fonts->GetGlyphRangesCyrillic());
        }

        // Strict Obsidian Mono v2.3 ImGui Theme (S = 0%, 4/8px spacing, layered graphite surfaces)
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowPadding     = ImVec2(20.0f, 20.0f);
        style.FramePadding      = ImVec2(12.0f, 8.0f);
        style.ItemSpacing       = ImVec2(12.0f, 8.0f);
        style.ItemInnerSpacing  = ImVec2(8.0f, 8.0f);
        style.IndentSpacing     = 16.0f;
        style.ScrollbarSize     = 6.0f;
        style.GrabMinSize       = 12.0f;
        style.WindowRounding    = 12.0f;
        style.ChildRounding     = 12.0f;
        style.FrameRounding     = 8.0f;
        style.PopupRounding     = 12.0f;
        style.ScrollbarRounding = 4.0f;
        style.GrabRounding      = 4.0f;
        style.TabRounding       = 8.0f;
        style.WindowBorderSize  = 1.0f;
        style.FrameBorderSize   = 0.0f;
        style.PopupBorderSize   = 1.0f;

        ImVec4* c = style.Colors;
        const ImVec4 bgWell (0.051f, 0.051f, 0.051f, 1.00f); // #0D0D0D
        const ImVec4 surf1  (0.071f, 0.071f, 0.071f, 0.94f); // #121212
        const ImVec4 surf2  (0.106f, 0.106f, 0.106f, 1.00f); // #1B1B1B
        const ImVec4 surf3  (0.145f, 0.145f, 0.145f, 1.00f); // #252525
        const ImVec4 text1  (0.949f, 0.949f, 0.949f, 1.00f); // #F2F2F2
        const ImVec4 text2  (0.627f, 0.627f, 0.627f, 1.00f); // #A0A0A0
        const ImVec4 text3  (0.420f, 0.420f, 0.420f, 1.00f); // #6B6B6B
        const ImVec4 edgeHi (1.000f, 1.000f, 1.000f, 0.06f);
        const ImVec4 edgeLo (1.000f, 1.000f, 1.000f, 0.035f);
        const ImVec4 tint   (0.831f, 0.831f, 0.831f, 1.00f); // #D4D4D4
        const ImVec4 clear  (0.0f, 0.0f, 0.0f, 0.0f);

        c[ImGuiCol_Text]                 = text1;
        c[ImGuiCol_TextDisabled]         = text3;
        c[ImGuiCol_WindowBg]             = surf1;
        c[ImGuiCol_ChildBg]              = bgWell;
        c[ImGuiCol_PopupBg]              = surf2;
        c[ImGuiCol_Border]               = edgeHi;
        c[ImGuiCol_BorderShadow]         = clear;
        c[ImGuiCol_FrameBg]              = bgWell;
        c[ImGuiCol_FrameBgHovered]       = surf2;
        c[ImGuiCol_FrameBgActive]        = surf3;
        c[ImGuiCol_TitleBg]              = surf1;
        c[ImGuiCol_TitleBgActive]        = surf2;
        c[ImGuiCol_TitleBgCollapsed]     = surf1;
        c[ImGuiCol_MenuBarBg]            = surf1;
        c[ImGuiCol_ScrollbarBg]          = clear;
        c[ImGuiCol_ScrollbarGrab]        = surf3;
        c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.212f, 0.212f, 0.212f, 1.00f);
        c[ImGuiCol_ScrollbarGrabActive]  = text2;
        c[ImGuiCol_CheckMark]            = text1;
        c[ImGuiCol_SliderGrab]           = text2;
        c[ImGuiCol_SliderGrabActive]     = text1;
        c[ImGuiCol_Button]               = surf2;
        c[ImGuiCol_ButtonHovered]        = surf3;
        c[ImGuiCol_ButtonActive]         = text1;
        c[ImGuiCol_Header]               = surf2;
        c[ImGuiCol_HeaderHovered]        = surf3;
        c[ImGuiCol_HeaderActive]         = surf3;
        c[ImGuiCol_Separator]            = edgeLo;
        c[ImGuiCol_SeparatorHovered]     = edgeHi;
        c[ImGuiCol_SeparatorActive]      = tint;
        c[ImGuiCol_ResizeGrip]           = clear;
        c[ImGuiCol_ResizeGripHovered]    = edgeHi;
        c[ImGuiCol_ResizeGripActive]     = text2;
        c[ImGuiCol_Tab]                  = surf1;
        c[ImGuiCol_TabHovered]           = surf3;
        c[ImGuiCol_TabActive]            = surf2;
        c[ImGuiCol_TextSelectedBg]       = ImVec4(1.0f, 1.0f, 1.0f, 0.14f);
        c[ImGuiCol_NavHighlight]         = tint;

        ImGui_ImplWin32_Init(hwnd);
        ImGui_ImplVulkan_LoadFunctions([](const char* fnName, void* userData) -> PFN_vkVoidFunction {
            auto* r = static_cast<VulkanRenderer*>(userData);
            return r->vk.resolveFunction(r->instance, r->device, fnName);
        }, this);

        ImGui_ImplVulkan_InitInfo initInfo{};
        initInfo.Instance = instance;
        initInfo.PhysicalDevice = physDevice;
        initInfo.Device = device;
        initInfo.QueueFamily = queueFamily;
        initInfo.Queue = queue;
        initInfo.DescriptorPool = imguiDescPool;
        initInfo.RenderPass = imguiRenderPass;
        initInfo.MinImageCount = std::max(2u, uint32_t(swapImages.size()));
        initInfo.ImageCount = std::max(2u, uint32_t(swapImages.size()));
        initInfo.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
        if (!ImGui_ImplVulkan_Init(&initInfo)) return false;

        imguiInitialized = true;
        std::cout << "[RaySeed UI] Native Dear ImGui (Win32 + Vulkan) initialized [Press F11 to toggle].\n";
        return true;
    }

    void shutdownImGui() {
        if (!imguiInitialized) return;
        vk.vkDeviceWaitIdle(device);
        ImGui_ImplVulkan_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        if (imguiDescPool) { vk.vkDestroyDescriptorPool(device, imguiDescPool, nullptr); imguiDescPool = VK_NULL_HANDLE; }
        imguiInitialized = false;
    }
#endif

    void destroyDisplayResTargets() {
        destroyImage(imgHdrOutput);
        destroyImage(imgHud);
        destroyImage(imgFinal);
        destroyImage(imgPreWarp);
        destroyBuffer(readbackBuf);
        destroyBuffer(hudStagingBuf);
    }

    bool resizeDisplay(uint32_t newW, uint32_t newH, Ps1Hud* hud) {
        if (newW < 64 || newH < 64 || !surface) return false;
        vk.vkDeviceWaitIdle(device);

        destroySwapchainViewsAndFramebuffers();
        if (fg.isFsrSwapchainActive()) {
            fg.destroyFsrSwapchain(swapchain);
        }
        if (swapchain) {
            vk.vkDestroySwapchainKHR(device, swapchain, nullptr);
            swapchain = VK_NULL_HANDLE;
        }
        destroyDisplayResTargets();
        destroyRenderResTargets();

        displayW = newW;
        displayH = newH;
        sl.displayW = newW;
        sl.displayH = newH;

        if (!createSwapchain()) {
            std::cerr << "[RaySeed] Failed to recreate swapchain for " << newW << "x" << newH << "\n";
            return false;
        }
        // Sync actual swapchain extent
        displayW = swapExtent.width;
        displayH = swapExtent.height;
        sl.displayW = displayW;
        sl.displayH = displayH;

        // Re-query optimal render resolution for the active reconstructor / upscaler (DLSS-RR, DLSS-SR, FSR, XeSS, or Native)
        if (reconstructMode == ReconstructMode::DlssRR && sl.dlssRRSupported) {
            sl.updateDlssResolution(reconstructMode);
            renderW = sl.renderW;
            renderH = sl.renderH;
        } else if (upscalerMode == UpscalerMode::DlssSR && sl.dlssSRSupported) {
            sl.updateDlssSRResolution(upscalerPreset);
            renderW = sl.renderW;
            renderH = sl.renderH;
        } else if ((upscalerMode == UpscalerMode::Fsr && upscaler.isFsrAvailable()) ||
                   (upscalerMode == UpscalerMode::XeSS && upscaler.isXessAvailable())) {
            uint32_t targetW = displayW, targetH = displayH;
            upscaler.computeRenderResolution(upscalerMode, upscalerPreset, displayW, displayH, targetW, targetH);
            sl.renderW = renderW = targetW;
            sl.renderH = renderH = targetH;
        } else {
            sl.renderW = renderW = displayW;
            sl.renderH = renderH = displayH;
        }

        createDisplayResTargets();
        createRenderResTargets();
        if (nrd.isAvailable()) nrd.resize(renderW, renderH);
        upscaler.onResolutionChanged();
        restirResetPending = true;
        if (frameGenMode == FrameGenMode::DlssG && sl.dlssGSupported) {
            dlssGConfigurePending = true;
        }
        updateAllDescriptorSets();
        if (hud) {
            hud->init(displayW, displayH, "engine/assets/fonts");
        }
        frameIndex = 0;
        dlssResetPending = true;
        nrdResetPending = true;
        swapchainNeedsRecreate = false;
        std::cout << "[RaySeed] Resized display to " << displayW << "x" << displayH
                  << " (render " << renderW << "x" << renderH << ")\n";
        return true;
    }
#endif

    void createRenderResTargets() {
        createStorageImage(gAlbedoMetal,   renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        createStorageImage(gNormalRough,   renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        createStorageImage(gWorldPosDepth, renderW, renderH, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        createStorageImage(gEmissiveCoat,  renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        createStorageImage(imgDummy,       1, 1, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(gDepth,         renderW, renderH, VK_FORMAT_R32_SFLOAT);
        createStorageImage(gMotionVec,     renderW, renderH, VK_FORMAT_R16G16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        createDepthImage(gRasterDepth,     renderW, renderH);
        createRasterRenderPass();
        createRasterFramebuffer();
        createStorageImage(gReactiveMask,  renderW, renderH, VK_FORMAT_R16_SFLOAT);
        createStorageImage(imgHistRefl[0], renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(imgHistRefl[1], renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(imgTaaHist[0],  renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(imgTaaHist[1],  renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(imgRestirRes[0], renderW, renderH, VK_FORMAT_R32G32B32A32_SFLOAT);
        createStorageImage(imgRestirRes[1], renderW, renderH, VK_FORMAT_R32G32B32A32_SFLOAT);
        createStorageImage(imgRestirGeom[0],renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(imgRestirGeom[1],renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(imgRestirGi[0],     renderW, renderH, VK_FORMAT_R32G32B32A32_SFLOAT);
        createStorageImage(imgRestirGi[1],     renderW, renderH, VK_FORMAT_R32G32B32A32_SFLOAT);
        createStorageImage(imgRestirGiMeta[0], renderW, renderH, VK_FORMAT_R32G32B32A32_SFLOAT);
        createStorageImage(imgRestirGiMeta[1], renderW, renderH, VK_FORMAT_R32G32B32A32_SFLOAT);
        createStorageImage(imgHdrInput,    renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        createStorageImage(gRrAlbedo,      renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(gRrSpecAlbedo,  renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(gRrNormals,     renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(gRrRoughness,   renderW, renderH, VK_FORMAT_R16_SFLOAT);
        createStorageImage(gSpecHitDist,   renderW, renderH, VK_FORMAT_R16_SFLOAT);
        createStorageImage(gNrdViewZ,      renderW, renderH, VK_FORMAT_R32_SFLOAT);
        createStorageImage(gNrdNormalRough,renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(gNrdDiffIn,     renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(gNrdSpecIn,     renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(gNrdDiffOut,    renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(gNrdSpecOut,    renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
    }

    void destroyRenderResTargets() {
        if (rasterFramebuffer) { vk.vkDestroyFramebuffer(device, rasterFramebuffer, nullptr); rasterFramebuffer = VK_NULL_HANDLE; }
        destroyImage(gRasterDepth);
        destroyImage(gAlbedoMetal);
        destroyImage(gNormalRough);
        destroyImage(gWorldPosDepth);
        destroyImage(gEmissiveCoat);
        destroyImage(imgDummy);
        destroyImage(gDepth);
        destroyImage(gMotionVec);
        destroyImage(gReactiveMask);
        destroyImage(imgHistRefl[0]);
        destroyImage(imgHistRefl[1]);
        destroyImage(imgTaaHist[0]);
        destroyImage(imgTaaHist[1]);
        destroyImage(imgRestirRes[0]);
        destroyImage(imgRestirRes[1]);
        destroyImage(imgRestirGeom[0]);
        destroyImage(imgRestirGeom[1]);
        destroyImage(imgRestirGi[0]);
        destroyImage(imgRestirGi[1]);
        destroyImage(imgRestirGiMeta[0]);
        destroyImage(imgRestirGiMeta[1]);
        destroyImage(imgHdrInput);
        destroyImage(gRrAlbedo);
        destroyImage(gRrSpecAlbedo);
        destroyImage(gRrNormals);
        destroyImage(gRrRoughness);
        destroyImage(gSpecHitDist);
        destroyImage(gNrdViewZ);
        destroyImage(gNrdNormalRough);
        destroyImage(gNrdDiffIn);
        destroyImage(gNrdSpecIn);
        destroyImage(gNrdDiffOut);
        destroyImage(gNrdSpecOut);
    }

    void createDisplayResTargets() {
        createStorageImage(imgHdrOutput, displayW, displayH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        createStorageImage(imgHud,       displayW, displayH, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        createStorageImage(imgFinal,     displayW, displayH, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        createStorageImage(imgPreWarp,   displayW, displayH, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_DST_BIT);

        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        createBuffer(readbackBuf,   VkDeviceSize(displayW) * displayH * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, hostProps);
        createBuffer(hudStagingBuf, VkDeviceSize(displayW) * displayH * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, hostProps);
        std::memset(hudStagingBuf.mapped, 0, VkDeviceSize(displayW) * displayH * 4);
    }

    void createDescriptorsAndPipelines() {
        // Bindings 0..33 (+ 34=TLAS, 35=RtNormalBuffer when hwRtSupported) + 36=AutoExp + 37=Lut3D
        std::vector<VkDescriptorSetLayoutBinding> bindings(34);
        VkShaderStageFlags gStage = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        bindings[0] = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, gStage, nullptr};
        bindings[1] = {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, gStage, nullptr};
        bindings[2] = {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, gStage, nullptr};
        bindings[3] = {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, gStage, nullptr};
        for (uint32_t i = 4; i <= 15; ++i) {
            bindings[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        }
        bindings[16] = {16, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, gStage, nullptr};
        bindings[17] = {17, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[18] = {18, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[19] = {19, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[20] = {20, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[21] = {21, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[22] = {22, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[23] = {23, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[24] = {24, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[25] = {25, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, gStage, nullptr};
        bindings[26] = {26, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, gStage, nullptr};
        bindings[27] = {27, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, gStage, nullptr};
        bindings[28] = {28, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        for (uint32_t i = 29; i <= 33; ++i) {
            bindings[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        }
        if (hwRtSupported) {
            bindings.push_back({34, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
            bindings.push_back({35, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        }
        bindings.push_back({36, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({37, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({38, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({39, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({40, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({41, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({42, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, gStage, nullptr});
        for (uint32_t i = 43; i <= 57; ++i) {
            bindings.push_back({i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        }
        bindings.push_back({58, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, uint32_t(Scene::MAX_BINDLESS_TEXTURES), gStage, nullptr});
        bindings.push_back({59, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({60, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});

        VkDescriptorSetLayoutCreateInfo dlci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dlci.bindingCount = uint32_t(bindings.size());
        dlci.pBindings = bindings.data();
        vk.vkCreateDescriptorSetLayout(device, &dlci, nullptr, &descLayout);

        VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        plci.setLayoutCount = 1;
        plci.pSetLayouts = &descLayout;
        vk.vkCreatePipelineLayout(device, &plci, nullptr, &pipeLayout);

        std::vector<VkDescriptorPoolSize> sizes = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 4},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 84},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 128},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 160}
        };
        if (hwRtSupported) {
            sizes.push_back({VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 4});
        }
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.maxSets = 2;
        dpci.poolSizeCount = uint32_t(sizes.size());
        dpci.pPoolSizes = sizes.data();
        vk.vkCreateDescriptorPool(device, &dpci, nullptr, &descPool);

        VkDescriptorSetLayout layouts[2] = {descLayout, descLayout};
        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dsai.descriptorPool = descPool;
        dsai.descriptorSetCount = 2;
        dsai.pSetLayouts = layouts;
        vk.vkAllocateDescriptorSets(device, &dsai, descSets);

        updateAllDescriptorSets();
    }

    void updateAllDescriptorSets() {
        for (int p = 0; p < 2; ++p) {
            int inIdx = p;
            int outIdx = 1 - p;

            VkDescriptorBufferInfo bInfos[5] = {
                {uboBuf.buffer, 0, sizeof(SceneUBO)},
                {objBuf.buffer, 0, objBuf.size},
                {matBuf.buffer, 0, matBuf.size},
                {lightBuf.buffer, 0, lightBuf.size},
                {bvhBuf.buffer, 0, bvhBuf.size}
            };

            VkImageView imgViews[39] = {
                gAlbedoMetal.view, gNormalRough.view, gWorldPosDepth.view, gEmissiveCoat.view, // 4..7
                imgDummy.view, imgDummy.view, imgDummy.view,                                   // 8..10 (unused)
                gDepth.view, gMotionVec.view, gReactiveMask.view, imgDummy.view,               // 11..14
                imgFinal.view,                                                                 // 15
                imgHistRefl[inIdx].view, imgHistRefl[outIdx].view,                             // 17..18
                imgHdrInput.view, imgHdrOutput.view, imgHud.view,                              // 21..23
                gRrAlbedo.view, gRrSpecAlbedo.view, gRrNormals.view, gRrRoughness.view, gSpecHitDist.view, // 29..33
                gNrdViewZ.view, gNrdNormalRough.view, gNrdDiffIn.view, gNrdSpecIn.view, gNrdDiffOut.view, gNrdSpecOut.view, // 43..48
                imgTaaHist[inIdx].view, imgTaaHist[outIdx].view, imgPreWarp.view,              // 49..51
                imgRestirRes[inIdx].view, imgRestirRes[outIdx].view,                           // 52..53
                imgRestirGeom[inIdx].view, imgRestirGeom[outIdx].view,                         // 54..55
                imgRestirGi[inIdx].view, imgRestirGi[outIdx].view,                             // 56..57
                imgRestirGiMeta[inIdx].view, imgRestirGiMeta[outIdx].view                      // 59..60
            };
            uint32_t imgBindings[39] = {4,5,6,7, 8,9,10, 11,12,13,14, 15, 17,18, 21,22,23, 29,30,31,32,33, 43,44,45,46,47,48, 49,50,51, 52,53, 54,55, 56,57, 59,60};
            VkDescriptorImageInfo iInfos[39]{};
            for (int i = 0; i < 39; ++i) iInfos[i] = {VK_NULL_HANDLE, imgViews[i], VK_IMAGE_LAYOUT_GENERAL};
            VkDescriptorImageInfo hdriInfo{hdriSampler, imgHdri.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkDescriptorImageInfo pbrInfos[3] = {
                {pbrSampler, imgPbrAlbedo.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {pbrSampler, imgPbrNormal.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {pbrSampler, imgPbrRough.view,  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
            };
            VkDescriptorImageInfo bindlessInfos[64]{};
            for (uint32_t bi = 0; bi < 64; ++bi) {
                VkImageView v = (bi < bindlessTextures.size() && bindlessTextures[bi].view)
                                ? bindlessTextures[bi].view
                                : imgBindlessWhite.view;
                bindlessInfos[bi] = {pbrSampler, v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            }

            std::vector<VkWriteDescriptorSet> writes(hwRtSupported ? 60 : 58);
            uint32_t wi = 0;
            uint32_t bufBindings[5] = {0, 1, 2, 3, 28};
            for (int i = 0; i < 5; ++i) {
                writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[wi].dstSet = descSets[p];
                writes[wi].dstBinding = bufBindings[i];
                writes[wi].descriptorCount = 1;
                writes[wi].descriptorType = (i == 0) ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                writes[wi].pBufferInfo = &bInfos[i];
                wi++;
            }
            for (int i = 0; i < 39; ++i) {
                writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[wi].dstSet = descSets[p];
                writes[wi].dstBinding = imgBindings[i];
                writes[wi].descriptorCount = 1;
                writes[wi].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
                writes[wi].pImageInfo = &iInfos[i];
                wi++;
            }
            writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[wi].dstSet = descSets[p];
            writes[wi].dstBinding = 16;
            writes[wi].descriptorCount = 1;
            writes[wi].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[wi].pImageInfo = &hdriInfo;
            wi++;

            for (int k = 0; k < 3; ++k) {
                writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[wi].dstSet = descSets[p];
                writes[wi].dstBinding = 25 + uint32_t(k);
                writes[wi].descriptorCount = 1;
                writes[wi].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[wi].pImageInfo = &pbrInfos[k];
                wi++;
            }
            VkWriteDescriptorSetAccelerationStructureKHR asWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};
            asWrite.accelerationStructureCount = 1;
            asWrite.pAccelerationStructures = &rtAccel.tlas;
            VkDescriptorBufferInfo rtNormInfo{rtAccel.normalBuf.buffer, 0, rtAccel.normalBuf.size};
            if (hwRtSupported && rtAccel.tlas != VK_NULL_HANDLE) {
                writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[wi].dstSet = descSets[p];
                writes[wi].dstBinding = 34;
                writes[wi].descriptorCount = 1;
                writes[wi].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
                writes[wi].pNext = &asWrite;
                wi++;

                writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[wi].dstSet = descSets[p];
                writes[wi].dstBinding = 35;
                writes[wi].descriptorCount = 1;
                writes[wi].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                writes[wi].pBufferInfo = &rtNormInfo;
                wi++;
            }
            VkDescriptorBufferInfo aeInfo{autoExpBuf.buffer, 0, autoExpBuf.size};
            writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[wi].dstSet = descSets[p];
            writes[wi].dstBinding = 36;
            writes[wi].descriptorCount = 1;
            writes[wi].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[wi].pBufferInfo = &aeInfo;
            wi++;

            VkDescriptorImageInfo lutInfo{lutSampler, imgLut3D.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[wi].dstSet = descSets[p];
            writes[wi].dstBinding = 37;
            writes[wi].descriptorCount = 1;
            writes[wi].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[wi].pImageInfo = &lutInfo;
            wi++;

            VkDescriptorBufferInfo meshBufInfos[5] = {
                {swMeshVertBuf.buffer,   0, swMeshVertBuf.size},
                {swMeshNormalBuf.buffer, 0, swMeshNormalBuf.size},
                {swMeshUvBuf.buffer,     0, swMeshUvBuf.size},
                {swMeshIndexBuf.buffer,  0, swMeshIndexBuf.size},
                {objMotionBuf.buffer,    0, objMotionBuf.size}
            };
            for (int k = 0; k < 5; ++k) {
                writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[wi].dstSet = descSets[p];
                writes[wi].dstBinding = 38 + uint32_t(k);
                writes[wi].descriptorCount = 1;
                writes[wi].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                writes[wi].pBufferInfo = &meshBufInfos[k];
                wi++;
            }
            writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[wi].dstSet = descSets[p];
            writes[wi].dstBinding = 58;
            writes[wi].descriptorCount = 64;
            writes[wi].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[wi].pImageInfo = bindlessInfos;
            wi++;
            vk.vkUpdateDescriptorSets(device, wi, writes.data(), 0, nullptr);
        }
    }

    void syncMeshesToGpu(Scene& scene) {
        std::vector<Vec4> verts, normals, uvs;
        std::vector<uint32_t> indices;
        std::vector<std::tuple<uint32_t,uint32_t,uint32_t,uint32_t,bool>> slotDefs;
        {
            std::lock_guard<std::mutex> lock(scene.mtx);
            verts = scene.meshVerts;
            normals = scene.meshNormals;
            uvs = scene.meshUvs;
            indices = scene.meshIndices;
            for (const auto& ma : scene.meshAssets) {
                slotDefs.emplace_back(ma.vertOffset, ma.vertCount, ma.triOffset, ma.triCount, false);
            }
            scene.meshesDirty = false;
        }
        if (verts.empty() || indices.empty()) return;
        vk.vkQueueWaitIdle(queue);
        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        auto uploadVec4 = [&](GpuBuffer& buf, const std::vector<Vec4>& data) {
            VkDeviceSize need = std::max<VkDeviceSize>(sizeof(Vec4) * 4, VkDeviceSize(data.size()) * sizeof(Vec4));
            if (buf.size < need) {
                destroyBuffer(buf);
                createBuffer(buf, need, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
            }
            std::memcpy(buf.mapped, data.data(), data.size() * sizeof(Vec4));
        };
        uploadVec4(swMeshVertBuf, verts);
        uploadVec4(swMeshNormalBuf, normals);
        uploadVec4(swMeshUvBuf, uvs);
        {
            VkDeviceSize need = std::max<VkDeviceSize>(sizeof(uint32_t) * 6, VkDeviceSize(indices.size()) * sizeof(uint32_t));
            if (swMeshIndexBuf.size < need) {
                destroyBuffer(swMeshIndexBuf);
        destroyBuffer(rasterVB);
        destroyBuffer(rasterIB);
        if (rasterRenderPass) { vk.vkDestroyRenderPass(device, rasterRenderPass, nullptr); rasterRenderPass = VK_NULL_HANDLE; }
                createBuffer(swMeshIndexBuf, need, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
            }
            std::memcpy(swMeshIndexBuf.mapped, indices.data(), indices.size() * sizeof(uint32_t));
        }
        if (hwRtSupported && !slotDefs.empty()) {
            rtAccel.initVehicleMeshBuffers(verts, normals, uvs, indices, slotDefs);
        }
        updateAllDescriptorSets();
    }

    int findLutIndexByName(const std::string& name) const {
        if (name.empty() || name == "None" || name == "none") return 0;
        for (size_t i = 0; i < lutFiles.size(); ++i) {
            std::string fn = lutFiles[i];
            size_t sl = fn.find_last_of("/\\");
            std::string base = (sl != std::string::npos) ? fn.substr(sl + 1) : fn;
            if (base == name || fn == name || base.find(name) != std::string::npos) {
                return int(i) + 1;
            }
        }
        return 0;
    }

    void syncSceneToGpu(Scene& scene, float elapsedTime, CameraDef& outCam, float& outJitterX, float& outJitterY, bool& outReset,
                        Mat4& outCurrVP, Mat4& outPrevVP, int& outDebugMode) {
        std::vector<GpuObject> objs;
        std::vector<GpuMaterial> mats;
        std::vector<GpuLight> lts;
        bool needGeomUpload = false;
        bool needLightsOnly = false;
        bool needHdri = false;
        bool needMeshes = false;
        bool needLut = false;
        std::string hdriToLoad;
        std::string lutToLoad;
        bool needColorGrading = false;
        bool needMotionOnly = false;
        float lutIntToSet = colorGrading.lutIntensity;
        int tmToSet = int(colorGrading.toneMapMode);
        outReset = false;
        {
            std::lock_guard<std::mutex> lock(scene.mtx);
            needGeomUpload = scene.geometryDirty || scene.dirty || !hasUploadedGeometryOnce;
            needLightsOnly = scene.lightsDirty;
            needMeshes = scene.meshesDirty;
            needMotionOnly = (!needGeomUpload && scene.hasActiveMotion);
            if (scene.lutDirty) {
                needLut = true;
                lutToLoad = scene.env.lutName;
                scene.lutDirty = false;
            }
            if (scene.colorGradingDirty || needLut) {
                needColorGrading = true;
                lutIntToSet = scene.env.lutIntensity;
                tmToSet = scene.env.toneMapMode;
                scene.colorGradingDirty = false;
            }
            if (scene.hdriDirty || scene.env.hdriPath != loadedHdriPath) {
                needHdri = true;
                hdriToLoad = scene.env.hdriPath;
                scene.hdriDirty = false;
                scene.resetHistory = true;
            }
            if (scene.resetHistory) {
                frameIndex = 0;
                outReset = true;
                scene.resetHistory = false;
            }
            if (dlssResetPending || nrdResetPending || frameIndex == 0) {
                outReset = true;
                dlssResetPending = false;
                nrdResetPending = false;
            }
            scene.geometryDirty = false;
            scene.dirty = false;
            scene.lightsDirty = false;
        }
        if (needMeshes) { syncMeshesToGpu(scene); rasterGeomDirty = true; }
        if (needLut) {
            int lidx = findLutIndexByName(lutToLoad);
            loadLut3D(lidx);
        }
        if (needColorGrading) {
            colorGrading.lutIntensity = lutIntToSet;
            if (tmToSet >= 0 && tmToSet <= 3) colorGrading.toneMapMode = static_cast<ToneMapMode>(tmToSet);
        }
        if (needHdri) uploadHdriTexture(hdriToLoad);
        if (needGeomUpload) {
            std::vector<GpuBvhNode> bvhNodes; CameraDef _tmpC; EnvironmentDef _tmpE;
            std::vector<Mat4> objMotions;
            scene.packGpuBuffers(objs, mats, lts, bvhNodes, _tmpC, _tmpE, &objMotions);
            if (objs.size() > MAX_OBJECTS) objs.resize(MAX_OBJECTS);
            size_t oc = objs.size();
            size_t mc = std::min(mats.size(), MAX_MATERIALS);
            size_t lc = std::min(lts.size(), MAX_LIGHTS);
            size_t bc = std::min(bvhNodes.size(), MAX_BVH_NODES);
            if (oc > 0) std::memcpy(objBuf.mapped, objs.data(), oc * sizeof(GpuObject));
            if (mc > 0) std::memcpy(matBuf.mapped, mats.data(), mc * sizeof(GpuMaterial));
            if (lc > 0) std::memcpy(lightBuf.mapped, lts.data(), lc * sizeof(GpuLight));
            if (bc > 0) std::memcpy(bvhBuf.mapped, bvhNodes.data(), bc * sizeof(GpuBvhNode));
            if (!objMotions.empty()) {
                size_t omc = std::min(objMotions.size(), MAX_OBJECTS);
                std::memcpy(objMotionBuf.mapped, objMotions.data(), omc * sizeof(Mat4));
            }
            cachedGpuObjs = objs;
            cachedGpuMats = mats;
            if (hwRtSupported) {
                pendingTlasCount = rtAccel.writeTlasInstances(cachedGpuObjs, cachedGpuMats, {});
                tlasUpdatePending = true;
            }
            lastObjCount = uint32_t(oc);
            lastLightCount = uint32_t(lc);
            hasUploadedGeometryOnce = true;
            rasterGeomDirty = true;
        } else if (needMotionOnly) {
            std::vector<Mat4> objMotions;
            if (scene.packObjMotionsOnly(objMotions) && !objMotions.empty()) {
                size_t omc = std::min(objMotions.size(), MAX_OBJECTS);
                std::memcpy(objMotionBuf.mapped, objMotions.data(), omc * sizeof(Mat4));
            }
        }
        if (needLightsOnly && !needGeomUpload) {
            scene.packGpuLights(lts);
            size_t lc = std::min(lts.size(), MAX_LIGHTS);
            if (lc > 0) std::memcpy(lightBuf.mapped, lts.data(), lc * sizeof(GpuLight));
            lastLightCount = uint32_t(lc);
        }

        EnvironmentDef env;
        {
            std::lock_guard<std::mutex> lock(scene.mtx);
            outCam = scene.camera;
            env = scene.env;
        }
        outDebugMode = env.debugMode;
        if (env.infiniteGround != lastRasterInfiniteGround) rasterGeomDirty = true;
        if (lightingMode == 1 && rasterGeomDirty) {
            uploadRasterGeometry(scene, env.infiniteGround);
        }

        Vec3 right, up, forward;
        outCam.getBasis(right, up, forward);
        float tanHalfFov = std::tan(outCam.fovDeg * 0.5f * 3.14159265f / 180.0f);
        float aspect = float(displayW) / float(displayH);

        bool useDlssRR = (reconstructMode == ReconstructMode::DlssRR && sl.isDlssRRActive() && env.debugMode == 0);
        bool useNrd    = ((reconstructMode == ReconstructMode::NrdReblur || reconstructMode == ReconstructMode::NrdRelax) && nrd.isAvailable() && env.debugMode == 0);
        bool useSvgf   = (!useDlssRR && !useNrd && reconstructMode != ReconstructMode::Raw && env.debugMode == 0);
        UpscalerMode effUp = effectiveUpscalerMode();
        bool useDlssSR = (!useDlssRR && effUp == UpscalerMode::DlssSR && env.debugMode == 0);
        bool useFsr    = (!useDlssRR && effUp == UpscalerMode::Fsr && env.debugMode == 0);
        bool useXess   = (!useDlssRR && effUp == UpscalerMode::XeSS && env.debugMode == 0);
        bool useTaa    = (!useDlssRR && effUp == UpscalerMode::Taa && env.debugMode == 0);
        bool useHdrOut = (useDlssRR || useNrd || useSvgf || useDlssSR || useFsr || useXess);
        bool useRelax  = (reconstructMode == ReconstructMode::NrdRelax);
        bool taaReadHdrIn = (!useDlssRR && !useNrd && !useSvgf);
        bool taaReset  = (taaResetPending || frameIndex == 0 || outReset);
        bool latewarpActive = (env.debugMode == 0 && latency.isLatewarpShaderActive(latencyMode) && pipeLatewarp != VK_NULL_HANDLE);

        // Halton(2,3) subpixel jitter in [-0.5, 0.5] px ONLY when temporal reconstruction/AA is active and debugMode == 0
        bool needTemporalJitter = (useDlssRR || useDlssSR || useTaa ||
                                   effUp == UpscalerMode::Fsr || effUp == UpscalerMode::XeSS) &&
                                  (env.debugMode == 0);
        if (needTemporalJitter && enableJitter) {
            computeHaltonJitter(frameIndex, outJitterX, outJitterY);
        } else {
            outJitterX = 0.0f;
            outJitterY = 0.0f;
        }

        outCurrVP = Mat4::lookAtPerspective(outCam.position, right, up, forward, tanHalfFov, aspect);
        outPrevVP = (frameIndex == 0) ? outCurrVP : prevViewProj;

        SceneUBO ubo{};
        ubo.camPos_fov = Vec4(outCam.position, tanHalfFov);
        ubo.camRight_aspect = Vec4(right, aspect);
        ubo.camUp_time = Vec4(up, elapsedTime);
        ubo.camForward_frame = Vec4(forward, float(frameIndex));
        ubo.prevViewProj = outPrevVP;
        ubo.currViewProj = outCurrVP;
        ubo.sunDir_intensity = Vec4(normalize(env.sunDir), env.sunIntensity);
        ubo.sunColor_fogDensity = Vec4(env.sunColor, 0.0f);
        ubo.skyTop_giStrength = Vec4(Vec3(env.hdriYaw, outJitterX, outJitterY), env.giStrength);
        // bit 0: read imgHdrOutput, bit 1: LODs, bit 2: Pure PT, bit 3: imgHdrOutput full-res,
        // bit 4: NRD RELAX, bit 5: TAA reads imgHdrInput (RAW), bit 6: TAA reset, bit 7: useTaaOut,
        // bit 8: defer HUD composite to latewarp.comp (so Reflex 2 Frame Warp never warps HUD)
        // bit 9: ReSTIR GI enabled, bit 10: ReSTIR DI enabled, bit 11: ReSTIR history reset, bit 12: DLSS-RR active, bit 13: Screen-Space (GTAO+SSR+SSGI)
        bool doRestirReset = outReset || (frameIndex == 0) || restirResetPending;
        restirResetPending = false;
        int mfInt = (useHdrOut ? 1 : 0)
                  + (lodEnabled ? 2 : 0)
                  + (lightingMode == 0 ? 4 : 0)
                  + ((useDlssRR || useDlssSR || useFsr || useXess) ? 8 : 0)
                  + (useRelax ? 16 : 0)
                  + (taaReadHdrIn ? 32 : 0)
                  + (taaReset ? 64 : 0)
                  + (useTaa ? 128 : 0)
                  + (latewarpActive ? 256 : 0)
                  + (restirGiEnabled ? 512 : 0)
                  + (restirDiEnabled ? 1024 : 0)
                  + (doRestirReset ? 2048 : 0)
                  + (useDlssRR ? 4096 : 0)
                  + (lightingMode == 2 ? 8192 : 0)
                  + (lightingMode == 1 ? 16384 : 0)
                  + ((hybridPreset & 3) << 15)
                  + (hybridRtShadows ? 131072 : 0)
                  + (hybridRtRefl ? 262144 : 0);
        float modeFlags = float(mfInt);
        ubo.skyHorizon_reflStr = Vec4(Vec3(float(displayW), float(displayH), modeFlags), env.reflStrength);
        ubo.renderParams = Vec4(float(renderW), float(renderH), float(lastObjCount), float(lastLightCount));
        ubo.flags = Vec4(float(env.debugMode), float(ptSpp), hybridRoughCutoff, env.exposure);
        ubo.postParams = Vec4(env.bloomStrength, float(ptBounces), env.hdriExposure, 0.22f);
        ubo.colorParams = Vec4(float(int(colorGrading.toneMapMode)), colorGrading.manualEV,
                               colorGrading.autoExposure ? 1.0f : 0.0f, colorGrading.lutIntensity);
        ubo.autoExpParams = Vec4(colorGrading.adaptSpeedUp, colorGrading.adaptSpeedDown,
                                 colorGrading.minEV, colorGrading.maxEV);
        ubo.extraParams = Vec4(lastDeltaTime, colorGrading.targetLuminance, float(activeLutSize), env.infiniteGround ? 1.0f : 0.0f);
        float maxD = env.infiniteGround ? 600.0f : 250.0f;
        float gProto = float(Scene::detailToInt(env.groundMaterial));
        if (gProto < 20.0f || gProto > 25.0f) gProto = 20.0f;
        ubo.worldParams = Vec4(maxD, gProto, env.sunSpecScale, env.hazeDensity);
        ubo.skyProcParams = Vec4(float(env.skyMode), env.turbidity,
                                 env.sunElevation * 3.14159265f / 180.0f,
                                 env.sunAzimuth * 3.14159265f / 180.0f);
        ubo.jitterParams = Vec4(outJitterX, outJitterY, prevJitterX, prevJitterY);
        ubo.latewarpReproj = Mat4{}; ubo.latewarpReproj.m[0] = ubo.latewarpReproj.m[5] = ubo.latewarpReproj.m[10] = ubo.latewarpReproj.m[15] = 1.0f;
        std::memcpy(uboBuf.mapped, &ubo, sizeof(SceneUBO));

        prevViewProj = outCurrVP;
    }

    bool renderFrame(Scene& scene, Ps1Hud* hud, float elapsedTime, bool captureReadback = false,
                     bool drawImGui = false, float dt = 0.016f, AddonHost* addonHost = nullptr) {
        if (deviceLost) return false;
        lastDeltaTime = dt;
        if (fenceInFlight) {
            VkResult wr = vk.vkWaitForFences(device, 1, &renderFence, VK_TRUE, UINT64_MAX);
            if (wr == VK_ERROR_DEVICE_LOST) {
                deviceLost = true;
                std::cerr << "[RaySeed] VK_ERROR_DEVICE_LOST while waiting for renderFence.\n";
                return false;
            }
            if (wr != VK_SUCCESS) return false;
            fenceInFlight = false;
        }
        syncBindlessTextures(scene);

        // Read back GPU timestamps from previous completed frame (zero extra stall!)
        if (tsQueryPool && frameIndex > 0 && vk.vkGetQueryPoolResults) {
            uint64_t ts[6] = {};
            if (vk.vkGetQueryPoolResults(device, tsQueryPool, 0, 6, sizeof(ts), ts, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
                float toMs = timestampPeriodNs * 1e-6f;
                gpuMsGBuffer     = float(ts[1] - ts[0]) * toMs;
                gpuMsPathTrace   = float(ts[2] - ts[1]) * toMs;
                gpuMsReconstruct = float(ts[3] - ts[2]) * toMs;
                gpuMsAutoExp     = float(ts[4] - ts[3]) * toMs;
                gpuMsPost        = float(ts[5] - ts[4]) * toMs;
                gpuMsTotal       = float(ts[5] - ts[0]) * toMs;
                gpuTimingsValid  = true;
            }
        }

#ifdef _WIN32
        uint32_t imgIdx = 0;
        if (swapchain) {
            VkResult acq = fg.isFsrSwapchainActive()
                         ? fg.vkAcquireNextImage(UINT64_MAX, semImageAvail, VK_NULL_HANDLE, &imgIdx)
                         : vk.vkAcquireNextImageKHR(device, swapchain, UINT64_MAX, semImageAvail, VK_NULL_HANDLE, &imgIdx);
            if (acq == VK_ERROR_DEVICE_LOST) { deviceLost = true; std::cerr << "[RaySeed] VK_ERROR_DEVICE_LOST in vkAcquireNextImageKHR.\n"; return false; }
            if (acq == VK_ERROR_OUT_OF_DATE_KHR) { swapchainNeedsRecreate = true; return false; }
            if (acq == VK_SUBOPTIMAL_KHR) { swapchainNeedsRecreate = true; }
            if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) return false;
            if (dlssGConfigurePending) {
                dlssGConfigurePending = false;
                if (frameGenMode == FrameGenMode::DlssG && sl.dlssGSupported) {
                    sl.configureDlssG(true, frameGenMult, headlessMode,
                                      uint32_t(swapImages.size()), swapFormat, gDepth.format, gMotionVec.format, imgFinal.format);
                }
            }
        }
#endif
        // Reset fence ONLY after acquire succeeds (prevents permanent deadlock on VK_ERROR_OUT_OF_DATE_KHR!)
        vk.vkResetFences(device, 1, &renderFence);

        latency.onAntiLag2Input(latencyMode, frameIndex);
        CameraDef cam{};
        float jx = 0.0f, jy = 0.0f;
        bool resetHist = false;
        int curDebugMode = 0;
        Mat4 currVP{}, prevVPForSl{};
        syncSceneToGpu(scene, elapsedTime, cam, jx, jy, resetHist, currVP, prevVPForSl, curDebugMode);

        bool uploadHud = false;
        if (hud && hud->dirty && hud->width == displayW && hud->height == displayH) {
            std::memcpy(hudStagingBuf.mapped, hud->rgba.data(), hud->rgba.size());
            hud->dirty = false;
            uploadHud = true;
        }

        vk.vkResetCommandBuffer(cmdBuf, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk.vkBeginCommandBuffer(cmdBuf, &bi);

        // Upload PS1 HUD texture if updated
        if (uploadHud) {
            transitionImage(cmdBuf, imgHud.image, imgHud.layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            0, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            VkBufferImageCopy reg{};
            reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            reg.imageExtent = {displayW, displayH, 1};
            vk.vkCmdCopyBufferToImage(cmdBuf, hudStagingBuf.buffer, imgHud.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
            transitionImage(cmdBuf, imgHud.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            imgHud.layout = VK_IMAGE_LAYOUT_GENERAL;
        }

        auto ensureGeneral = [&](GpuImage& img) {
            if (img.layout != VK_IMAGE_LAYOUT_GENERAL) {
                transitionImage(cmdBuf, img.image, img.layout, VK_IMAGE_LAYOUT_GENERAL,
                                0, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT,
                                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                img.layout = VK_IMAGE_LAYOUT_GENERAL;
            }
        };
        ensureGeneral(gAlbedoMetal);   ensureGeneral(gNormalRough);
        ensureGeneral(gWorldPosDepth); ensureGeneral(gEmissiveCoat);
        ensureGeneral(imgDummy);       ensureGeneral(gDepth);
        ensureGeneral(gMotionVec);     ensureGeneral(gReactiveMask);
        ensureGeneral(imgHistRefl[0]); ensureGeneral(imgHistRefl[1]);
        ensureGeneral(imgHdrInput);    ensureGeneral(imgHdrOutput);
        ensureGeneral(imgHud);         ensureGeneral(imgFinal);
        ensureGeneral(imgTaaHist[0]);  ensureGeneral(imgTaaHist[1]);
        ensureGeneral(imgRestirRes[0]); ensureGeneral(imgRestirRes[1]);
        ensureGeneral(imgRestirGeom[0]);ensureGeneral(imgRestirGeom[1]);
        ensureGeneral(imgRestirGi[0]);  ensureGeneral(imgRestirGi[1]);
        ensureGeneral(imgRestirGiMeta[0]); ensureGeneral(imgRestirGiMeta[1]);
        ensureGeneral(imgPreWarp);
        ensureGeneral(gRrAlbedo);      ensureGeneral(gRrSpecAlbedo);
        ensureGeneral(gRrNormals);     ensureGeneral(gRrRoughness);
        ensureGeneral(gSpecHitDist);
        ensureGeneral(gNrdViewZ);      ensureGeneral(gNrdNormalRough);
        ensureGeneral(gNrdDiffIn);     ensureGeneral(gNrdSpecIn);
        ensureGeneral(gNrdDiffOut);    ensureGeneral(gNrdSpecOut);

        auto writeTs = [&](uint32_t idx) {
            if (tsQueryPool && vk.vkCmdWriteTimestamp) {
                vk.vkCmdWriteTimestamp(cmdBuf, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, tsQueryPool, idx);
            }
        };
        if (tsQueryPool && vk.vkCmdResetQueryPool) {
            vk.vkCmdResetQueryPool(cmdBuf, tsQueryPool, 0, 6);
            writeTs(0);
        }

        auto computeBarrier = [&]() {
            VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            vk.vkCmdPipelineBarrier(cmdBuf, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                    0, 1, &mb, 0, nullptr, 0, nullptr);
        };

        uint32_t rgx = (renderW + 7) / 8;
        uint32_t rgy = (renderH + 7) / 8;
        uint32_t dgx = (displayW + 7) / 8;
        uint32_t dgy = (displayH + 7) / 8;

        // Inline dynamic BLAS refit (deformable tires) + TLAS rebuild inside active frame command buffer (zero stall!)
        if (hwRtSupported && tlasUpdatePending) {
            tlasUpdatePending = false;
            rtAccel.recordFrameAccelUpdates(cmdBuf, pendingTlasCount);
        }

        auto runAddonStage = [&](RaySeedRenderStage stage) {
            if (!addonHost || !addonHost->hasPasses(stage)) return;
            RaySeedPassCtx pctx{};
            pctx.struct_size = sizeof(RaySeedPassCtx);
            pctx.cmd_buffer = (void*)cmdBuf;
            pctx.device = (void*)device;
            pctx.physical_device = (void*)physDevice;
            pctx.graphics_queue = (void*)queue;
            pctx.queue_family_index = queueFamily;
            pctx.width = renderW;
            pctx.height = renderH;
            pctx.display_width = displayW;
            pctx.display_height = displayH;
            pctx.frame_index = frameIndex;
            pctx.dt = dt;
            pctx.time = elapsedTime;
            pctx.color_view = (void*)imgHdrInput.view;
            pctx.color_image = (void*)imgHdrInput.image;
            pctx.depth_view = (void*)gDepth.view;
            pctx.normal_view = (void*)gNormalRough.view;
            pctx.motion_view = (void*)gMotionVec.view;
            pctx.reactive_mask_view = (void*)gReactiveMask.view;
            pctx.post_view = (void*)imgFinal.view;
            pctx.post_image = (void*)imgFinal.image;
            pctx.vk_get_device_proc_addr = (void*)vk.vkGetDeviceProcAddr;
            computeBarrier();
            addonHost->dispatchPasses(stage, pctx);
            computeBarrier();
            vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
        };

        vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
        runAddonStage(RS_STAGE_PRE_GBUFFER);

        // Pass 1: Hardware Raster G-Buffer (Hybrid RTX) OR Analytical RT G-Buffer
        if (lightingMode == 1 && pipeRasterGBuffer && pipeRasterResolve && rasterRenderPass && rasterFramebuffer) {
            GpuImage* mrtImgs[5] = {&gAlbedoMetal, &gNormalRough, &gWorldPosDepth, &gEmissiveCoat, &gMotionVec};
            VkImageMemoryBarrier toColor[5]{};
            for (int i = 0; i < 5; ++i) {
                toColor[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                toColor[i].oldLayout = mrtImgs[i]->layout;
                toColor[i].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                toColor[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                toColor[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                toColor[i].image = mrtImgs[i]->image;
                toColor[i].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                toColor[i].srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
                toColor[i].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            }
            vk.vkCmdPipelineBarrier(cmdBuf, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
                                    0, nullptr, 0, nullptr, 5, toColor);

            VkClearValue clears[6]{};
            clears[0].color = {{0.0f, 0.0f, 0.0f, 0.0f}};
            clears[1].color = {{0.0f, 1.0f, 0.0f, 1.0f}};
            clears[2].color = {{0.0f, 0.0f, 0.0f, -1.0f}};
            clears[3].color = {{0.0f, 0.0f, 0.0f, 0.0f}};
            clears[4].color = {{0.0f, 0.0f, 0.0f, 0.0f}};
            clears[5].depthStencil = {1.0f, 0};

            VkRenderPassBeginInfo rpbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            rpbi.renderPass = rasterRenderPass;
            rpbi.framebuffer = rasterFramebuffer;
            rpbi.renderArea = {{0, 0}, {renderW, renderH}};
            rpbi.clearValueCount = 6;
            rpbi.pClearValues = clears;
            vk.vkCmdBeginRenderPass(cmdBuf, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeRasterGBuffer);
            vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
            VkViewport vp{0.0f, 0.0f, float(renderW), float(renderH), 0.0f, 1.0f};
            VkRect2D sc{{0, 0}, {renderW, renderH}};
            vk.vkCmdSetViewport(cmdBuf, 0, 1, &vp);
            vk.vkCmdSetScissor(cmdBuf, 0, 1, &sc);
            if (rasterIndexCount > 0 && rasterVB.buffer && rasterIB.buffer) {
                VkDeviceSize off = 0;
                vk.vkCmdBindVertexBuffers(cmdBuf, 0, 1, &rasterVB.buffer, &off);
                vk.vkCmdBindIndexBuffer(cmdBuf, rasterIB.buffer, 0, VK_INDEX_TYPE_UINT32);
                vk.vkCmdDrawIndexed(cmdBuf, rasterIndexCount, 1, 0, 0, 0);
            }
            vk.vkCmdEndRenderPass(cmdBuf);
            for (int i = 0; i < 5; ++i) mrtImgs[i]->layout = VK_IMAGE_LAYOUT_GENERAL;

            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeRasterResolve);
            vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
            vk.vkCmdDispatch(cmdBuf, rgx, rgy, 1);
            computeBarrier();
        } else {
            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeGBuffer);
            vk.vkCmdDispatch(cmdBuf, rgx, rgy, 1);
            computeBarrier();
        }
        writeTs(1);

        // Pass 2: Pure Multi-Bounce Path Tracing (Stochastic Lobe + Russian Roulette + R2 IGN + NEE)
        vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipePathTrace);
        vk.vkCmdDispatch(cmdBuf, rgx, rgy, 1);
        computeBarrier();
        runAddonStage(RS_STAGE_POST_PT);
        writeTs(2);

        // Pass 3: Reconstruction (NVIDIA DLSS Ray Reconstruction -> automatic built-in SVGF fallback)
        bool rrAttempted = false;
        bool rrSucceeded = false;
#ifdef _WIN32
        if (reconstructMode == ReconstructMode::DlssRR && sl.isDlssRRActive() && curDebugMode == 0) {
            rrAttempted = true;
            // Batched single VkPipelineBarrier for all 9 DLSS-RR inputs (gReactiveMask is native R16F — zero blit!)
            GpuImage* rrInputs[9] = {
                &imgHdrInput, &gDepth, &gMotionVec, &gReactiveMask,
                &gRrAlbedo, &gRrSpecAlbedo, &gRrNormals, &gRrRoughness, &gSpecHitDist
            };
            VkImageMemoryBarrier preBarriers[9]{};
            for (int i = 0; i < 9; ++i) {
                preBarriers[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                preBarriers[i].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
                preBarriers[i].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                preBarriers[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                preBarriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                preBarriers[i].image = rrInputs[i]->image;
                preBarriers[i].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                preBarriers[i].srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
                preBarriers[i].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                rrInputs[i]->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            }
            vk.vkCmdPipelineBarrier(cmdBuf, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                                    0, nullptr, 0, nullptr, 9, preBarriers);

            Vec3 r, u, f;
            cam.getBasis(r, u, f);
            auto mkRes = [](const GpuImage& g) {
                return StreamlineBridge::VkResDesc{g.image, g.view, g.memory, g.format, g.width, g.height};
            };
            rrSucceeded = sl.evaluateDlssRR(
                cmdBuf,
                mkRes(imgHdrInput),
                mkRes(imgHdrOutput),
                mkRes(gDepth),
                mkRes(gMotionVec),
                mkRes(gReactiveMask),
                mkRes(gRrAlbedo),
                mkRes(gRrSpecAlbedo),
                mkRes(gRrNormals),
                mkRes(gRrRoughness),
                mkRes(gSpecHitDist),
                cam.position, r, u, f,
                cam.fovDeg * 3.14159265f / 180.0f, float(displayW) / float(displayH),
                jx, jy, currVP, prevVPForSl, resetHist
            );

            VkImageMemoryBarrier postBarriers[9]{};
            for (int i = 0; i < 9; ++i) {
                postBarriers[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                postBarriers[i].oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                postBarriers[i].newLayout = VK_IMAGE_LAYOUT_GENERAL;
                postBarriers[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                postBarriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                postBarriers[i].image = rrInputs[i]->image;
                postBarriers[i].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                postBarriers[i].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
                postBarriers[i].dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
                rrInputs[i]->layout = VK_IMAGE_LAYOUT_GENERAL;
            }
            VkMemoryBarrier postMb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            postMb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            postMb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            vk.vkCmdPipelineBarrier(cmdBuf, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                                    1, &postMb, 0, nullptr, 9, postBarriers);
            vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
        }
#endif
        // Pass 3b: NVIDIA NRD (REBLUR / RELAX) on Windows & Linux when compiled with -DRAYSEED_ENABLE_NRD
        if (!rrSucceeded && (reconstructMode == ReconstructMode::NrdReblur || reconstructMode == ReconstructMode::NrdRelax) &&
            nrd.isAvailable() && curDebugMode == 0) {
            Vec3 r, u, f;
            cam.getBasis(r, u, f);
            float tanHalfFov = std::tan(cam.fovDeg * 0.5f * 3.14159265f / 180.0f);
            float aspect = float(displayW) / float(displayH);
            // Build worldToView & viewToClip matching Mat4::lookAtPerspective
            Mat4 w2v{};
            w2v.m[0] = r.x;  w2v.m[4] = r.y;  w2v.m[8]  = r.z;  w2v.m[12] = -dot(r, cam.position);
            w2v.m[1] = u.x;  w2v.m[5] = u.y;  w2v.m[9]  = u.z;  w2v.m[13] = -dot(u, cam.position);
            w2v.m[2] = f.x;  w2v.m[6] = f.y;  w2v.m[10] = f.z;  w2v.m[14] = -dot(f, cam.position);
            w2v.m[3] = 0.0f; w2v.m[7] = 0.0f; w2v.m[11] = 0.0f; w2v.m[15] = 1.0f;
            const float zn = 0.05f, zf = 600.0f;
            Mat4 v2c{};
            std::memset(v2c.m, 0, sizeof(v2c.m));
            v2c.m[0]  = 1.0f / (tanHalfFov * aspect);
            v2c.m[5]  = 1.0f / tanHalfFov;
            v2c.m[10] = zf / (zf - zn);
            v2c.m[11] = 1.0f;
            v2c.m[14] = -(zf * zn) / (zf - zn);

            if (frameIndex == 0 || resetHist) {
                prevWorldToView = w2v;
                prevViewToClip = v2c;
                prevJitterX = jx;
                prevJitterY = jy;
            }
            nrd.settings.useRelax = (reconstructMode == ReconstructMode::NrdRelax);
            auto mkNrdImg = [](const GpuImage& g) {
                return NrdVkImageDesc{g.image, g.view, g.format, g.width, g.height};
            };
            NrdFrameInputs ni{};
            ni.viewZ         = mkNrdImg(gNrdViewZ);
            ni.normalRough   = mkNrdImg(gNrdNormalRough);
            ni.motionVec     = mkNrdImg(gMotionVec);
            ni.diffRadiance  = mkNrdImg(gNrdDiffIn);
            ni.specRadiance  = mkNrdImg(gNrdSpecIn);
            ni.outDiff       = mkNrdImg(gNrdDiffOut);
            ni.outSpec       = mkNrdImg(gNrdSpecOut);
            ni.worldToView     = w2v;
            ni.worldToViewPrev = prevWorldToView;
            ni.viewToClip      = v2c;
            ni.viewToClipPrev  = prevViewToClip;
            ni.jitterX     = jx;
            ni.jitterY     = jy;
            ni.jitterPrevX = prevJitterX;
            ni.jitterPrevY = prevJitterY;
            ni.frameIndex   = frameIndex;
            ni.resetHistory = resetHist;

            if (nrd.evaluate(cmdBuf, ni)) {
                vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
                if (pipeNrdComposite) {
                    vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeNrdComposite);
                    vk.vkCmdDispatch(cmdBuf, rgx, rgy, 1);
                    computeBarrier();
                }
                rrSucceeded = true;
            }
            prevWorldToView = w2v;
            prevViewToClip  = v2c;
            prevJitterX = jx;
            prevJitterY = jy;
        }

        bool dlssFallbackOccurred = (rrAttempted && !rrSucceeded);
        if (dlssFallbackOccurred && uboBuf.mapped) {
            // Clear bit 3 (hdrOutFullRes) so auto_exposure & postprocess sample SVGF output at renderW x renderH
            auto* uboPtr = static_cast<SceneUBO*>(uboBuf.mapped);
            int mf = int(uboPtr->skyHorizon_reflStr.z + 0.5f) & ~8;
            uboPtr->skyHorizon_reflStr.z = float(mf);
        }
        if (!rrSucceeded && reconstructMode != ReconstructMode::Raw && curDebugMode == 0) {
            // Built-in SVGF Bilinear Temporal + 9-tap A-Trous Edge-Aware Bilateral Denoiser -> imgHdrOutput
            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipePtDenoise);
            vk.vkCmdDispatch(cmdBuf, rgx, rgy, 1);
            computeBarrier();
        }

        // Layer 2: Upscaler / Anti-Aliasing (skipped when DLSS-RR already reconstructed + upscaled)
        bool dlssRRExecuted = (rrAttempted && rrSucceeded);
        bool slConstantsSetThisFrame = dlssRRExecuted;
        if (!dlssRRExecuted && curDebugMode == 0) {
            UpscalerMode effUp = effectiveUpscalerMode();
            if (effUp == UpscalerMode::DlssSR && sl.isDlssSRActive()) {
                // Ensure distinct renderW x renderH input image (when NRD/SVGF denoiser wrote into imgHdrOutput, copy renderW x renderH to imgHdrInput)
                if (reconstructMode != ReconstructMode::Raw) {
                    transitionImage(cmdBuf, imgHdrOutput.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    transitionImage(cmdBuf, imgHdrInput.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    VkImageCopy cp{};
                    cp.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    cp.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    cp.extent = {renderW, renderH, 1};
                    vk.vkCmdCopyImage(cmdBuf, imgHdrOutput.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                      imgHdrInput.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &cp);
                    transitionImage(cmdBuf, imgHdrOutput.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                                    VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                    transitionImage(cmdBuf, imgHdrInput.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                }
                GpuImage* srInputs[4] = {&imgHdrInput, &gDepth, &gMotionVec, &gReactiveMask};
                VkImageMemoryBarrier preBarriers[4]{};
                for (int i = 0; i < 4; ++i) {
                    preBarriers[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                    preBarriers[i].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
                    preBarriers[i].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    preBarriers[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    preBarriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    preBarriers[i].image = srInputs[i]->image;
                    preBarriers[i].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                    preBarriers[i].srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
                    preBarriers[i].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                    srInputs[i]->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                }
                vk.vkCmdPipelineBarrier(cmdBuf, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                                        0, nullptr, 0, nullptr, 4, preBarriers);
                Vec3 r, u, f;
                cam.getBasis(r, u, f);
                float fovRad = cam.fovDeg * 3.14159265f / 180.0f;
                float aspect = float(displayW) / float(displayH);
                auto mkRes = [](const GpuImage& g) {
                    StreamlineBridge::VkResDesc d{};
                    d.image = g.image; d.view = g.view; d.mem = g.memory;
                    d.format = g.format; d.width = g.width; d.height = g.height;
                    return d;
                };
                bool srOk = sl.evaluateDlssSR(
                    cmdBuf, upscalerPreset,
                    mkRes(imgHdrInput), mkRes(imgHdrOutput), mkRes(gDepth), mkRes(gMotionVec), mkRes(gReactiveMask),
                    cam.position, r, u, f, fovRad, aspect, jx, jy, currVP, prevVPForSl,
                    resetHist || dlssResetPending || frameIndex == 0
                );
                VkImageMemoryBarrier postBarriers[4]{};
                for (int i = 0; i < 4; ++i) {
                    postBarriers[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                    postBarriers[i].oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    postBarriers[i].newLayout = VK_IMAGE_LAYOUT_GENERAL;
                    postBarriers[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    postBarriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    postBarriers[i].image = srInputs[i]->image;
                    postBarriers[i].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                    postBarriers[i].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
                    postBarriers[i].dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
                    srInputs[i]->layout = VK_IMAGE_LAYOUT_GENERAL;
                }
                vk.vkCmdPipelineBarrier(cmdBuf, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                                        0, nullptr, 0, nullptr, 4, postBarriers);
                vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
                computeBarrier();
                if (srOk) slConstantsSetThisFrame = true;
                if (!srOk && uboBuf.mapped) {
                    auto* uboPtr = static_cast<SceneUBO*>(uboBuf.mapped);
                    int mf = int(uboPtr->skyHorizon_reflStr.z + 0.5f) & ~8;
                    uboPtr->skyHorizon_reflStr.z = float(mf);
                }
            } else if ((effUp == UpscalerMode::Fsr && upscaler.isFsrAvailable()) ||
                       (effUp == UpscalerMode::XeSS && upscaler.isXessAvailable())) {
                // Ensure distinct input/output images (when denoiser wrote into imgHdrOutput, copy renderW x renderH into imgHdrInput)
                if (reconstructMode != ReconstructMode::Raw) {
                    transitionImage(cmdBuf, imgHdrOutput.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    transitionImage(cmdBuf, imgHdrInput.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    VkImageCopy cp{};
                    cp.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    cp.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    cp.extent = {renderW, renderH, 1};
                    vk.vkCmdCopyImage(cmdBuf, imgHdrOutput.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                      imgHdrInput.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &cp);
                    transitionImage(cmdBuf, imgHdrOutput.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                                    VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                    transitionImage(cmdBuf, imgHdrInput.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                }
                auto mkUpImg = [](const GpuImage& g) {
                    UpscalerBridge::VkImageDesc d{};
                    d.image = g.image; d.view = g.view; d.format = g.format;
                    d.width = g.width; d.height = g.height;
                    d.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
                    return d;
                };
                bool upOk = false;
                if (effUp == UpscalerMode::Fsr) {
                    float fovRad = cam.fovDeg * 3.14159265f / 180.0f;
                    float frameMs = (gpuTimingsValid && gpuMsTotal > 0.1f) ? gpuMsTotal : 16.67f;
                    upOk = upscaler.dispatchFsr(
                        cmdBuf,
                        mkUpImg(imgHdrInput), mkUpImg(imgHdrOutput),
                        mkUpImg(gDepth), mkUpImg(gMotionVec), mkUpImg(gReactiveMask),
                        renderW, renderH, displayW, displayH,
                        jx, jy, frameMs, resetHist || dlssResetPending || frameIndex == 0, fovRad
                    );
                } else {
                    // Intel XeSS Vulkan requires input images in SHADER_READ_ONLY_OPTIMAL and output in GENERAL
                    GpuImage* xInputs[4] = {&imgHdrInput, &gDepth, &gMotionVec, &gReactiveMask};
                    for (GpuImage* img : xInputs) {
                        transitionImage(cmdBuf, img->image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                        VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                    }
                    upOk = upscaler.dispatchXess(
                        cmdBuf,
                        mkUpImg(imgHdrInput), mkUpImg(imgHdrOutput),
                        mkUpImg(gDepth), mkUpImg(gMotionVec), mkUpImg(gReactiveMask),
                        renderW, renderH, displayW, displayH,
                        upscalerPreset, jx, jy, resetHist || dlssResetPending || frameIndex == 0
                    );
                    for (GpuImage* img : xInputs) {
                        transitionImage(cmdBuf, img->image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                                        VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT,
                                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                    }
                }
                vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
                computeBarrier();
                if (!upOk && uboBuf.mapped) {
                    auto* uboPtr = static_cast<SceneUBO*>(uboBuf.mapped);
                    int mf = int(uboPtr->skyHorizon_reflStr.z + 0.5f) & ~8;
                    uboPtr->skyHorizon_reflStr.z = float(mf);
                }
            } else if (effUp == UpscalerMode::Taa && pipeTaa) {
                vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeTaa);
                vk.vkCmdDispatch(cmdBuf, rgx, rgy, 1);
                computeBarrier();
                taaResetPending = false;
            }
        }
        prevJitterX = jx;
        prevJitterY = jy;
        writeTs(3);

        // Pass 5.5: Compute Auto-Exposure (skipped completely when autoExposure == false)
        if (pipeAutoExp && colorGrading.autoExposure) {
            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeAutoExp);
            vk.vkCmdDispatch(cmdBuf, 1, 1, 1);
            computeBarrier();
        } else {
            gpuMsAutoExp = 0.0f;
        }
        writeTs(4);

        // Pass 6: Mini-ReShade Tone Mapping + 3D LUT + Direct Vulkan HUD Overlay
        vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipePost);
        vk.vkCmdDispatch(cmdBuf, dgx, dgy, 1);
        if (curDebugMode == 0) runAddonStage(RS_STAGE_POST_TONEMAP);

        // Pass 6.5: Experimental Frame Warp / Latewarp (strictly skipped when debugMode != 0)
        if (curDebugMode == 0 && latency.isLatewarpShaderActive(latencyMode) && pipeLatewarp) {
            transitionImage(cmdBuf, imgFinal.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                            VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            transitionImage(cmdBuf, imgPreWarp.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            VkImageCopy cp{};
            cp.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            cp.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            cp.extent = {displayW, displayH, 1};
            vk.vkCmdCopyImage(cmdBuf, imgFinal.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                              imgPreWarp.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &cp);
            transitionImage(cmdBuf, imgFinal.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                            VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            transitionImage(cmdBuf, imgPreWarp.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLatewarp);
            vk.vkCmdDispatch(cmdBuf, dgx, dgy, 1);
            computeBarrier();
        }

        runAddonStage(RS_STAGE_PRE_IMGUI);
        writeTs(5);

        transitionImage(cmdBuf, imgFinal.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        imgFinal.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

        if (captureReadback) {
            VkBufferImageCopy reg{};
            reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            reg.imageExtent = {displayW, displayH, 1};
            vk.vkCmdCopyImageToBuffer(cmdBuf, imgFinal.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                      readbackBuf.buffer, 1, &reg);
        }

        // Layer 3: Frame Generation (PrepareV2 dispatch for AMD FSR FG; DLSS-G HUDLess tagging runs after imgFinal returns to GENERAL)
        if (!headlessMode && curDebugMode == 0) {
            FrameGenMode effFg = effectiveFrameGenMode();
            if (effFg == FrameGenMode::FsrFg && fg.isFsrFgAvailable()) {
                Vec3 r, u, f;
                cam.getBasis(r, u, f);
                float fovRad = cam.fovDeg * 3.14159265f / 180.0f;
                auto mkFgRes = [](const GpuImage& g, VkImageUsageFlags extraUsage = 0) {
                    FgBridge::VkImageDesc d{};
                    d.image = g.image; d.format = g.format; d.width = g.width; d.height = g.height;
                    d.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | extraUsage;
                    return d;
                };
                float frameMs = (gpuTimingsValid && gpuMsTotal > 0.1f) ? gpuMsTotal : 16.67f;
                fg.dispatchFsrFgPrepare(cmdBuf, true,
                                        mkFgRes(imgFinal, VK_IMAGE_USAGE_TRANSFER_SRC_BIT),
                                        mkFgRes(gDepth), mkFgRes(gMotionVec),
                                        renderW, renderH, displayW, displayH,
                                        jx, jy, frameMs, resetHist || frameIndex == 0,
                                        fovRad, cam.position, r, u, f);
            }
        }

#ifdef _WIN32
        if (swapchain) {
            VkImage swImg = swapImages[imgIdx];
            transitionImage(cmdBuf, swImg, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            0, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            blit.srcOffsets[1] = {int32_t(displayW), int32_t(displayH), 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            blit.dstOffsets[1] = {int32_t(swapExtent.width), int32_t(swapExtent.height), 1};
            vk.vkCmdBlitImage(cmdBuf, imgFinal.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                              swImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
#ifdef AETHER_ENABLE_IMGUI
            if (drawImGui && imguiInitialized && imgIdx < swapFramebuffers.size()) {
                // Single final VkRenderPass (loadOp = LOAD) for Dear ImGui — completely skipped when closed (0 FPS loss!)
                transitionImage(cmdBuf, swImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
                VkRenderPassBeginInfo rpbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
                rpbi.renderPass = imguiRenderPass;
                rpbi.framebuffer = swapFramebuffers[imgIdx];
                rpbi.renderArea.offset = {0, 0};
                rpbi.renderArea.extent = swapExtent;
                vk.vkCmdBeginRenderPass(cmdBuf, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
                if (ImDrawData* dd = ImGui::GetDrawData()) {
                    ImGui_ImplVulkan_RenderDrawData(dd, cmdBuf);
                }
                vk.vkCmdEndRenderPass(cmdBuf); // finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
            } else
#endif
            {
                transitionImage(cmdBuf, swImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                                VK_ACCESS_TRANSFER_WRITE_BIT, 0,
                                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
            }
        }
#endif

        transitionImage(cmdBuf, imgFinal.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        imgFinal.layout = VK_IMAGE_LAYOUT_GENERAL;
        // Tag DLSS-G eValidUntilPresent resources AFTER imgFinal returns to GENERAL so Present-time layout matches 1:1
        if (!headlessMode && curDebugMode == 0 && effectiveFrameGenMode() == FrameGenMode::DlssG && sl.isDlssGActive()) {
            Vec3 r, u, f;
            cam.getBasis(r, u, f);
            float fovRad = cam.fovDeg * 3.14159265f / 180.0f;
            float aspect = float(displayW) / float(displayH);
            auto mkSlRes = [](const GpuImage& g) {
                StreamlineBridge::VkResDesc d{};
                d.image = g.image; d.view = g.view; d.mem = g.memory;
                d.format = g.format; d.width = g.width; d.height = g.height;
                return d;
            };
            sl.tagFrameForDlssG(cmdBuf, slConstantsSetThisFrame,
                                mkSlRes(imgFinal), VK_IMAGE_LAYOUT_GENERAL,
                                mkSlRes(gDepth), mkSlRes(gMotionVec),
                                cam.position, r, u, f, fovRad, aspect, jx, jy,
                                currVP, prevVPForSl, resetHist || frameIndex == 0);
        }
        vk.vkEndCommandBuffer(cmdBuf);

        // Late-latch fresh mouse pose right before vkQueueSubmit for Reflex 2 / Frame Warp (latewarp.comp)
        lastLatewarpDeg = 0.0f;
        if (curDebugMode == 0 && latency.isLatewarpShaderActive(latencyMode) && pipeLatewarp && uboBuf.mapped) {
            Mat4 reproj{};
            reproj.m[0] = reproj.m[5] = reproj.m[10] = reproj.m[15] = 1.0f;
#ifdef _WIN32
            if (!headlessMode && nativeHwnd && latewarpMouseCaptured) {
                RECT cr{};
                if (GetClientRect(nativeHwnd, &cr) && (cr.right - cr.left) > 16 && (cr.bottom - cr.top) > 16) {
                    POINT c{(cr.right - cr.left) / 2, (cr.bottom - cr.top) / 2};
                    POINT cur{};
                    if (GetCursorPos(&cur) && ScreenToClient(nativeHwnd, &cur)) {
                        float dYaw = std::clamp(float(cur.x - c.x) * latewarpMouseSens, -0.12f, 0.12f);
                        float dPitch = std::clamp(-float(cur.y - c.y) * latewarpMouseSens, -0.12f, 0.12f);
                        if (std::abs(dYaw) > 1e-5f || std::abs(dPitch) > 1e-5f) {
                            CameraDef freshCam = cam;
                            freshCam.yaw += dYaw;
                            freshCam.pitch = std::clamp(freshCam.pitch + dPitch, -1.53f, 1.53f);
                            Vec3 fr, fu, ff;
                            freshCam.getBasis(fr, fu, ff);
                            float tanHalfFov = std::tan(freshCam.fovDeg * 0.5f * 3.14159265f / 180.0f);
                            float aspect = float(displayW) / float(displayH);
                            Mat4 freshVP = Mat4::lookAtPerspective(freshCam.position, fr, fu, ff, tanHalfFov, aspect);
                            reproj = Mat4::mul(currVP, Mat4::inverse(freshVP));
                            lastLatewarpDeg = std::sqrt(dYaw * dYaw + dPitch * dPitch) * (180.0f / 3.14159265f);
                        }
                    }
                }
            }
#endif
            std::memcpy(static_cast<uint8_t*>(uboBuf.mapped) + offsetof(SceneUBO, latewarpReproj),
                        &reproj, sizeof(Mat4));
        }

        sl.markRenderSubmitStart();
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmdBuf;
#ifdef _WIN32
        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        VkSemaphore imgRenderDone = (swapchain && imgIdx < semRenderDone.size()) ? semRenderDone[imgIdx] : VK_NULL_HANDLE;
        if (swapchain && imgRenderDone != VK_NULL_HANDLE) {
            si.waitSemaphoreCount = 1;
            si.pWaitSemaphores = &semImageAvail;
            si.pWaitDstStageMask = &waitStage;
            si.signalSemaphoreCount = 1;
            si.pSignalSemaphores = &imgRenderDone;
        }
#endif
        VkResult subRes = vk.vkQueueSubmit(queue, 1, &si, renderFence);
        sl.markRenderSubmitEnd();
        if (subRes != VK_SUCCESS) {
            std::cerr << "[RaySeed] vkQueueSubmit failed: VkResult=" << int(subRes) << "\n";
            if (subRes == VK_ERROR_DEVICE_LOST) {
                deviceLost = true;
            }
#ifdef _WIN32
            else {
                swapchainNeedsRecreate = true;
            }
#endif
            return false;
        }
        fenceInFlight = true;

#ifdef _WIN32
        if (swapchain && imgRenderDone != VK_NULL_HANDLE) {
            sl.markPresentStart();
            VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
            pi.waitSemaphoreCount = 1;
            pi.pWaitSemaphores = &imgRenderDone;
            pi.swapchainCount = 1;
            pi.pSwapchains = &swapchain;
            pi.pImageIndices = &imgIdx;
            VkResult presRes = fg.isFsrSwapchainActive()
                             ? fg.vkQueuePresent(queue, &pi)
                             : vk.vkQueuePresentKHR(queue, &pi);
            if (presRes == VK_ERROR_DEVICE_LOST) {
                deviceLost = true;
                sl.markPresentEnd();
                return false;
            }
            if (presRes == VK_ERROR_OUT_OF_DATE_KHR || presRes == VK_SUBOPTIMAL_KHR) {
                swapchainNeedsRecreate = true;
            }
            sl.markPresentEnd();
        }
#endif
        if (captureReadback) {
            VkResult wr = vk.vkWaitForFences(device, 1, &renderFence, VK_TRUE, UINT64_MAX);
            if (wr == VK_ERROR_DEVICE_LOST) {
                deviceLost = true;
                return false;
            }
            if (wr != VK_SUCCESS) return false;
            fenceInFlight = false;
        }

        pingPong = 1 - pingPong;
        frameIndex++;
        if (dlssFallbackOccurred && (renderW != displayW || renderH != displayH)) {
            syncRenderResolution(false);
        }
        return true;
    }

    std::vector<uint8_t> encodeBmpFromReadback() const {
        const uint8_t* rgba = static_cast<const uint8_t*>(readbackBuf.mapped);
        uint32_t rowStride = ((displayW * 3 + 3) & ~3u);
        uint32_t imgSize = rowStride * displayH;
        uint32_t fileSize = 54 + imgSize;
        std::vector<uint8_t> bmp(fileSize, 0);

        bmp[0] = 'B'; bmp[1] = 'M';
        auto put32 = [&](size_t off, uint32_t v) {
            bmp[off] = v & 0xFF; bmp[off + 1] = (v >> 8) & 0xFF;
            bmp[off + 2] = (v >> 16) & 0xFF; bmp[off + 3] = (v >> 24) & 0xFF;
        };
        auto put16 = [&](size_t off, uint16_t v) {
            bmp[off] = v & 0xFF; bmp[off + 1] = (v >> 8) & 0xFF;
        };
        put32(2, fileSize); put32(10, 54); put32(14, 40);
        put32(18, displayW); put32(22, displayH);
        put16(26, 1); put16(28, 24); put32(34, imgSize);

        for (uint32_t y = 0; y < displayH; ++y) {
            uint32_t srcY = displayH - 1 - y;
            uint8_t* dstRow = bmp.data() + 54 + y * rowStride;
            const uint8_t* srcRow = rgba + srcY * displayW * 4;
            for (uint32_t x = 0; x < displayW; ++x) {
                dstRow[x * 3 + 0] = srcRow[x * 4 + 2];
                dstRow[x * 3 + 1] = srcRow[x * 4 + 1];
                dstRow[x * 3 + 2] = srcRow[x * 4 + 0];
            }
        }
        return bmp;
    }

    void shutdown() {
        if (!device) return;
        vk.vkDeviceWaitIdle(device);
        // Shutdown Streamline, NRD, Upscaler, and FG swapchain strictly BEFORE vkDestroyDevice
#ifdef _WIN32
        if (fg.isFsrSwapchainActive()) {
            destroySwapchainViewsAndFramebuffers();
            fg.destroyFsrSwapchain(swapchain);
        }
#endif
        sl.shutdown();
        nrd.shutdown();
        upscaler.shutdown();
        fg.shutdown();
        latency.shutdown();

        if (pipeGBuffer) vk.vkDestroyPipeline(device, pipeGBuffer, nullptr);
        if (pipeRasterGBuffer) vk.vkDestroyPipeline(device, pipeRasterGBuffer, nullptr);
        if (pipeRasterResolve) vk.vkDestroyPipeline(device, pipeRasterResolve, nullptr);
        if (pipePathTrace) vk.vkDestroyPipeline(device, pipePathTrace, nullptr);
#if defined(_WIN32) && defined(AETHER_ENABLE_IMGUI)
        shutdownImGui();
#endif
        if (pipePtDenoise) vk.vkDestroyPipeline(device, pipePtDenoise, nullptr);
        if (pipeNrdComposite) vk.vkDestroyPipeline(device, pipeNrdComposite, nullptr);
        if (pipeAutoExp) vk.vkDestroyPipeline(device, pipeAutoExp, nullptr);
        if (pipeTaa) vk.vkDestroyPipeline(device, pipeTaa, nullptr);
        if (pipePost) vk.vkDestroyPipeline(device, pipePost, nullptr);
        if (pipeLatewarp) vk.vkDestroyPipeline(device, pipeLatewarp, nullptr);
        if (descPool) vk.vkDestroyDescriptorPool(device, descPool, nullptr);
        if (pipeLayout) vk.vkDestroyPipelineLayout(device, pipeLayout, nullptr);
        if (descLayout) vk.vkDestroyDescriptorSetLayout(device, descLayout, nullptr);
        if (hdriSampler) vk.vkDestroySampler(device, hdriSampler, nullptr);
        if (pbrSampler) vk.vkDestroySampler(device, pbrSampler, nullptr);
        if (lutSampler) vk.vkDestroySampler(device, lutSampler, nullptr);

        destroyImage(imgLut3D);
        destroyImage(imgHdri);
        destroyImage(imgPbrAlbedo);
        destroyImage(imgPbrNormal);
        destroyImage(imgPbrRough);
        destroyRenderResTargets();
        destroyImage(imgHdrOutput);
        destroyImage(imgHud);
        destroyImage(imgFinal);
        destroyImage(imgPreWarp);

        destroyBuffer(uboBuf);
        destroyImage(imgBindlessWhite);
        for (auto& bt : bindlessTextures) destroyImage(bt);
        bindlessTextures.clear();
        destroyBuffer(objBuf);
        destroyBuffer(matBuf);
        destroyBuffer(lightBuf);
        destroyBuffer(bvhBuf);
        if (hwRtSupported) rtAccel.shutdown();
        destroyBuffer(readbackBuf);
        destroyBuffer(hudStagingBuf);
        destroyBuffer(autoExpBuf);
        destroyBuffer(objMotionBuf);
        destroyBuffer(swMeshVertBuf);
        destroyBuffer(swMeshNormalBuf);
        destroyBuffer(swMeshUvBuf);
        destroyBuffer(swMeshIndexBuf);
#ifdef _WIN32
        destroySwapchainViewsAndFramebuffers();
        if (imguiRenderPass) vk.vkDestroyRenderPass(device, imguiRenderPass, nullptr);
        if (swapchain) vk.vkDestroySwapchainKHR(device, swapchain, nullptr);
        if (semImageAvail) vk.vkDestroySemaphore(device, semImageAvail, nullptr);
        if (surface) vk.vkDestroySurfaceKHR(instance, surface, nullptr);
#endif
        if (tsQueryPool && vk.vkDestroyQueryPool) {
            vk.vkDestroyQueryPool(device, tsQueryPool, nullptr);
            tsQueryPool = VK_NULL_HANDLE;
        }
        if (pipelineCache && vk.vkDestroyPipelineCache) {
            if (vk.vkGetPipelineCacheData) {
                size_t csz = 0;
                if (vk.vkGetPipelineCacheData(device, pipelineCache, &csz, nullptr) == VK_SUCCESS && csz > 0) {
                    std::vector<uint8_t> cdata(csz);
                    if (vk.vkGetPipelineCacheData(device, pipelineCache, &csz, cdata.data()) == VK_SUCCESS) {
                        std::error_code ec;
                        std::filesystem::create_directories("engine/build", ec);
                        std::ofstream cf("engine/build/pipeline_cache.bin", std::ios::binary);
                        if (cf.is_open()) cf.write(reinterpret_cast<const char*>(cdata.data()), std::streamsize(csz));
                    }
                }
            }
            vk.vkDestroyPipelineCache(device, pipelineCache, nullptr);
            pipelineCache = VK_NULL_HANDLE;
        }
        if (renderFence) vk.vkDestroyFence(device, renderFence, nullptr);
        if (cmdPool) vk.vkDestroyCommandPool(device, cmdPool, nullptr);
        vk.vkDestroyDevice(device, nullptr);
        vk.vkDestroyInstance(instance, nullptr);
        vk.unloadLibrary();
        device = VK_NULL_HANDLE;
    }

private:
    uint32_t lastObjCount = 0;
    uint32_t lastLightCount = 0;
};

} // namespace aether
