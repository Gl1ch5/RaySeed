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
#if defined(_WIN32) && defined(AETHER_ENABLE_IMGUI)
  #ifndef IMGUI_IMPL_VULKAN_NO_PROTOTYPES
    #define IMGUI_IMPL_VULKAN_NO_PROTOTYPES
  #endif
  #include "imgui.h"
  #include "backends/imgui_impl_win32.h"
  #include "backends/imgui_impl_vulkan.h"
#endif
#include <functional>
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
};

struct GpuBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceSize size = 0;
};

struct RendererInitOptions {
    bool forceSwBvh = false;
    bool enableValidation = false;
    bool headless = false;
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
    bool taaResetPending = true;
    bool headlessMode = false;
    bool extAntiLag2Enabled = false;
    bool extNvLowLatency2Enabled = false;
    UpscalerMode upscalerMode = UpscalerMode::Taa;
    UpscalerPreset upscalerPreset = UpscalerPreset::NativeAA;
    FrameGenMode frameGenMode = FrameGenMode::Off;
    int frameGenMult = 2;
    LatencyMode latencyMode = LatencyMode::Off;
    bool validationEnabled = false;

    // Buffers
    GpuBuffer uboBuf;
    GpuBuffer objBuf;
    GpuBuffer matBuf;
    GpuBuffer lightBuf;
    GpuBuffer bvhBuf;
    GpuBuffer giProbeBuf; // Baked Multi-Bounce Path-Traced L1 SH GI Probe Volume (16x8x16 = 2048 probes, 128 KB)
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
    GpuImage imgHistRefl[2];
    GpuImage imgTaaHist[2];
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
    int ptSpp = 1;
    int ptBounces = 2;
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
    VkPipeline pipePathTrace = VK_NULL_HANDLE;
    VkPipeline pipeGiBake = VK_NULL_HANDLE;
    VkPipeline pipeLmBake = VK_NULL_HANDLE;
    VkPipeline pipeReflBake = VK_NULL_HANDLE;
    VkPipeline pipeHybrid = VK_NULL_HANDLE;

    // Low-Spec Baked Path Tracing + Hybrid Real-Time State
    RenderPipelineMode renderPipelineMode = RenderPipelineMode::Hybrid;
    bool hybridSsr = true;
    bool hybridSsao = true;
    bool hybridSoftSun = true;
    bool hybridCasSharpen = true;
    bool hybridRasterGBuffer = true;

    struct alignas(16) RasterVertex {
        Vec4 pos_matId;
        Vec4 nrm_objId;
        Vec4 uv_flags;
    };
    GpuImage gRasterZ;
    GpuImage gLightmapUv;
    GpuImage imgLightmap;
    GpuImage imgReflAtlas;
    GpuImage imgLmChartId;
    VkSampler atlasSampler = VK_NULL_HANDLE;
    GpuBuffer lmChartBuf;
    GpuBuffer reflProbeBuf;
    uint32_t lmChartCount = 0;
    uint32_t reflProbeCount = 0;
    int lmBakeRaysPerTexel = 16;
    bool lmBakedValid = false;
    bool reflBakedValid = false;
    VkRenderPass rasterRenderPass = VK_NULL_HANDLE;
    VkFramebuffer rasterFramebuffer = VK_NULL_HANDLE;
    VkPipeline pipeGBufferRaster = VK_NULL_HANDLE;
    GpuBuffer rasterVertBuf;
    GpuBuffer rasterIdxBuf;
    uint32_t rasterIndexCount = 0;
    Vec3 giGridMin{-16.0f, -0.5f, -16.0f};
    Vec3 giGridStep{2.1333f, 1.4f, 2.1333f};
    int giBakePassesDone = 0;
    int giBakeTargetPasses = 16;
    int giBakeRaysPerProbe = 64;
    bool giBakedValid = false;
    bool giAutoBakePending = true;
    bool giSaveAfterBake = false;
    uint64_t giBakedSceneHash = 0;
    std::string giCachePath;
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
        if (mapIt) {
            vk.vkMapMemory(device, buf.memory, 0, sz, 0, &buf.mapped);
        }
        return true;
    }

    void destroyBuffer(GpuBuffer& buf) {
        if (buf.mapped) { vk.vkUnmapMemory(device, buf.memory); buf.mapped = nullptr; }
        if (buf.buffer) { vk.vkDestroyBuffer(device, buf.buffer, nullptr); buf.buffer = VK_NULL_HANDLE; }
        if (buf.memory) { vk.vkFreeMemory(device, buf.memory, nullptr); buf.memory = VK_NULL_HANDLE; }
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
        return true;
    }

    bool createStorageImage(GpuImage& img, uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags extra = 0) {
        return createImage2D(img, w, h, fmt, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | extra);
    }

    void destroyImage(GpuImage& img) {
        if (img.view) { vk.vkDestroyImageView(device, img.view, nullptr); img.view = VK_NULL_HANDLE; }
        if (img.image) { vk.vkDestroyImage(device, img.image, nullptr); img.image = VK_NULL_HANDLE; }
        if (img.memory) { vk.vkFreeMemory(device, img.memory, nullptr); img.memory = VK_NULL_HANDLE; }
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

    bool loadPbrPack(const std::string& path = "engine/assets/pbr/pbr_pack.bin") {
        uint32_t layers = 5, baseSize = 4, mips = 1;
        std::vector<uint8_t> raw;
        std::ifstream f(path, std::ios::binary);
        bool okFile = false;
        if (f.is_open()) {
            char magic[4] = {};
            uint32_t ver = 0;
            f.read(magic, 4);
            f.read(reinterpret_cast<char*>(&ver), 4);
            f.read(reinterpret_cast<char*>(&layers), 4);
            f.read(reinterpret_cast<char*>(&baseSize), 4);
            f.read(reinterpret_cast<char*>(&mips), 4);
            if (f.good() && std::memcmp(magic, "APBR", 4) == 0 && ver == 1 &&
                layers >= 5 && layers <= 64 && baseSize >= 4 && baseSize <= 4096 && mips >= 1 && mips <= 13) {
                size_t perLayerBytes = 0;
                for (uint32_t m = 0; m < mips; ++m) {
                    uint32_t sz = std::max(1u, baseSize >> m);
                    perLayerBytes += size_t(sz) * sz * 4;
                }
                size_t expectedBytes = 3 * size_t(layers) * perLayerBytes;
                std::streamoff cur = f.tellg();
                f.seekg(0, std::ios::end);
                std::streamoff endPos = f.tellg();
                size_t total = (endPos >= cur) ? size_t(endPos - cur) : 0;
                if (expectedBytes > 0 && total >= expectedBytes) {
                    f.seekg(cur);
                    raw.resize(expectedBytes);
                    f.read(reinterpret_cast<char*>(raw.data()), std::streamsize(expectedBytes));
                    if (f.gcount() == std::streamsize(expectedBytes)) {
                        okFile = true;
                        std::cout << "[RaySeed PBR] Loaded Poly Haven PBR pack: " << path
                                  << " (v" << ver << ", " << layers << " materials, " << baseSize << "x" << baseSize
                                  << ", " << mips << " mip LODs)\n";
                    }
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

    void createDepthImage(GpuImage& img, uint32_t w, uint32_t h) {
        destroyImage(img);
        img.width = w; img.height = h; img.format = VK_FORMAT_D32_SFLOAT;
        VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_D32_SFLOAT;
        ici.extent = {w, h, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        vk.vkCreateImage(device, &ici, nullptr, &img.image);

        VkMemoryRequirements mr{};
        vk.vkGetImageMemoryRequirements(device, img.image, &mr);
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        vk.vkAllocateMemory(device, &mai, nullptr, &img.memory);
        vk.vkBindImageMemory(device, img.image, img.memory, 0);

        VkImageViewCreateInfo ivci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        ivci.image = img.image;
        ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format = VK_FORMAT_D32_SFLOAT;
        ivci.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        vk.vkCreateImageView(device, &ivci, nullptr, &img.view);
        img.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    }

    void ensureRasterRenderPass() {
        if (rasterRenderPass != VK_NULL_HANDLE) return;
        VkFormat colorFmts[7] = {
            VK_FORMAT_R16G16B16A16_SFLOAT, // 0: gAlbedoMetal
            VK_FORMAT_R16G16B16A16_SFLOAT, // 1: gNormalRough
            VK_FORMAT_R32G32B32A32_SFLOAT, // 2: gWorldPosDepth
            VK_FORMAT_R16G16B16A16_SFLOAT, // 3: gEmissiveCoat
            VK_FORMAT_R32_SFLOAT,          // 4: gDepth
            VK_FORMAT_R16G16_SFLOAT,       // 5: gMotionVec
            VK_FORMAT_R16G16B16A16_SFLOAT  // 6: gLightmapUv (xy=lmUV, z=hasLm, w=objId)
        };
        VkAttachmentDescription atts[8]{};
        VkAttachmentReference colorRefs[7]{};
        for (int i = 0; i < 7; ++i) {
            atts[i].format = colorFmts[i];
            atts[i].samples = VK_SAMPLE_COUNT_1_BIT;
            atts[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            atts[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            atts[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            atts[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            atts[i].initialLayout = VK_IMAGE_LAYOUT_GENERAL;
            atts[i].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
            colorRefs[i] = {uint32_t(i), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        }
        atts[7].format = VK_FORMAT_D32_SFLOAT;
        atts[7].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[7].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[7].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[7].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        atts[7].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[7].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[7].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference depthRef{7, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 7;
        sub.pColorAttachments = colorRefs;
        sub.pDepthStencilAttachment = &depthRef;

        VkSubpassDependency dep{};
        dep.srcSubpass = VK_SUBPASS_EXTERNAL;
        dep.dstSubpass = 0;
        dep.srcStageMask = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dep.srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rpci.attachmentCount = 8;
        rpci.pAttachments = atts;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &sub;
        rpci.dependencyCount = 1;
        rpci.pDependencies = &dep;
        vk.vkCreateRenderPass(device, &rpci, nullptr, &rasterRenderPass);
    }

    void recreateRasterFramebuffer() {
        if (rasterFramebuffer) {
            vk.vkDestroyFramebuffer(device, rasterFramebuffer, nullptr);
            rasterFramebuffer = VK_NULL_HANDLE;
        }
        ensureRasterRenderPass();
        if (!rasterRenderPass || !gRasterZ.view || !gLightmapUv.view) return;
        VkImageView views[8] = {
            gAlbedoMetal.view, gNormalRough.view, gWorldPosDepth.view,
            gEmissiveCoat.view, gDepth.view, gMotionVec.view, gLightmapUv.view, gRasterZ.view
        };
        VkFramebufferCreateInfo fbci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fbci.renderPass = rasterRenderPass;
        fbci.attachmentCount = 8;
        fbci.pAttachments = views;
        fbci.width = renderW;
        fbci.height = renderH;
        fbci.layers = 1;
        vk.vkCreateFramebuffer(device, &fbci, nullptr, &rasterFramebuffer);
    }

    bool loadRasterGBufferPipeline(const std::string& vertPath, const std::string& fragPath) {
        ensureRasterRenderPass();
        if (!rasterRenderPass || !vk.vkCreateGraphicsPipelines) return false;
        auto loadMod = [&](const std::string& path) -> VkShaderModule {
            std::ifstream f(path, std::ios::binary | std::ios::ate);
            if (!f.is_open()) return VK_NULL_HANDLE;
            size_t sz = size_t(f.tellg());
            if (sz < 4) return VK_NULL_HANDLE;
            std::vector<uint32_t> code((sz + 3) / 4);
            f.seekg(0);
            f.read(reinterpret_cast<char*>(code.data()), std::streamsize(sz));
            VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            smci.codeSize = sz;
            smci.pCode = code.data();
            VkShaderModule mod = VK_NULL_HANDLE;
            vk.vkCreateShaderModule(device, &smci, nullptr, &mod);
            return mod;
        };
        VkShaderModule vMod = loadMod(vertPath);
        VkShaderModule fMod = loadMod(fragPath);
        if (!vMod || !fMod) {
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

        VkVertexInputBindingDescription vBind{0, sizeof(RasterVertex), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription vAttrs[3] = {
            {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 32}
        };
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &vBind;
        vi.vertexAttributeDescriptionCount = 3;
        vi.pVertexAttributeDescriptions = vAttrs;

        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;

        VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        ds.dynamicStateCount = 2;
        ds.pDynamicStates = dynStates;

        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo dss{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        dss.depthTestEnable = VK_TRUE;
        dss.depthWriteEnable = VK_TRUE;
        dss.depthCompareOp = VK_COMPARE_OP_LESS;

        VkPipelineColorBlendAttachmentState cbAtts[7]{};
        for (int i = 0; i < 7; ++i) {
            cbAtts[i].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                       VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 7;
        cb.pAttachments = cbAtts;

        VkGraphicsPipelineCreateInfo gpci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gpci.stageCount = 2;
        gpci.pStages = stages;
        gpci.pVertexInputState = &vi;
        gpci.pInputAssemblyState = &ia;
        gpci.pViewportState = &vp;
        gpci.pRasterizationState = &rs;
        gpci.pMultisampleState = &ms;
        gpci.pDepthStencilState = &dss;
        gpci.pColorBlendState = &cb;
        gpci.pDynamicState = &ds;
        gpci.layout = pipeLayout;
        gpci.renderPass = rasterRenderPass;
        gpci.subpass = 0;

        VkPipeline newPipe = VK_NULL_HANDLE;
        VkResult res = vk.vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gpci, nullptr, &newPipe);
        vk.vkDestroyShaderModule(device, vMod, nullptr);
        vk.vkDestroyShaderModule(device, fMod, nullptr);
        if (res != VK_SUCCESS || !newPipe) return false;
        if (pipeGBufferRaster) vk.vkDestroyPipeline(device, pipeGBufferRaster, nullptr);
        pipeGBufferRaster = newPipe;
        return true;
    }

    void uploadImageBufferRaw(GpuImage& dstImg, const void* data, VkDeviceSize byteSize, uint32_t w, uint32_t h) {
        if (!dstImg.image || !data || byteSize == 0) return;
        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        GpuBuffer stg;
        if (!createBuffer(stg, byteSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, hostProps)) return;
        std::memcpy(stg.mapped, data, byteSize);

        vk.vkDeviceWaitIdle(device);
        VkCommandBuffer tmpCmd = VK_NULL_HANDLE;
        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = cmdPool;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 1;
        vk.vkAllocateCommandBuffers(device, &cai, &tmpCmd);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk.vkBeginCommandBuffer(tmpCmd, &bi);

        transitionImage(tmpCmd, dstImg.image, dstImg.layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        0, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {w, h, 1};
        vk.vkCmdCopyBufferToImage(tmpCmd, stg.buffer, dstImg.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        transitionImage(tmpCmd, dstImg.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        dstImg.layout = VK_IMAGE_LAYOUT_GENERAL;

        vk.vkEndCommandBuffer(tmpCmd);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &tmpCmd;
        vk.vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        vk.vkQueueWaitIdle(queue);
        vk.vkFreeCommandBuffers(device, cmdPool, 1, &tmpCmd);
        destroyBuffer(stg);
    }

    bool readbackImageBufferRaw(GpuImage& srcImg, std::vector<uint8_t>& outBytes, uint32_t w, uint32_t h, uint32_t bpp) {
        if (!srcImg.image) return false;
        VkDeviceSize byteSize = VkDeviceSize(w) * h * bpp;
        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        GpuBuffer stg;
        if (!createBuffer(stg, byteSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT, hostProps)) return false;

        vk.vkDeviceWaitIdle(device);
        VkCommandBuffer tmpCmd = VK_NULL_HANDLE;
        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = cmdPool;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 1;
        vk.vkAllocateCommandBuffers(device, &cai, &tmpCmd);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk.vkBeginCommandBuffer(tmpCmd, &bi);

        transitionImage(tmpCmd, srcImg.image, srcImg.layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {w, h, 1};
        vk.vkCmdCopyImageToBuffer(tmpCmd, srcImg.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stg.buffer, 1, &reg);
        transitionImage(tmpCmd, srcImg.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        srcImg.layout = VK_IMAGE_LAYOUT_GENERAL;

        vk.vkEndCommandBuffer(tmpCmd);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &tmpCmd;
        vk.vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        vk.vkQueueWaitIdle(queue);
        vk.vkFreeCommandBuffers(device, cmdPool, 1, &tmpCmd);

        outBytes.resize(size_t(byteSize));
        std::memcpy(outBytes.data(), stg.mapped, size_t(byteSize));
        destroyBuffer(stg);
        return true;
    }

    void buildReflProbes(const std::vector<GpuObject>& objs, const std::vector<GpuMaterial>& mats) {
        std::vector<GpuReflProbe> probes;
        probes.reserve(REFL_MAX_PROBES);

        // 1. Dedicated per-object 360° PT reflection probes for reflective / glossy objects
        struct Cand { uint32_t oi; float score; Vec3 center; Vec3 halfE; };
        std::vector<Cand> cands;
        for (uint32_t oi = 0; oi < objs.size(); ++oi) {
            const GpuObject& o = objs[oi];
            int mid = int(o.rot_matId.w + 0.5f);
            if (mid < 0 || mid >= int(mats.size())) continue;
            float met = mats[mid].albedo_metallic.w;
            float rgh = mats[mid].pbr_params.x;
            if (met > 0.25f || rgh < 0.45f) {
                Vec3 he(std::max(o.size_param.x, 0.25f), std::max(o.size_param.y, 0.25f), std::max(o.size_param.z, 0.25f));
                float vol = he.x * he.y * he.z;
                float glossScore = (1.0f - rgh) * 2.0f + met * 1.5f;
                cands.push_back({oi, glossScore * (1.0f + std::cbrt(vol)),
                                 Vec3(o.pos_type.x, o.pos_type.y, o.pos_type.z), he});
            }
        }
        std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.score > b.score; });

        // Reserve up to 12 dedicated per-object reflection tiles, leaving >= 4 for scene anchors
        size_t maxObjProbes = std::min<size_t>(cands.size(), REFL_MAX_PROBES - 4);
        for (size_t i = 0; i < maxObjProbes; ++i) {
            const auto& c = cands[i];
            GpuReflProbe pr{};
            float rad = std::max(std::max(c.halfE.x, c.halfE.y), c.halfE.z) + 6.0f;
            pr.pos_radius = Vec4(c.center, rad);
            pr.boxMin_objId = Vec4(c.center - Vec3(18.0f, 8.0f, 18.0f), float(c.oi));
            pr.boxMax_tile  = Vec4(c.center + Vec3(18.0f, 14.0f, 18.0f), float(probes.size()));
            probes.push_back(pr);
        }

        // 2. Scene-wide local reflection anchors (center + 4 quadrants) so every surface gets parallax-corrected PT reflections
        Vec3 gMin = giGridMin;
        Vec3 gMax = giGridMin + Vec3(giGridStep.x * float(GI_GRID_X - 1),
                                     giGridStep.y * float(GI_GRID_Y - 1),
                                     giGridStep.z * float(GI_GRID_Z - 1));
        Vec3 gCtr = (gMin + gMax) * 0.5f;
        Vec3 gExt = (gMax - gMin) * 0.5f;
        float anchorY = std::max(gMin.y + 1.8f, 1.8f);
        Vec3 anchors[5] = {
            Vec3(gCtr.x, anchorY, gCtr.z),
            Vec3(gCtr.x - gExt.x * 0.45f, anchorY, gCtr.z - gExt.z * 0.45f),
            Vec3(gCtr.x + gExt.x * 0.45f, anchorY, gCtr.z - gExt.z * 0.45f),
            Vec3(gCtr.x - gExt.x * 0.45f, anchorY, gCtr.z + gExt.z * 0.45f),
            Vec3(gCtr.x + gExt.x * 0.45f, anchorY, gCtr.z + gExt.z * 0.45f)
        };
        for (int a = 0; a < 5 && probes.size() < REFL_MAX_PROBES; ++a) {
            GpuReflProbe pr{};
            pr.pos_radius = Vec4(anchors[a], std::max(gExt.x, gExt.z) + 12.0f);
            pr.boxMin_objId = Vec4(gMin - Vec3(4.0f, 2.0f, 4.0f), -1.0f);
            pr.boxMax_tile  = Vec4(gMax + Vec3(4.0f, 8.0f, 4.0f), float(probes.size()));
            probes.push_back(pr);
        }

        reflProbeCount = uint32_t(probes.size());
        if (reflProbeBuf.mapped && !probes.empty()) {
            std::memcpy(reflProbeBuf.mapped, probes.data(), probes.size() * sizeof(GpuReflProbe));
        }
    }

    void rebuildRasterMesh(const Scene& scene, const std::vector<GpuObject>& objs, const EnvironmentDef& env) {
        std::vector<RasterVertex> verts;
        std::vector<uint32_t> indices;
        verts.reserve(objs.size() * 32 + 64);
        indices.reserve(objs.size() * 64 + 64);

        auto rotVec = [](const Vec3& v, const Vec3& e) -> Vec3 {
            float cx = std::cos(e.x), sx = std::sin(e.x);
            float cy = std::cos(e.y), sy = std::sin(e.y);
            float cz = std::cos(e.z), sz = std::sin(e.z);
            float r00 = cz * cy, r01 = cz * sy * sx - sz * cx, r02 = cz * sy * cx + sz * sx;
            float r10 = sz * cy, r11 = sz * sy * sx + cz * cx, r12 = sz * sy * cx - cz * sx;
            float r20 = -sy,     r21 = cy * sx,                r22 = cy * cx;
            return {r00 * v.x + r01 * v.y + r02 * v.z,
                    r10 * v.x + r11 * v.y + r12 * v.z,
                    r20 * v.x + r21 * v.y + r22 * v.z};
        };

        // ---- Pass A: Collect UV2 Lightmap Charts for all parametric objects + central ground ----
        struct ChartReq {
            GpuLmChart chart;
            float worldW;
            float worldH;
            int pxX = 0, pxY = 0, pxW = 4, pxH = 4;
            bool packed = false;
        };
        std::vector<ChartReq> reqs;
        reqs.reserve(objs.size() * 6 + 4);

        // Map (objId, subChart) -> index in reqs
        std::vector<int> boxChartIdx(objs.size() * 6, -1);
        std::vector<int> sphereChartIdx(objs.size(), -1);
        std::vector<int> cylChartIdx(objs.size() * 3, -1); // 0=side, 1=top, 2=bot
        int groundChartIdx = -1;

        static const Vec3 faceN[6] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        static const Vec3 faceU[6] = {{0,0,-1},{0,0,1},{1,0,0},{1,0,0},{1,0,0},{-1,0,0}};
        static const Vec3 faceV[6] = {{0,1,0},{0,1,0},{0,0,-1},{0,0,1},{0,1,0},{0,1,0}};
        const float PI_F = 3.14159265f;

        Vec3 sceneMin{ 1e6f,  1e6f,  1e6f};
        Vec3 sceneMax{-1e6f, -1e6f, -1e6f};

        for (size_t oi = 0; oi < objs.size(); ++oi) {
            const GpuObject& o = objs[oi];
            int ptype = int(o.pos_type.w + 0.5f);
            Vec3 center(o.pos_type.x, o.pos_type.y, o.pos_type.z);
            Vec3 halfE(o.size_param.x, o.size_param.y, o.size_param.z);
            Vec3 rot(o.rot_matId.x, o.rot_matId.y, o.rot_matId.z);
            float matId = o.rot_matId.w;
            float objId = float(oi);

            sceneMin.x = std::min(sceneMin.x, center.x - std::min(halfE.x, 25.0f));
            sceneMin.z = std::min(sceneMin.z, center.z - std::min(halfE.z, 25.0f));
            sceneMax.x = std::max(sceneMax.x, center.x + std::min(halfE.x, 25.0f));
            sceneMax.z = std::max(sceneMax.z, center.z + std::min(halfE.z, 25.0f));

            if (reqs.size() >= LM_MAX_CHARTS - 8) continue;

            if (ptype == 0) {
                for (int f = 0; f < 6; ++f) {
                    Vec3 n = normalize(rotVec(faceN[f], rot));
                    auto corner = [&](float su, float sv) {
                        Vec3 l = faceN[f] + faceU[f] * su + faceV[f] * sv;
                        Vec3 s(l.x * halfE.x, l.y * halfE.y, l.z * halfE.z);
                        return center + rotVec(s, rot);
                    };
                    Vec3 c00 = corner(-1, -1);
                    Vec3 c10 = corner( 1, -1);
                    Vec3 c01 = corner(-1,  1);
                    Vec3 axU = c10 - c00;
                    Vec3 axV = c01 - c00;
                    float wW = std::max(length(axU), 0.1f);
                    float wH = std::max(length(axV), 0.1f);

                    ChartReq cr{};
                    cr.chart.origin_type = Vec4(c00, 0.0f);
                    cr.chart.axisU_objId = Vec4(axU, objId);
                    cr.chart.axisV_matId = Vec4(axV, matId);
                    cr.chart.normal_param = Vec4(n, 0.0f);
                    cr.worldW = wW;
                    cr.worldH = wH;
                    boxChartIdx[oi * 6 + f] = int(reqs.size());
                    reqs.push_back(cr);
                }
            } else if (ptype == 1) {
                float rad = std::max(halfE.x, 0.1f);
                Vec3 bx = rotVec(Vec3(1, 0, 0), rot) * rad;
                Vec3 by = rotVec(Vec3(0, 1, 0), rot) * rad;
                Vec3 bz = rotVec(Vec3(0, 0, 1), rot) * rad;
                ChartReq cr{};
                cr.chart.origin_type = Vec4(center, 3.0f);
                cr.chart.axisU_objId = Vec4(bx, objId);
                cr.chart.axisV_matId = Vec4(bz, matId);
                cr.chart.normal_param = Vec4(by, rad);
                cr.worldW = 2.0f * PI_F * rad;
                cr.worldH = PI_F * rad;
                sphereChartIdx[oi] = int(reqs.size());
                reqs.push_back(cr);
            } else if (ptype == 2) {
                float rad = std::max(halfE.x, 0.1f);
                float hh  = std::max(halfE.y, 0.1f);
                Vec3 bx = rotVec(Vec3(1, 0, 0), rot) * rad;
                Vec3 bz = rotVec(Vec3(0, 0, 1), rot) * rad;
                Vec3 by = rotVec(Vec3(0, 1, 0), rot);
                // Side wrap
                {
                    ChartReq cr{};
                    cr.chart.origin_type = Vec4(center, 1.0f);
                    cr.chart.axisU_objId = Vec4(bx, objId);
                    cr.chart.axisV_matId = Vec4(bz, matId);
                    cr.chart.normal_param = Vec4(by * (2.0f * hh), rad);
                    cr.worldW = 2.0f * PI_F * rad;
                    cr.worldH = 2.0f * hh;
                    cylChartIdx[oi * 3 + 0] = int(reqs.size());
                    reqs.push_back(cr);
                }
                // Top cap
                {
                    ChartReq cr{};
                    cr.chart.origin_type = Vec4(center + by * hh, 2.0f);
                    cr.chart.axisU_objId = Vec4(bx, objId);
                    cr.chart.axisV_matId = Vec4(bz, matId);
                    cr.chart.normal_param = Vec4(normalize(by), rad);
                    cr.worldW = 2.0f * rad;
                    cr.worldH = 2.0f * rad;
                    cylChartIdx[oi * 3 + 1] = int(reqs.size());
                    reqs.push_back(cr);
                }
                // Bottom cap
                {
                    ChartReq cr{};
                    cr.chart.origin_type = Vec4(center - by * hh, 2.0f);
                    cr.chart.axisU_objId = Vec4(bx, objId);
                    cr.chart.axisV_matId = Vec4(bz, matId);
                    cr.chart.normal_param = Vec4(normalize(by * -1.0f), rad);
                    cr.worldW = 2.0f * rad;
                    cr.worldH = 2.0f * rad;
                    cylChartIdx[oi * 3 + 2] = int(reqs.size());
                    reqs.push_back(cr);
                }
            }
        }

        // Dedicated high-res ground lightmap chart around the active scene if infiniteGround is enabled
        float gMinX = -20.0f, gMaxX = 20.0f, gMinZ = -20.0f, gMaxZ = 20.0f;
        if (env.infiniteGround && reqs.size() < LM_MAX_CHARTS) {
            if (sceneMin.x < sceneMax.x) {
                gMinX = std::floor(sceneMin.x - 6.0f);
                gMaxX = std::ceil(sceneMax.x + 6.0f);
                gMinZ = std::floor(sceneMin.z - 6.0f);
                gMaxZ = std::ceil(sceneMax.z + 6.0f);
                float spanX = std::clamp(gMaxX - gMinX, 16.0f, 64.0f);
                float spanZ = std::clamp(gMaxZ - gMinZ, 16.0f, 64.0f);
                float cx = 0.5f * (gMinX + gMaxX);
                float cz = 0.5f * (gMinZ + gMaxZ);
                gMinX = cx - spanX * 0.5f; gMaxX = cx + spanX * 0.5f;
                gMinZ = cz - spanZ * 0.5f; gMaxZ = cz + spanZ * 0.5f;
            }
            ChartReq cr{};
            cr.chart.origin_type = Vec4(Vec3(gMinX, 0.0f, gMinZ), 0.0f);
            cr.chart.axisU_objId = Vec4(Vec3(gMaxX - gMinX, 0.0f, 0.0f), -1.0f);
            cr.chart.axisV_matId = Vec4(Vec3(0.0f, 0.0f, gMaxZ - gMinZ), -2.0f);
            cr.chart.normal_param = Vec4(Vec3(0.0f, 1.0f, 0.0f), 0.0f);
            cr.worldW = (gMaxX - gMinX);
            cr.worldH = (gMaxZ - gMinZ);
            groundChartIdx = int(reqs.size());
            reqs.push_back(cr);
        }

        // ---- Pass B: Shelf-pack charts into 512x512 atlas with 2px gutter dilation ----
        const int kAtlas = int(LM_ATLAS_SIZE);
        const int kPad = 2; // 2px gutter on each side -> 4px total per chart
        std::vector<int> order(reqs.size());
        for (size_t i = 0; i < reqs.size(); ++i) order[i] = int(i);
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            return std::max(reqs[a].worldW, reqs[a].worldH) > std::max(reqs[b].worldW, reqs[b].worldH);
        });

        auto tryPack = [&](float tpm, bool commit) -> bool {
            int curX = 0, curY = 0, rowH = 0;
            for (int idx : order) {
                int w = std::clamp(int(std::round(reqs[idx].worldW * tpm)), 4, 224);
                int h = std::clamp(int(std::round(reqs[idx].worldH * tpm)), 4, 224);
                int cellW = w + 2 * kPad;
                int cellH = h + 2 * kPad;
                if (curX + cellW > kAtlas) {
                    curX = 0;
                    curY += rowH;
                    rowH = 0;
                }
                if (curY + cellH > kAtlas) return false;
                if (commit) {
                    reqs[idx].pxX = curX + kPad;
                    reqs[idx].pxY = curY + kPad;
                    reqs[idx].pxW = w;
                    reqs[idx].pxH = h;
                    reqs[idx].packed = true;
                }
                curX += cellW;
                rowH = std::max(rowH, cellH);
            }
            return true;
        };

        float lo = 0.5f, hi = 24.0f, bestTpm = 0.5f;
        for (int it = 0; it < 12; ++it) {
            float mid = 0.5f * (lo + hi);
            if (tryPack(mid, false)) { bestTpm = mid; lo = mid; }
            else { hi = mid; }
        }
        tryPack(bestTpm, true);

        // Upload lmCharts SSBO + 512x512 R16_UINT chartId map (including 2px gutter dilation)
        std::vector<GpuLmChart> gpuCharts;
        gpuCharts.reserve(reqs.size());
        std::vector<uint16_t> chartIdMap(size_t(kAtlas) * kAtlas, 0xFFFFu);
        for (size_t i = 0; i < reqs.size(); ++i) {
            GpuLmChart ch = reqs[i].chart;
            ch.uvRect = Vec4(float(reqs[i].pxX), float(reqs[i].pxY), float(reqs[i].pxW), float(reqs[i].pxH));
            gpuCharts.push_back(ch);
            if (!reqs[i].packed) continue;
            int x0 = std::max(0, reqs[i].pxX - kPad);
            int y0 = std::max(0, reqs[i].pxY - kPad);
            int x1 = std::min(kAtlas, reqs[i].pxX + reqs[i].pxW + kPad);
            int y1 = std::min(kAtlas, reqs[i].pxY + reqs[i].pxH + kPad);
            for (int y = y0; y < y1; ++y) {
                for (int x = x0; x < x1; ++x) {
                    chartIdMap[size_t(y) * kAtlas + x] = uint16_t(i);
                }
            }
        }
        lmChartCount = uint32_t(gpuCharts.size());
        if (lmChartBuf.mapped && !gpuCharts.empty()) {
            std::memcpy(lmChartBuf.mapped, gpuCharts.data(), gpuCharts.size() * sizeof(GpuLmChart));
        }
        if (imgLmChartId.image) {
            uploadImageBufferRaw(imgLmChartId, chartIdMap.data(), chartIdMap.size() * sizeof(uint16_t), LM_ATLAS_SIZE, LM_ATLAS_SIZE);
        }

        auto chartUv = [&](int cidx, float u, float v) -> Vec4 {
            if (cidx < 0 || cidx >= int(reqs.size()) || !reqs[cidx].packed) {
                return Vec4(0.0f, 0.0f, 0.0f, 0.0f);
            }
            const auto& r = reqs[cidx];
            float invA = 1.0f / float(kAtlas);
            float au = (float(r.pxX) + std::clamp(u, 0.0f, 1.0f) * float(r.pxW)) * invA;
            float av = (float(r.pxY) + std::clamp(v, 0.0f, 1.0f) * float(r.pxH)) * invA;
            return Vec4(au, av, 1.0f, 0.0f);
        };

        auto emitTriUv = [&](const Vec3& p0, const Vec3& p1, const Vec3& p2,
                             const Vec3& n0, const Vec3& n1, const Vec3& n2,
                             const Vec4& uv0, const Vec4& uv1, const Vec4& uv2,
                             float matId, float objId) {
            uint32_t base = uint32_t(verts.size());
            verts.push_back({Vec4(p0, matId), Vec4(n0, objId), uv0});
            verts.push_back({Vec4(p1, matId), Vec4(n1, objId), uv1});
            verts.push_back({Vec4(p2, matId), Vec4(n2, objId), uv2});
            indices.push_back(base); indices.push_back(base + 1); indices.push_back(base + 2);
        };

        auto emitTri = [&](const Vec3& p0, const Vec3& p1, const Vec3& p2,
                           const Vec3& n0, const Vec3& n1, const Vec3& n2,
                           float matId, float objId) {
            Vec4 z(0.0f, 0.0f, 0.0f, 0.0f);
            emitTriUv(p0, p1, p2, n0, n1, n2, z, z, z, matId, objId);
        };

        // ---- Pass C: Emit raster triangles with exact UV2 coordinates ----
        for (size_t oi = 0; oi < objs.size(); ++oi) {
            const GpuObject& o = objs[oi];
            int ptype = int(o.pos_type.w + 0.5f);
            Vec3 center(o.pos_type.x, o.pos_type.y, o.pos_type.z);
            Vec3 halfE(o.size_param.x, o.size_param.y, o.size_param.z);
            Vec3 rot(o.rot_matId.x, o.rot_matId.y, o.rot_matId.z);
            float matId = o.rot_matId.w;
            float objId = float(oi);

            if (ptype == 0) {
                for (int f = 0; f < 6; ++f) {
                    Vec3 n = normalize(rotVec(faceN[f], rot));
                    auto corner = [&](float su, float sv) {
                        Vec3 l = faceN[f] + faceU[f] * su + faceV[f] * sv;
                        Vec3 s(l.x * halfE.x, l.y * halfE.y, l.z * halfE.z);
                        return center + rotVec(s, rot);
                    };
                    Vec3 c00 = corner(-1, -1), c10 = corner(1, -1), c11 = corner(1, 1), c01 = corner(-1, 1);
                    int ci = boxChartIdx[oi * 6 + f];
                    Vec4 u00 = chartUv(ci, 0.0f, 0.0f), u10 = chartUv(ci, 1.0f, 0.0f);
                    Vec4 u11 = chartUv(ci, 1.0f, 1.0f), u01 = chartUv(ci, 0.0f, 1.0f);
                    emitTriUv(c00, c10, c11, n, n, n, u00, u10, u11, matId, objId);
                    emitTriUv(c00, c11, c01, n, n, n, u00, u11, u01, matId, objId);
                }
            } else if (ptype == 1) {
                float rad = halfE.x;
                const int segU = 16, segV = 10;
                int ci = sphereChartIdx[oi];
                for (int iv = 0; iv < segV; ++iv) {
                    float v0 = 1.0f - float(iv) / float(segV);
                    float v1 = 1.0f - float(iv + 1) / float(segV);
                    float th0 = PI_F * float(iv) / float(segV);
                    float th1 = PI_F * float(iv + 1) / float(segV);
                    for (int iu = 0; iu < segU; ++iu) {
                        float u0 = float(iu) / float(segU);
                        float u1 = float(iu + 1) / float(segU);
                        float ph0 = 2.0f * PI_F * u0;
                        float ph1 = 2.0f * PI_F * u1;
                        auto sp = [&](float th, float ph) {
                            return Vec3(std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph));
                        };
                        Vec3 d00 = sp(th0, ph0), d10 = sp(th0, ph1), d11 = sp(th1, ph1), d01 = sp(th1, ph0);
                        Vec3 n00 = normalize(rotVec(d00, rot)), n10 = normalize(rotVec(d10, rot));
                        Vec3 n11 = normalize(rotVec(d11, rot)), n01 = normalize(rotVec(d01, rot));
                        Vec3 p00 = center + n00 * rad, p10 = center + n10 * rad;
                        Vec3 p11 = center + n11 * rad, p01 = center + n01 * rad;
                        Vec4 uv00 = chartUv(ci, u0, v0), uv10 = chartUv(ci, u1, v0);
                        Vec4 uv11 = chartUv(ci, u1, v1), uv01 = chartUv(ci, u0, v1);
                        if (iv > 0) emitTriUv(p00, p10, p11, n00, n10, n11, uv00, uv10, uv11, matId, objId);
                        if (iv < segV - 1) emitTriUv(p00, p11, p01, n00, n11, n01, uv00, uv11, uv01, matId, objId);
                    }
                }
            } else if (ptype == 2) {
                float rad = halfE.x, hh = halfE.y;
                const int seg = 20;
                int ciSide = cylChartIdx[oi * 3 + 0];
                int ciTop  = cylChartIdx[oi * 3 + 1];
                int ciBot  = cylChartIdx[oi * 3 + 2];
                Vec3 nTop = normalize(rotVec(Vec3(0, 1, 0), rot));
                Vec3 nBot = normalize(rotVec(Vec3(0, -1, 0), rot));
                Vec3 cTop = center + rotVec(Vec3(0, hh, 0), rot);
                Vec3 cBot = center + rotVec(Vec3(0, -hh, 0), rot);
                for (int i = 0; i < seg; ++i) {
                    float u0 = float(i) / float(seg);
                    float u1 = float(i + 1) / float(seg);
                    float a0 = 2.0f * PI_F * u0;
                    float a1 = 2.0f * PI_F * u1;
                    Vec3 d0(std::cos(a0), 0, std::sin(a0));
                    Vec3 d1(std::cos(a1), 0, std::sin(a1));
                    Vec3 n0 = normalize(rotVec(d0, rot));
                    Vec3 n1 = normalize(rotVec(d1, rot));
                    Vec3 t0 = center + rotVec(Vec3(d0.x * rad,  hh, d0.z * rad), rot);
                    Vec3 t1 = center + rotVec(Vec3(d1.x * rad,  hh, d1.z * rad), rot);
                    Vec3 b0 = center + rotVec(Vec3(d0.x * rad, -hh, d0.z * rad), rot);
                    Vec3 b1 = center + rotVec(Vec3(d1.x * rad, -hh, d1.z * rad), rot);
                    emitTriUv(b0, b1, t1, n0, n1, n1,
                              chartUv(ciSide, u0, 0.0f), chartUv(ciSide, u1, 0.0f), chartUv(ciSide, u1, 1.0f), matId, objId);
                    emitTriUv(b0, t1, t0, n0, n1, n0,
                              chartUv(ciSide, u0, 0.0f), chartUv(ciSide, u1, 1.0f), chartUv(ciSide, u0, 1.0f), matId, objId);
                    emitTriUv(cTop, t0, t1, nTop, nTop, nTop,
                              chartUv(ciTop, 0.5f, 0.5f), chartUv(ciTop, 0.5f + 0.5f * d0.x, 0.5f + 0.5f * d0.z),
                              chartUv(ciTop, 0.5f + 0.5f * d1.x, 0.5f + 0.5f * d1.z), matId, objId);
                    emitTriUv(cBot, b1, b0, nBot, nBot, nBot,
                              chartUv(ciBot, 0.5f, 0.5f), chartUv(ciBot, 0.5f + 0.5f * d1.x, 0.5f + 0.5f * d1.z),
                              chartUv(ciBot, 0.5f + 0.5f * d0.x, 0.5f + 0.5f * d0.z), matId, objId);
                }
            } else if (ptype == 3) {
                uint32_t triOff = uint32_t(o.anim_flags.x + 0.5f);
                uint32_t triCnt = uint32_t(o.anim_flags.y + 0.5f);
                for (uint32_t t = 0; t < triCnt; ++t) {
                    uint32_t baseI = (triOff + t) * 3;
                    if (baseI + 2 >= scene.meshIndices.size()) break;
                    uint32_t i0 = scene.meshIndices[baseI], i1 = scene.meshIndices[baseI + 1], i2 = scene.meshIndices[baseI + 2];
                    if (i0 >= scene.meshVerts.size() || i1 >= scene.meshVerts.size() || i2 >= scene.meshVerts.size()) continue;
                    auto xformP = [&](const Vec4& lv) {
                        Vec3 s(lv.x * halfE.x, lv.y * halfE.y, lv.z * halfE.z);
                        return center + rotVec(s, rot);
                    };
                    auto xformN = [&](const Vec4& ln) {
                        return normalize(rotVec(Vec3(ln.x, ln.y, ln.z), rot));
                    };
                    float triMat = matId;
                    if (o.anim_flags.z < 0.5f && scene.meshNormals[i0].w >= 0.0f) {
                        triMat = scene.meshNormals[i0].w;
                    }
                    emitTri(xformP(scene.meshVerts[i0]), xformP(scene.meshVerts[i1]), xformP(scene.meshVerts[i2]),
                            xformN(scene.meshNormals[i0]), xformN(scene.meshNormals[i1]), xformN(scene.meshNormals[i2]),
                            triMat, objId);
                }
            }
        }

        if (env.infiniteGround) {
            const float G = 400.0f;
            Vec3 n(0, 1, 0);
            // Central lightmapped ground patch
            Vec4 u00 = chartUv(groundChartIdx, 0.0f, 0.0f);
            Vec4 u10 = chartUv(groundChartIdx, 1.0f, 0.0f);
            Vec4 u11 = chartUv(groundChartIdx, 1.0f, 1.0f);
            Vec4 u01 = chartUv(groundChartIdx, 0.0f, 1.0f);
            emitTriUv({gMinX, 0, gMinZ}, {gMinX, 0, gMaxZ}, {gMaxX, 0, gMaxZ}, n, n, n, u00, u01, u11, -2.0f, -1.0f);
            emitTriUv({gMinX, 0, gMinZ}, {gMaxX, 0, gMaxZ}, {gMaxX, 0, gMinZ}, n, n, n, u00, u11, u10, -2.0f, -1.0f);
            // 4 outer skirt quads (no UV2 -> smooth probe/sky fallback)
            auto emitQuadNoLm = [&](float x0, float z0, float x1, float z1) {
                emitTri({x0, 0, z0}, {x0, 0, z1}, {x1, 0, z1}, n, n, n, -2.0f, -1.0f);
                emitTri({x0, 0, z0}, {x1, 0, z1}, {x1, 0, z0}, n, n, n, -2.0f, -1.0f);
            };
            emitQuadNoLm(-G, -G, G, gMinZ);
            emitQuadNoLm(-G, gMaxZ, G, G);
            emitQuadNoLm(-G, gMinZ, gMinX, gMaxZ);
            emitQuadNoLm(gMaxX, gMinZ, G, gMaxZ);
        }

        rasterIndexCount = uint32_t(indices.size());
        if (verts.empty() || indices.empty()) return;

        vk.vkDeviceWaitIdle(device);
        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        VkDeviceSize vBytes = sizeof(RasterVertex) * verts.size();
        VkDeviceSize iBytes = sizeof(uint32_t) * indices.size();
        if (rasterVertBuf.size < vBytes) {
            destroyBuffer(rasterVertBuf);
            createBuffer(rasterVertBuf, vBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, hostProps);
        }
        if (rasterIdxBuf.size < iBytes) {
            destroyBuffer(rasterIdxBuf);
            createBuffer(rasterIdxBuf, iBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, hostProps);
        }
        std::memcpy(rasterVertBuf.mapped, verts.data(), vBytes);
        std::memcpy(rasterIdxBuf.mapped, indices.data(), iBytes);
    }

    bool reloadShaders() {
        vk.vkDeviceWaitIdle(device);
        bool ok = true;
        std::string sdir = hwRtSupported ? (shaderDir + "/rt") : shaderDir;
        ok &= loadSpvPipeline(sdir + "/gbuffer.comp.spv",          pipeGBuffer);
        ok &= loadSpvPipeline(sdir + "/pathtrace.comp.spv",        pipePathTrace);
        ok &= loadSpvPipeline(sdir + "/gi_bake.comp.spv",          pipeGiBake);
        ok &= loadSpvPipeline(sdir + "/lm_bake.comp.spv",          pipeLmBake);
        ok &= loadSpvPipeline(sdir + "/refl_bake.comp.spv",        pipeReflBake);
        ok &= loadSpvPipeline(sdir + "/hybrid_shade.comp.spv",     pipeHybrid);
        loadRasterGBufferPipeline(sdir + "/gbuffer_raster.vert.spv", sdir + "/gbuffer_raster.frag.spv");
        ok &= loadSpvPipeline(sdir + "/pt_denoise.comp.spv",       pipePtDenoise);
        ok &= loadSpvPipeline(sdir + "/nrd_composite.comp.spv",    pipeNrdComposite);
        ok &= loadSpvPipeline(sdir + "/taa.comp.spv",              pipeTaa);
        ok &= loadSpvPipeline(sdir + "/auto_exposure.comp.spv",    pipeAutoExp);
        ok &= loadSpvPipeline(sdir + "/postprocess.comp.spv",      pipePost);
        ok &= loadSpvPipeline(sdir + "/latewarp.comp.spv",         pipeLatewarp);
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
        sl.configureDlssG(frameGenMode == FrameGenMode::DlssG, frameGenMult, headlessMode,
                          uint32_t(swapImages.size()), swapFormat, gDepth.format, gMotionVec.format, imgFinal.format);
        // Switching to/from AMD FSR FG requires recreating the swapchain with/without FFX replacement swapchain
        if (!headlessMode && fg.isFsrFgDllReady() &&
            ((prev == FrameGenMode::FsrFg) != (frameGenMode == FrameGenMode::FsrFg))) {
            swapchainNeedsRecreate = true;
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
        } else if (upscalerPreset != UpscalerPreset::NativeAA) {
            float sc = upscalerPresetScale(upscalerPreset);
            targetW = std::max(160u, uint32_t(displayW * sc) & ~1u);
            targetH = std::max(90u,  uint32_t(displayH * sc) & ~1u);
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

    void setReconstructMode(ReconstructMode mode) {
        if (reconstructMode == mode) return;
        reconstructMode = mode;
        if (mode == ReconstructMode::NrdRelax) nrd.settings.useRelax = true;
        else if (mode == ReconstructMode::NrdReblur) nrd.settings.useRelax = false;
        dlssResetPending = true;
        nrdResetPending = true;
        syncRenderResolution();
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
        if ((reconstructMode == ReconstructMode::NrdReblur || reconstructMode == ReconstructMode::NrdRelax) && !nrd.isAvailable()) {
            return ReconstructMode::Svgf;
        }
        return reconstructMode;
    }

    const char* reconstructFallbackReason() const {
        if (reconstructMode == ReconstructMode::DlssRR && !sl.isDlssRRActive()) {
            return "dlss_rr_unavailable";
        }
        if ((reconstructMode == ReconstructMode::NrdReblur || reconstructMode == ReconstructMode::NrdRelax) && !nrd.isAvailable()) {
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

    void setRenderPipelineMode(RenderPipelineMode mode) {
        if (renderPipelineMode == mode) return;
        renderPipelineMode = mode;
        taaResetPending = true;
        dlssResetPending = true;
        nrdResetPending = true;
        frameIndex = 0;
        std::cout << "[RaySeed] Render pipeline switched to: " << renderPipelineModeName(mode) << "\n";
    }

    void requestGiBake(int passes = 16, bool saveWhenDone = false) {
        giBakeTargetPasses = std::clamp(passes, 1, 64);
        giBakePassesDone = 0;
        giBakedValid = false;
        lmBakedValid = false;
        reflBakedValid = false;
        giAutoBakePending = true;
        giSaveAfterBake = saveWhenDone;
    }

    void setGiCachePathFromScene(const std::string& sceneJsonPath) {
        if (sceneJsonPath.empty()) { giCachePath.clear(); return; }
        std::filesystem::path sp(sceneJsonPath);
        sp.replace_extension(".rsgi");
        giCachePath = sp.string();
    }

    static uint64_t computeGiSceneHash(const std::vector<GpuObject>& objs, const std::vector<GpuLight>& lts, const EnvironmentDef& env) {
        uint64_t h = 1469598103934665603ULL;
        auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ULL; };
        mix(uint64_t(objs.size()));
        mix(uint64_t(lts.size()));
        mix(uint64_t(env.skyMode));
        mix(uint64_t(int(env.sunDir.x * 100.0f) + 1000));
        mix(uint64_t(int(env.sunDir.y * 100.0f) + 1000));
        mix(uint64_t(int(env.sunDir.z * 100.0f) + 1000));
        mix(uint64_t(int(env.sunIntensity * 100.0f)));
        for (const auto& o : objs) {
            mix(uint64_t(int(o.pos_type.x * 10.0f) + 10000));
            mix(uint64_t(int(o.pos_type.y * 10.0f) + 10000));
            mix(uint64_t(int(o.pos_type.z * 10.0f) + 10000));
            mix(uint64_t(int(o.rot_matId.w)));
        }
        return h;
    }

    void fitGiGridToScene(const std::vector<GpuObject>& objs) {
        Vec3 bmin{ 1e6f,  1e6f,  1e6f};
        Vec3 bmax{-1e6f, -1e6f, -1e6f};
        bool any = false;
        for (const auto& o : objs) {
            float rx = std::min(std::abs(o.size_param.x), 35.0f);
            float ry = std::min(std::abs(o.size_param.y), 20.0f);
            float rz = std::min(std::abs(o.size_param.z), 35.0f);
            bmin.x = std::min(bmin.x, o.pos_type.x - rx);
            bmin.y = std::min(bmin.y, o.pos_type.y - ry);
            bmin.z = std::min(bmin.z, o.pos_type.z - rz);
            bmax.x = std::max(bmax.x, o.pos_type.x + rx);
            bmax.y = std::max(bmax.y, o.pos_type.y + ry);
            bmax.z = std::max(bmax.z, o.pos_type.z + rz);
            any = true;
        }
        if (!any) {
            bmin = Vec3(-12.0f, 0.0f, -12.0f);
            bmax = Vec3( 12.0f, 8.0f,  12.0f);
        }
        // Pad bounds nicely and clamp to reasonable room/level volume
        bmin.x -= 2.5f; bmin.y = std::min(bmin.y, 0.0f) - 0.5f; bmin.z -= 2.5f;
        bmax.x += 2.5f; bmax.y = std::max(bmax.y + 2.5f, bmin.y + 6.0f); bmax.z += 2.5f;
        Vec3 span = bmax - bmin;
        span.x = std::clamp(span.x, 8.0f, 96.0f);
        span.y = std::clamp(span.y, 4.0f, 36.0f);
        span.z = std::clamp(span.z, 8.0f, 96.0f);
        Vec3 center = (bmin + bmax) * 0.5f;
        giGridMin = center - span * 0.5f;
        giGridStep = Vec3(
            span.x / float(std::max(1u, GI_GRID_X - 1)),
            span.y / float(std::max(1u, GI_GRID_Y - 1)),
            span.z / float(std::max(1u, GI_GRID_Z - 1))
        );
    }

    struct RsgiHeader {
        char magic[4];
        uint32_t version;
        uint32_t dimX, dimY, dimZ;
        uint32_t passes;
        float gridMin[3];
        float gridStep[3];
        uint64_t sceneHash;
    };

    bool saveGiCache(const std::string& path) {
        if (path.empty() || !giProbeBuf.mapped) return false;
        vk.vkDeviceWaitIdle(device);
        std::ofstream f(path, std::ios::binary);
        if (!f.is_open()) return false;
        RsgiHeader hdr{};
        hdr.magic[0]='R'; hdr.magic[1]='S'; hdr.magic[2]='G'; hdr.magic[3]='I';
        hdr.version = 1;
        hdr.dimX = GI_GRID_X; hdr.dimY = GI_GRID_Y; hdr.dimZ = GI_GRID_Z;
        hdr.passes = uint32_t(giBakePassesDone);
        hdr.gridMin[0] = giGridMin.x; hdr.gridMin[1] = giGridMin.y; hdr.gridMin[2] = giGridMin.z;
        hdr.gridStep[0] = giGridStep.x; hdr.gridStep[1] = giGridStep.y; hdr.gridStep[2] = giGridStep.z;
        hdr.sceneHash = giBakedSceneHash;
        f.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
        f.write(reinterpret_cast<const char*>(giProbeBuf.mapped), sizeof(GpuGiProbe) * GI_PROBE_COUNT);
        if (f.good()) {
            std::cout << "[RaySeed GI] Saved baked PT probe volume (" << GI_PROBE_COUNT
                      << " probes, " << giBakePassesDone << " passes) -> " << path << "\n";
            // Companion .rslm cache for Baked PT Lightmap (512x512 RGBA16F) + Reflection Atlas (512x512 RGBA16F)
            std::filesystem::path lmp(path);
            lmp.replace_extension(".rslm");
            std::vector<uint8_t> lmBytes, reflBytes;
            if (lmBakedValid && reflBakedValid &&
                readbackImageBufferRaw(imgLightmap, lmBytes, LM_ATLAS_SIZE, LM_ATLAS_SIZE, 8) &&
                readbackImageBufferRaw(imgReflAtlas, reflBytes, REFL_ATLAS_SIZE, REFL_ATLAS_SIZE, 8)) {
                std::ofstream lf(lmp, std::ios::binary);
                if (lf.is_open()) {
                    const char lmMagic[4] = {'R','S','L','M'};
                    uint32_t lmHdr[4] = {1u, LM_ATLAS_SIZE, REFL_ATLAS_SIZE, uint32_t(giBakePassesDone)};
                    lf.write(lmMagic, 4);
                    lf.write(reinterpret_cast<const char*>(lmHdr), sizeof(lmHdr));
                    lf.write(reinterpret_cast<const char*>(&giBakedSceneHash), sizeof(uint64_t));
                    lf.write(reinterpret_cast<const char*>(lmBytes.data()), std::streamsize(lmBytes.size()));
                    lf.write(reinterpret_cast<const char*>(reflBytes.data()), std::streamsize(reflBytes.size()));
                    std::cout << "[RaySeed GI] Saved baked PT Lightmap + Reflection Atlas -> " << lmp.string() << "\n";
                }
            }
            return true;
        }
        return false;
    }

    bool loadGiCache(const std::string& path, uint64_t expectedHash) {
        if (path.empty() || !giProbeBuf.mapped) return false;
        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) return false;
        RsgiHeader hdr{};
        f.read(reinterpret_cast<char*>(&hdr), sizeof(hdr));
        if (!f.good()) return false;
        if (hdr.magic[0] != 'R' || hdr.magic[1] != 'S' || hdr.magic[2] != 'G' || hdr.magic[3] != 'I' ||
            hdr.version != 1 || hdr.dimX != GI_GRID_X || hdr.dimY != GI_GRID_Y || hdr.dimZ != GI_GRID_Z) {
            return false;
        }
        if (expectedHash != 0 && hdr.sceneHash != expectedHash) {
            return false;
        }
        f.read(reinterpret_cast<char*>(giProbeBuf.mapped), sizeof(GpuGiProbe) * GI_PROBE_COUNT);
        if (!f.good()) return false;
        giGridMin  = Vec3(hdr.gridMin[0], hdr.gridMin[1], hdr.gridMin[2]);
        giGridStep = Vec3(hdr.gridStep[0], hdr.gridStep[1], hdr.gridStep[2]);
        giBakePassesDone = int(hdr.passes);
        giBakedSceneHash = hdr.sceneHash;
        giBakedValid = true;
        giAutoBakePending = false;
        // Try loading companion .rslm (Lightmap + Reflection Atlas)
        std::filesystem::path lmp(path);
        lmp.replace_extension(".rslm");
        std::ifstream lf(lmp, std::ios::binary);
        if (lf.is_open()) {
            char lmMagic[4]{}; uint32_t lmHdr[4]{}; uint64_t lmHash = 0;
            lf.read(lmMagic, 4);
            lf.read(reinterpret_cast<char*>(lmHdr), sizeof(lmHdr));
            lf.read(reinterpret_cast<char*>(&lmHash), sizeof(uint64_t));
            if (lf.good() && lmMagic[0]=='R' && lmMagic[1]=='S' && lmMagic[2]=='L' && lmMagic[3]=='M' &&
                lmHdr[0] == 1u && lmHdr[1] == LM_ATLAS_SIZE && lmHdr[2] == REFL_ATLAS_SIZE &&
                (expectedHash == 0 || lmHash == expectedHash)) {
                size_t lmSz = size_t(LM_ATLAS_SIZE) * LM_ATLAS_SIZE * 8;
                size_t rfSz = size_t(REFL_ATLAS_SIZE) * REFL_ATLAS_SIZE * 8;
                std::vector<uint8_t> lmBytes(lmSz), rfBytes(rfSz);
                lf.read(reinterpret_cast<char*>(lmBytes.data()), std::streamsize(lmSz));
                lf.read(reinterpret_cast<char*>(rfBytes.data()), std::streamsize(rfSz));
                if (lf.good()) {
                    uploadImageBufferRaw(imgLightmap, lmBytes.data(), lmSz, LM_ATLAS_SIZE, LM_ATLAS_SIZE);
                    uploadImageBufferRaw(imgReflAtlas, rfBytes.data(), rfSz, REFL_ATLAS_SIZE, REFL_ATLAS_SIZE);
                    lmBakedValid = true;
                    reflBakedValid = true;
                }
            }
        }
        if (!lmBakedValid || !reflBakedValid) {
            // .rsgi exists without matching .rslm -> trigger fresh bake for all atlases
            giBakePassesDone = 0;
            giBakedValid = false;
            giAutoBakePending = true;
            return false;
        }
        std::cout << "[RaySeed GI] Loaded baked PT probe + Lightmap + Reflection cache (" << GI_PROBE_COUNT
                  << " probes, " << giBakePassesDone << " passes) <- " << path << "\n";
        return true;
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
        validationEnabled = false;

        // 1. Initialize NVIDIA Streamline STRICTLY BEFORE vkCreateInstance!
        if (!headlessMode) {
            sl.initPreVulkan();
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

        // 2. Hand Vulkan device to Streamline, NRD, and AMD FSR Upscaler hook
        if (!headlessMode) {
            sl.initPostVulkan(instance, physDevice, device, queueFamily, displayW, displayH, vk.usingStreamlineInterposer);
        } else {
            sl.displayW = displayW;
            sl.displayH = displayH;
            sl.renderW = displayW;
            sl.renderH = displayH;
        }
        nrd.init(&vk, physDevice, device, displayW, displayH);
        upscaler.init(instance, physDevice, device);
        fg.init(instance, physDevice, device, vk.vkGetDeviceProcAddr, queue, queueFamily, headlessMode);
        latency.init(device, vk.vkGetDeviceProcAddr, sl, extAntiLag2Enabled, extNvLowLatency2Enabled, headlessMode);

        // Auto-select denoiser: DLSS-RR (Windows RTX) -> NRD REBLUR (if compiled) -> SVGF
        if (sl.dlssRRSupported) {
            reconstructMode = ReconstructMode::DlssRR;
            upscalerMode = UpscalerMode::Off;
        } else if (nrd.isAvailable()) {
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
        if (nrd.isAvailable() && (nrd.width != renderW || nrd.height != renderH)) {
            nrd.resize(renderW, renderH);
        }
        std::cout << "[RaySeed] Pure Path Tracing v4.3 | Reconstruct: " << reconstructModeName(reconstructMode)
                  << " | NRD: " << (nrd.isAvailable() ? "READY" : "OFF")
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

        // Load persistent VkPipelineCache if present
        if (vk.vkCreatePipelineCache) {
            std::vector<uint8_t> cacheBytes;
            if (std::ifstream cf("engine/build/pipeline_cache.bin", std::ios::binary | std::ios::ate); cf.is_open()) {
                auto sz = cf.tellg();
                if (sz > 0) {
                    cacheBytes.resize(size_t(sz));
                    cf.seekg(0);
                    cf.read(reinterpret_cast<char*>(cacheBytes.data()), sz);
                }
            }
            VkPipelineCacheCreateInfo pcci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
            pcci.initialDataSize = cacheBytes.size();
            pcci.pInitialData = cacheBytes.empty() ? nullptr : cacheBytes.data();
            vk.vkCreatePipelineCache(device, &pcci, nullptr, &pipelineCache);
        }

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
        createBuffer(giProbeBuf, sizeof(GpuGiProbe) * GI_PROBE_COUNT, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        std::memset(giProbeBuf.mapped, 0, sizeof(GpuGiProbe) * GI_PROBE_COUNT);
        createBuffer(lmChartBuf, sizeof(GpuLmChart) * LM_MAX_CHARTS, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        std::memset(lmChartBuf.mapped, 0, sizeof(GpuLmChart) * LM_MAX_CHARTS);
        createBuffer(reflProbeBuf, sizeof(GpuReflProbe) * REFL_MAX_PROBES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps);
        std::memset(reflProbeBuf.mapped, 0, sizeof(GpuReflProbe) * REFL_MAX_PROBES);
        {
            VkSamplerCreateInfo asInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            asInfo.magFilter = VK_FILTER_LINEAR;
            asInfo.minFilter = VK_FILTER_LINEAR;
            asInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
            asInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            asInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            asInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            vk.vkCreateSampler(device, &asInfo, nullptr, &atlasSampler);
        }
        createStorageImage(imgLightmap, LM_ATLAS_SIZE, LM_ATLAS_SIZE, VK_FORMAT_R16G16B16A16_SFLOAT,
                           VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        createStorageImage(imgReflAtlas, REFL_ATLAS_SIZE, REFL_ATLAS_SIZE, VK_FORMAT_R16G16B16A16_SFLOAT,
                           VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        createStorageImage(imgLmChartId, LM_ATLAS_SIZE, LM_ATLAS_SIZE, VK_FORMAT_R16_UINT,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT);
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
        loadPbrPack();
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
        VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
        for (auto pm : pms) {
            if (pm == VK_PRESENT_MODE_MAILBOX_KHR) { presentMode = pm; break; }
            if (pm == VK_PRESENT_MODE_IMMEDIATE_KHR) presentMode = pm;
        }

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

        // Re-query slDLSSDGetOptimalSettings for the new output resolution!
        sl.updateDlssResolution(reconstructMode);
        renderW = sl.renderW;
        renderH = sl.renderH;

        createDisplayResTargets();
        createRenderResTargets();
        if (nrd.isAvailable()) nrd.resize(renderW, renderH);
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
        createStorageImage(gDepth,         renderW, renderH, VK_FORMAT_R32_SFLOAT,          VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        createStorageImage(gMotionVec,     renderW, renderH, VK_FORMAT_R16G16_SFLOAT,       VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        createStorageImage(gLightmapUv,    renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        createStorageImage(gReactiveMask,  renderW, renderH, VK_FORMAT_R16_SFLOAT);
        createStorageImage(imgHistRefl[0], renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(imgHistRefl[1], renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(imgTaaHist[0],  renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(imgTaaHist[1],  renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
        createStorageImage(imgHdrInput,    renderW, renderH, VK_FORMAT_R16G16B16A16_SFLOAT);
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
        createDepthImage(gRasterZ, renderW, renderH);
        recreateRasterFramebuffer();
    }

    void destroyRenderResTargets() {
        if (rasterFramebuffer) { vk.vkDestroyFramebuffer(device, rasterFramebuffer, nullptr); rasterFramebuffer = VK_NULL_HANDLE; }
        destroyImage(gRasterZ);
        destroyImage(gAlbedoMetal);
        destroyImage(gNormalRough);
        destroyImage(gWorldPosDepth);
        destroyImage(gEmissiveCoat);
        destroyImage(imgDummy);
        destroyImage(gDepth);
        destroyImage(gMotionVec);
        destroyImage(gLightmapUv);
        destroyImage(gReactiveMask);
        destroyImage(imgHistRefl[0]);
        destroyImage(imgHistRefl[1]);
        destroyImage(imgTaaHist[0]);
        destroyImage(imgTaaHist[1]);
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
        createStorageImage(imgHdrOutput, displayW, displayH, VK_FORMAT_R16G16B16A16_SFLOAT);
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
        const VkShaderStageFlags kCgStages = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        bindings[0] = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, kCgStages, nullptr};
        bindings[1] = {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kCgStages, nullptr};
        bindings[2] = {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kCgStages, nullptr};
        bindings[3] = {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        for (uint32_t i = 4; i <= 15; ++i) {
            bindings[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        }
        bindings[16] = {16, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, kCgStages, nullptr};
        bindings[17] = {17, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[18] = {18, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[19] = {19, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[20] = {20, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[21] = {21, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[22] = {22, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[23] = {23, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[24] = {24, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[25] = {25, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, kCgStages, nullptr};
        bindings[26] = {26, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, kCgStages, nullptr};
        bindings[27] = {27, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, kCgStages, nullptr};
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
        bindings.push_back({42, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kCgStages, nullptr});
        for (uint32_t i = 43; i <= 51; ++i) {
            bindings.push_back({i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        }
        bindings.push_back({52, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({53, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,  1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({54, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({55, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({56, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,  1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({57, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({58, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,  1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        bindings.push_back({59, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,  1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});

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
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 96},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 112},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 36}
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

            VkDescriptorBufferInfo bInfos[6] = {
                {uboBuf.buffer, 0, sizeof(SceneUBO)},
                {objBuf.buffer, 0, objBuf.size},
                {matBuf.buffer, 0, matBuf.size},
                {lightBuf.buffer, 0, lightBuf.size},
                {bvhBuf.buffer, 0, bvhBuf.size},
                {giProbeBuf.buffer, 0, giProbeBuf.size}
            };

            VkImageView imgViews[31] = {
                gAlbedoMetal.view, gNormalRough.view, gWorldPosDepth.view, gEmissiveCoat.view, // 4..7
                imgDummy.view, imgDummy.view, imgDummy.view,                                   // 8..10 (unused)
                gDepth.view, gMotionVec.view, gReactiveMask.view, imgDummy.view,               // 11..14
                imgFinal.view,                                                                 // 15
                imgHistRefl[inIdx].view, imgHistRefl[outIdx].view,                             // 17..18
                imgHdrInput.view, imgHdrOutput.view, imgHud.view,                              // 21..23
                gRrAlbedo.view, gRrSpecAlbedo.view, gRrNormals.view, gRrRoughness.view, gSpecHitDist.view, // 29..33
                gNrdViewZ.view, gNrdNormalRough.view, gNrdDiffIn.view, gNrdSpecIn.view, gNrdDiffOut.view, gNrdSpecOut.view, // 43..48
                imgTaaHist[inIdx].view, imgTaaHist[outIdx].view, imgPreWarp.view               // 49..51
            };
            uint32_t imgBindings[31] = {4,5,6,7, 8,9,10, 11,12,13,14, 15, 17,18, 21,22,23, 29,30,31,32,33, 43,44,45,46,47,48, 49,50,51};
            VkDescriptorImageInfo iInfos[31]{};
            for (int i = 0; i < 31; ++i) iInfos[i] = {VK_NULL_HANDLE, imgViews[i], VK_IMAGE_LAYOUT_GENERAL};
            VkDescriptorImageInfo hdriInfo{hdriSampler, imgHdri.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkDescriptorImageInfo pbrInfos[3] = {
                {pbrSampler, imgPbrAlbedo.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {pbrSampler, imgPbrNormal.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {pbrSampler, imgPbrRough.view,  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
            };

            std::vector<VkWriteDescriptorSet> writes(hwRtSupported ? 60 : 58);
            uint32_t wi = 0;
            uint32_t bufBindings[6] = {0, 1, 2, 3, 28, 19};
            for (int i = 0; i < 6; ++i) {
                writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[wi].dstSet = descSets[p];
                writes[wi].dstBinding = bufBindings[i];
                writes[wi].descriptorCount = 1;
                writes[wi].descriptorType = (i == 0) ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                writes[wi].pBufferInfo = &bInfos[i];
                wi++;
            }
            for (int i = 0; i < 31; ++i) {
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
            // Bindings 52..59: Baked PT Lightmap & Per-Object Reflection Atlas
            VkDescriptorBufferInfo lmChartInfo{lmChartBuf.buffer, 0, lmChartBuf.size};
            VkDescriptorBufferInfo reflProbeInfo{reflProbeBuf.buffer, 0, reflProbeBuf.size};
            VkDescriptorImageInfo lmStorageInfo{VK_NULL_HANDLE, imgLightmap.view, VK_IMAGE_LAYOUT_GENERAL};
            VkDescriptorImageInfo lmSampleInfo{atlasSampler, imgLightmap.view, VK_IMAGE_LAYOUT_GENERAL};
            VkDescriptorImageInfo reflStorageInfo{VK_NULL_HANDLE, imgReflAtlas.view, VK_IMAGE_LAYOUT_GENERAL};
            VkDescriptorImageInfo reflSampleInfo{atlasSampler, imgReflAtlas.view, VK_IMAGE_LAYOUT_GENERAL};
            VkDescriptorImageInfo lmChartIdInfo{VK_NULL_HANDLE, imgLmChartId.view, VK_IMAGE_LAYOUT_GENERAL};
            VkDescriptorImageInfo gLmUvInfo{VK_NULL_HANDLE, gLightmapUv.view, VK_IMAGE_LAYOUT_GENERAL};

            auto addBufW = [&](uint32_t b, const VkDescriptorBufferInfo* bi) {
                writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[wi].dstSet = descSets[p];
                writes[wi].dstBinding = b;
                writes[wi].descriptorCount = 1;
                writes[wi].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                writes[wi].pBufferInfo = bi;
                wi++;
            };
            auto addImgW = [&](uint32_t b, VkDescriptorType dt, const VkDescriptorImageInfo* ii) {
                writes[wi].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[wi].dstSet = descSets[p];
                writes[wi].dstBinding = b;
                writes[wi].descriptorCount = 1;
                writes[wi].descriptorType = dt;
                writes[wi].pImageInfo = ii;
                wi++;
            };
            addBufW(52, &lmChartInfo);
            addImgW(53, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &lmStorageInfo);
            addImgW(54, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &lmSampleInfo);
            addBufW(55, &reflProbeInfo);
            addImgW(56, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &reflStorageInfo);
            addImgW(57, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &reflSampleInfo);
            addImgW(58, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &lmChartIdInfo);
            addImgW(59, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &gLmUvInfo);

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
        if (needMeshes) syncMeshesToGpu(scene);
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
            fitGiGridToScene(objs);
            rebuildRasterMesh(scene, objs, _tmpE);
            buildReflProbes(objs, mats);
            uint64_t newHash = computeGiSceneHash(objs, lts, _tmpE);
            if (!giBakedValid || newHash != giBakedSceneHash) {
                giBakedSceneHash = newHash;
                if (!loadGiCache(giCachePath, newHash)) {
                    giBakePassesDone = 0;
                    giBakedValid = false;
                    lmBakedValid = false;
                    reflBakedValid = false;
                    giAutoBakePending = true;
                }
            }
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

        Vec3 right, up, forward;
        outCam.getBasis(right, up, forward);
        float tanHalfFov = std::tan(outCam.fovDeg * 0.5f * 3.14159265f / 180.0f);
        float aspect = float(displayW) / float(displayH);

        bool isHybrid  = (renderPipelineMode == RenderPipelineMode::Hybrid && pipeHybrid != VK_NULL_HANDLE);
        bool useDlssRR = (!isHybrid && reconstructMode == ReconstructMode::DlssRR && sl.isDlssRRActive() && env.debugMode == 0);
        bool useNrd    = (!isHybrid && (reconstructMode == ReconstructMode::NrdReblur || reconstructMode == ReconstructMode::NrdRelax) && nrd.isAvailable() && env.debugMode == 0);
        bool useSvgf   = (!isHybrid && !useDlssRR && !useNrd && reconstructMode != ReconstructMode::Raw && env.debugMode == 0);
        UpscalerMode effUp = effectiveUpscalerMode();
        bool useDlssSR = (!useDlssRR && effUp == UpscalerMode::DlssSR && env.debugMode == 0);
        bool useTaa    = (!useDlssRR && effUp == UpscalerMode::Taa && env.debugMode == 0);
        bool useHdrOut = (useDlssRR || useNrd || useSvgf || useDlssSR);
        bool useRelax  = (reconstructMode == ReconstructMode::NrdRelax);
        bool taaReadHdrIn = (!useDlssRR && !useNrd && !useSvgf);
        bool taaReset  = (taaResetPending || frameIndex == 0 || outReset);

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
        // bit 4: NRD RELAX, bit 5: TAA reads imgHdrInput (RAW), bit 6: TAA reset, bit 7: useTaaOut
        int mfInt = (useHdrOut ? 1 : 0)
                  + (lodEnabled ? 2 : 0)
                  + 4
                  + ((useDlssRR || useDlssSR) ? 8 : 0)
                  + (useRelax ? 16 : 0)
                  + (taaReadHdrIn ? 32 : 0)
                  + (taaReset ? 64 : 0)
                  + (useTaa ? 128 : 0);
        float modeFlags = float(mfInt);
        ubo.skyHorizon_reflStr = Vec4(Vec3(float(displayW), float(displayH), modeFlags), env.reflStrength);
        ubo.renderParams = Vec4(float(renderW), float(renderH), float(lastObjCount), float(lastLightCount));
        ubo.flags = Vec4(float(env.debugMode), float(ptSpp), 0.92f, env.exposure);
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
        int hybridFlagsInt = (isHybrid ? 1 : 0)
                           | (hybridSsr ? 2 : 0)
                           | (hybridSsao ? 4 : 0)
                           | (hybridSoftSun ? 8 : 0)
                           | (giBakedValid ? 16 : 0)
                           | (hybridCasSharpen ? 32 : 0)
                           | ((lmBakedValid && lmChartCount > 0) ? 64 : 0)
                           | ((reflBakedValid && reflProbeCount > 0) ? 128 : 0);
        ubo.giGridMin_bakePass = Vec4(giGridMin, float(giBakePassesDone));
        ubo.giGridStep_raysPerProbe = Vec4(giGridStep, float(giBakeRaysPerProbe));
        ubo.giGridDims_flags = Vec4(Vec3(float(GI_GRID_X), float(GI_GRID_Y), float(GI_GRID_Z)), float(hybridFlagsInt));
        ubo.lmReflParams = Vec4(float(LM_ATLAS_SIZE), float(giBakePassesDone), float(lmBakeRaysPerTexel), float(reflProbeCount));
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
        ensureGeneral(gMotionVec);     ensureGeneral(gLightmapUv);
        ensureGeneral(imgLightmap);    ensureGeneral(imgReflAtlas);
        ensureGeneral(imgLmChartId);   ensureGeneral(gReactiveMask);
        ensureGeneral(imgHistRefl[0]); ensureGeneral(imgHistRefl[1]);
        ensureGeneral(imgHdrInput);    ensureGeneral(imgHdrOutput);
        ensureGeneral(imgHud);         ensureGeneral(imgFinal);
        ensureGeneral(imgTaaHist[0]);  ensureGeneral(imgTaaHist[1]);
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

        bool isHybridPass = (renderPipelineMode == RenderPipelineMode::Hybrid && pipeHybrid != VK_NULL_HANDLE);

        // Pass 1: Hardware Rasterized G-Buffer (Zero primary rays!) OR Compute Ray-Traced G-Buffer
        if (isHybridPass && hybridRasterGBuffer && pipeGBufferRaster && rasterFramebuffer && rasterIndexCount > 0) {
            VkClearValue clears[8]{};
            clears[0].color = {{0.0f, 0.0f, 0.0f, 0.0f}};   // gAlbedoMetal
            clears[1].color = {{0.0f, 1.0f, 0.0f, 1.0f}};   // gNormalRough
            clears[2].color = {{0.0f, 0.0f, 0.0f, -1.0f}};  // gWorldPosDepth (w=-1 sky sentinel)
            clears[3].color = {{0.0f, 0.0f, 0.0f, 0.0f}};   // gEmissiveCoat
            clears[4].color = {{1.0f, 0.0f, 0.0f, 0.0f}};   // gDepth
            clears[5].color = {{0.0f, 0.0f, 0.0f, 0.0f}};   // gMotionVec
            clears[6].color = {{0.0f, 0.0f, 0.0f, -1.0f}};  // gLightmapUv (z=0 no lm, w=-1 sky)
            clears[7].depthStencil = {1.0f, 0};              // gRasterZ

            VkRenderPassBeginInfo rpbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            rpbi.renderPass = rasterRenderPass;
            rpbi.framebuffer = rasterFramebuffer;
            rpbi.renderArea = {{0, 0}, {renderW, renderH}};
            rpbi.clearValueCount = 8;
            rpbi.pClearValues = clears;
            vk.vkCmdBeginRenderPass(cmdBuf, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

            VkViewport vp{0.0f, 0.0f, float(renderW), float(renderH), 0.0f, 1.0f};
            VkRect2D sc{{0, 0}, {renderW, renderH}};
            vk.vkCmdSetViewport(cmdBuf, 0, 1, &vp);
            vk.vkCmdSetScissor(cmdBuf, 0, 1, &sc);
            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeGBufferRaster);
            vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
            VkDeviceSize vOff = 0;
            vk.vkCmdBindVertexBuffers(cmdBuf, 0, 1, &rasterVertBuf.buffer, &vOff);
            vk.vkCmdBindIndexBuffer(cmdBuf, rasterIdxBuf.buffer, 0, VK_INDEX_TYPE_UINT32);
            vk.vkCmdDrawIndexed(cmdBuf, rasterIndexCount, 1, 0, 0, 0);
            vk.vkCmdEndRenderPass(cmdBuf);

            VkMemoryBarrier rmb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            rmb.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            rmb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            vk.vkCmdPipelineBarrier(cmdBuf, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &rmb, 0, nullptr, 0, nullptr);
            vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
        } else {
            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeGBuffer);
            vk.vkCmdDispatch(cmdBuf, rgx, rgy, 1);
            computeBarrier();
        }
        writeTs(1);

        // Pass 1.5 (Hybrid Mode): Progressive GPU Multi-Bounce PT Baking (SH Probes + Per-Texel Lightmap + Per-Object Reflections)
        if (isHybridPass && giAutoBakePending && pipeGiBake && giBakePassesDone < giBakeTargetPasses) {
            uint32_t probeGroups = (GI_PROBE_COUNT + 63u) / 64u;
            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeGiBake);
            vk.vkCmdDispatch(cmdBuf, probeGroups, 1, 1);
            if (pipeLmBake && lmChartCount > 0) {
                vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLmBake);
                vk.vkCmdDispatch(cmdBuf, (LM_ATLAS_SIZE + 7u) / 8u, (LM_ATLAS_SIZE + 7u) / 8u, 1);
                lmBakedValid = true;
            }
            if (pipeReflBake && reflProbeCount > 0) {
                vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeReflBake);
                vk.vkCmdDispatch(cmdBuf, (REFL_ATLAS_SIZE + 7u) / 8u, (REFL_ATLAS_SIZE + 7u) / 8u, 1);
                reflBakedValid = true;
            }
            computeBarrier();
            giBakePassesDone++;
            giBakedValid = true;
            if (giBakePassesDone >= giBakeTargetPasses) {
                giAutoBakePending = false;
            }
        }

        // Pass 2: Hybrid Baked-PT Shading OR Pure Multi-Bounce Path Tracing
        if (isHybridPass) {
            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeHybrid);
            vk.vkCmdDispatch(cmdBuf, rgx, rgy, 1);
        } else {
            vk.vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipePathTrace);
            vk.vkCmdDispatch(cmdBuf, rgx, rgy, 1);
        }
        computeBarrier();
        runAddonStage(RS_STAGE_POST_PT);
        writeTs(2);

        // Pass 3: Reconstruction (NVIDIA DLSS Ray Reconstruction -> automatic built-in SVGF fallback)
        bool rrAttempted = false;
        bool rrSucceeded = false;
#ifdef _WIN32
        if (!isHybridPass && reconstructMode == ReconstructMode::DlssRR && sl.isDlssRRActive() && curDebugMode == 0) {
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
        if (!isHybridPass && !rrSucceeded && (reconstructMode == ReconstructMode::NrdReblur || reconstructMode == ReconstructMode::NrdRelax) &&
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
        if (!isHybridPass && !rrSucceeded && reconstructMode != ReconstructMode::Raw && curDebugMode == 0) {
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
                Vec3 r, u, f;
                cam.getBasis(r, u, f);
                float fovRad = cam.fovDeg * 3.14159265f / 180.0f;
                float aspect = float(displayW) / float(displayH);
                GpuImage& srIn = (reconstructMode == ReconstructMode::Raw) ? imgHdrInput : imgHdrOutput;
                auto mkRes = [](const GpuImage& g) {
                    StreamlineBridge::VkResDesc d{};
                    d.image = g.image; d.view = g.view; d.mem = g.memory;
                    d.format = g.format; d.width = g.width; d.height = g.height;
                    return d;
                };
                bool srOk = sl.evaluateDlssSR(
                    cmdBuf, upscalerPreset,
                    mkRes(srIn), mkRes(imgHdrOutput), mkRes(gDepth), mkRes(gMotionVec), mkRes(gReactiveMask),
                    cam.position, r, u, f, fovRad, aspect, jx, jy, currVP, prevVPForSl,
                    resetHist || dlssResetPending || frameIndex == 0
                );
                vk.vkCmdBindDescriptorSets(cmdBuf, VK_PIPELINE_BIND_POINT_COMPUTE, pipeLayout, 0, 1, &descSets[pingPong], 0, nullptr);
                computeBarrier();
                if (srOk) slConstantsSetThisFrame = true;
                if (!srOk && uboBuf.mapped) {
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

        // Layer 3: Frame Generation (pre-ImGui HUDLess tagging for DLSS-G / PrepareV2 dispatch for AMD FSR FG)
        if (!headlessMode && curDebugMode == 0) {
            FrameGenMode effFg = effectiveFrameGenMode();
            if (effFg == FrameGenMode::DlssG && sl.isDlssGActive()) {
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
                                    mkSlRes(imgFinal), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    mkSlRes(gDepth), mkSlRes(gMotionVec),
                                    cam.position, r, u, f, fovRad, aspect, jx, jy,
                                    currVP, prevVPForSl, resetHist || frameIndex == 0);
            } else if (effFg == FrameGenMode::FsrFg && fg.isFsrFgAvailable()) {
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
        vk.vkEndCommandBuffer(cmdBuf);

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
        if (pipePathTrace) vk.vkDestroyPipeline(device, pipePathTrace, nullptr);
        if (pipeGiBake) vk.vkDestroyPipeline(device, pipeGiBake, nullptr);
        if (pipeLmBake) vk.vkDestroyPipeline(device, pipeLmBake, nullptr);
        if (pipeReflBake) vk.vkDestroyPipeline(device, pipeReflBake, nullptr);
        if (pipeHybrid) vk.vkDestroyPipeline(device, pipeHybrid, nullptr);
        if (pipeGBufferRaster) vk.vkDestroyPipeline(device, pipeGBufferRaster, nullptr);
        if (rasterRenderPass) vk.vkDestroyRenderPass(device, rasterRenderPass, nullptr);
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
        if (atlasSampler) vk.vkDestroySampler(device, atlasSampler, nullptr);

        destroyImage(imgLightmap);
        destroyImage(imgReflAtlas);
        destroyImage(imgLmChartId);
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
        destroyBuffer(objBuf);
        destroyBuffer(matBuf);
        destroyBuffer(lightBuf);
        destroyBuffer(bvhBuf);
        destroyBuffer(giProbeBuf);
        destroyBuffer(lmChartBuf);
        destroyBuffer(reflProbeBuf);
        destroyBuffer(rasterVertBuf);
        destroyBuffer(rasterIdxBuf);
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
