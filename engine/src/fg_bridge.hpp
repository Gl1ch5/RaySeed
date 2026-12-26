#pragma once
// RaySeed — Cross-Vendor Frame Generation Bridge (AMD FSR FG Vulkan + Intel XeSS FG probe)
// NVIDIA DLSS-G (2x/3x/4x/6x) is handled inside StreamlineBridge.
//
// AMD FSR Frame Generation (FidelityFX SDK Vulkan API):
//   Dynamically loads optional amd_fidelityfx_*_vk.dll / libamd_fidelityfx_*_vk.so via
//   LoadLibraryA / dlopen using the bundled MIT FFX API headers (zero link-time dependency).
//   Full Vulkan pipeline: FFX swapchain replacement (ffxCreateContextDescFrameGenerationSwapChainVK),
//   FG context (ffxCreateContextDescFrameGeneration), per-frame configure + PrepareV2 + dispatch callback.
//
// Intel XeSS Frame Generation (XeFG):
//   Intel XeSS 2.x/3.x SDK currently ships XeFG for DirectX 12 only (xefg_swapchain_d3d12.h),
//   with no public Vulkan API yet. We probe real libxess_fg exports (xefgSwapChainGetVersion /
//   future xefgSwapChainVkCreateContext) and report "vulkan_unsupported_by_sdk" honestly.

#include "math_types.hpp"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
#else
  #include <dlfcn.h>
#endif
#include <vulkan/vulkan.h>

#include "../external/ffx_api/ffx_api.h"
#include "../external/ffx_api/ffx_framegeneration.h"
#include "../external/ffx_api/vk/ffx_api_framegeneration_vk.h"

namespace aether {

class FgBridge {
public:
    struct VkImageDesc {
        VkImage  image  = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        uint32_t width  = 0;
        uint32_t height = 0;
        VkImageUsageFlags usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    };

    // AMD FSR Frame Generation state
    bool fsrFgDllLoaded = false;
    bool fsrFgContextCreated = false;
    bool fsrFgDispatched = false;
    std::string fsrFgFallbackReason = "missing_dll";

    // Intel XeSS Frame Generation state
    bool xessFgDllLoaded = false;
    bool xessFgContextCreated = false;
    bool xessFgDispatched = false;
    std::string xessFgFallbackReason = "missing_dll";

    bool headlessMode = false;

#ifdef _WIN32
    HMODULE fsrFgLib = nullptr;
    HMODULE xessFgLib = nullptr;
#else
    void* fsrFgLib = nullptr;
    void* xessFgLib = nullptr;
#endif

    // AMD FidelityFX API function pointers (loaded dynamically)
    PfnFfxCreateContext  pFfxCreateContext  = nullptr;
    PfnFfxDestroyContext pFfxDestroyContext = nullptr;
    PfnFfxConfigure      pFfxConfigure      = nullptr;
    PfnFfxQuery          pFfxQuery          = nullptr;
    PfnFfxDispatch       pFfxDispatch       = nullptr;

    // AMD FSR FG Vulkan runtime contexts & swapchain replacement table
    ffxContext fsrSwapchainCtx = nullptr;
    ffxContext fsrFgCtx        = nullptr;
    ffxQueryDescSwapchainReplacementFunctionsVK fsrSwapFuncs{};
    VkSwapchainKHR fsrSwapchainHandle = VK_NULL_HANDLE;
    uint64_t fsrFgFrameId = 0;

    // Saved Vulkan handles (no direct vkGetDeviceProcAddr linkage!)
    VkInstance              vkInstance           = VK_NULL_HANDLE;
    VkPhysicalDevice        vkPhysDevice         = VK_NULL_HANDLE;
    VkDevice                vkDevice             = VK_NULL_HANDLE;
    PFN_vkGetDeviceProcAddr pVkGetDeviceProcAddr = nullptr;
    VkQueue                 vkQueue              = VK_NULL_HANDLE;
    uint32_t                vkQueueFamily        = 0;

    bool isFsrFgDllReady() const {
        return !headlessMode && fsrFgDllLoaded &&
               pFfxCreateContext && pFfxDestroyContext && pFfxConfigure && pFfxQuery && pFfxDispatch;
    }

    bool isFsrSwapchainActive() const {
        return fsrSwapchainCtx != nullptr && fsrSwapchainHandle != VK_NULL_HANDLE &&
               fsrSwapFuncs.pOutAcquireNextImageKHR != nullptr &&
               fsrSwapFuncs.pOutQueuePresentKHR != nullptr &&
               fsrSwapFuncs.pOutGetSwapchainImagesKHR != nullptr;
    }

    bool isFsrFgAvailable() const {
        return !headlessMode && fsrFgDllLoaded && fsrFgContextCreated && isFsrSwapchainActive() && fsrFgCtx != nullptr;
    }

    bool isXessFgAvailable() const {
        return !headlessMode && xessFgDllLoaded && xessFgContextCreated;
    }

    static FfxApiResource makeFfxImageResource(const VkImageDesc& d, uint32_t ffxState) {
        if (d.image == VK_NULL_HANDLE || d.width == 0 || d.height == 0) {
            FfxApiResource empty{};
            return empty;
        }
        VkImageCreateInfo ci{};
        ci.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = d.format;
        ci.extent = {d.width, d.height, 1};
        ci.mipLevels = 1;
        ci.arrayLayers = 1;
        ci.usage = d.usage;
        FfxApiResourceDescription desc = ffxApiGetImageResourceDescriptionVK(d.image, ci, 0);
        return ffxApiGetResourceVK(reinterpret_cast<void*>(d.image), desc, ffxState);
    }

    static ffxReturnCode_t fsrFgDispatchCallback(ffxDispatchDescFrameGeneration* params, void* pUserCtx) {
        auto* self = static_cast<FgBridge*>(pUserCtx);
        if (!self || !self->pFfxDispatch || !self->fsrFgCtx || !params) {
            return FFX_API_RETURN_ERROR_PARAMETER;
        }
        return self->pFfxDispatch(&self->fsrFgCtx, &params->header);
    }

    bool init(VkInstance inst, VkPhysicalDevice phys, VkDevice dev,
              PFN_vkGetDeviceProcAddr getDeviceProcAddr, VkQueue q, uint32_t qFamily,
              bool isHeadless) {
        shutdown();
        vkInstance = inst;
        vkPhysDevice = phys;
        vkDevice = dev;
        pVkGetDeviceProcAddr = getDeviceProcAddr;
        vkQueue = q;
        vkQueueFamily = qFamily;
        headlessMode = isHeadless;

        if (isHeadless) {
            fsrFgFallbackReason = "headless";
            xessFgFallbackReason = "headless";
            return false;
        }

        // 1. Probe AMD FidelityFX SDK Vulkan Frame Generation DLL / SO
#ifdef _WIN32
        const char* fsrFgCandidates[] = {
            "amd_fidelityfx_framegeneration_vk.dll",
            "engine/bin/amd_fidelityfx_framegeneration_vk.dll",
            "amd_fidelityfx_loader_vk.dll",
            "engine/bin/amd_fidelityfx_loader_vk.dll",
            "amd_fidelityfx_vk.dll",
            "engine/bin/amd_fidelityfx_vk.dll"
        };
        for (const char* path : fsrFgCandidates) {
            HMODULE mod = LoadLibraryA(path);
            if (!mod) continue;
            auto fnCreate  = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(mod, "ffxCreateContext"));
            auto fnDestroy = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(mod, "ffxDestroyContext"));
            auto fnConfig  = reinterpret_cast<PfnFfxConfigure>(GetProcAddress(mod, "ffxConfigure"));
            auto fnQuery   = reinterpret_cast<PfnFfxQuery>(GetProcAddress(mod, "ffxQuery"));
            auto fnDisp    = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(mod, "ffxDispatch"));
            if (fnCreate && fnDestroy && fnConfig && fnQuery && fnDisp) {
                fsrFgLib = mod;
                pFfxCreateContext  = fnCreate;
                pFfxDestroyContext = fnDestroy;
                pFfxConfigure      = fnConfig;
                pFfxQuery          = fnQuery;
                pFfxDispatch       = fnDisp;
                fsrFgDllLoaded = true;
                fsrFgFallbackReason.clear();
                std::cout << "[RaySeed FG] Loaded AMD FFX Vulkan runtime: " << path << "\n";
                break;
            }
            FreeLibrary(mod);
        }
#else
        const char* fsrFgCandidates[] = {
            "libamd_fidelityfx_framegeneration_vk.so",
            "./engine/bin/libamd_fidelityfx_framegeneration_vk.so",
            "libamd_fidelityfx_loader_vk.so",
            "./engine/bin/libamd_fidelityfx_loader_vk.so",
            "libamd_fidelityfx_vk.so",
            "./engine/bin/libamd_fidelityfx_vk.so"
        };
        for (const char* path : fsrFgCandidates) {
            void* mod = dlopen(path, RTLD_NOW | RTLD_LOCAL);
            if (!mod) continue;
            auto fnCreate  = reinterpret_cast<PfnFfxCreateContext>(dlsym(mod, "ffxCreateContext"));
            auto fnDestroy = reinterpret_cast<PfnFfxDestroyContext>(dlsym(mod, "ffxDestroyContext"));
            auto fnConfig  = reinterpret_cast<PfnFfxConfigure>(dlsym(mod, "ffxConfigure"));
            auto fnQuery   = reinterpret_cast<PfnFfxQuery>(dlsym(mod, "ffxQuery"));
            auto fnDisp    = reinterpret_cast<PfnFfxDispatch>(dlsym(mod, "ffxDispatch"));
            if (fnCreate && fnDestroy && fnConfig && fnQuery && fnDisp) {
                fsrFgLib = mod;
                pFfxCreateContext  = fnCreate;
                pFfxDestroyContext = fnDestroy;
                pFfxConfigure      = fnConfig;
                pFfxQuery          = fnQuery;
                pFfxDispatch       = fnDisp;
                fsrFgDllLoaded = true;
                fsrFgFallbackReason.clear();
                std::cout << "[RaySeed FG] Loaded AMD FFX Vulkan runtime: " << path << "\n";
                break;
            }
            dlclose(mod);
        }
#endif
        if (!fsrFgDllLoaded) {
            fsrFgFallbackReason = "missing_dll";
        }

        // 2. Probe Intel XeSS Frame Generation DLL / SO
        // Note: Intel XeSS SDK 2.x/3.x only provides DirectX 12 XeFG (xefg_swapchain_d3d12.h),
        // with no public Vulkan backend yet. Probe real exports and report honestly.
#ifdef _WIN32
        const char* xessFgCandidates[] = {
            "libxess_fg.dll",
            "engine/bin/libxess_fg.dll"
        };
        for (const char* path : xessFgCandidates) {
            xessFgLib = LoadLibraryA(path);
            if (xessFgLib) {
                xessFgDllLoaded = true;
                void* pVkEntry = reinterpret_cast<void*>(GetProcAddress(xessFgLib, "xefgSwapChainVkCreateContext"));
                if (!pVkEntry) {
                    pVkEntry = reinterpret_cast<void*>(GetProcAddress(xessFgLib, "xefgSwapChainVulkanCreateContext"));
                }
                xessFgContextCreated = false;
                xessFgFallbackReason = pVkEntry ? "init_failed" : "vulkan_unsupported_by_sdk";
                std::cout << "[RaySeed FG] Loaded " << path
                          << " (Vulkan XeFG: " << xessFgFallbackReason << ")\n";
                break;
            }
        }
#else
        const char* xessFgCandidates[] = {
            "libxess_fg.so",
            "./engine/bin/libxess_fg.so"
        };
        for (const char* path : xessFgCandidates) {
            xessFgLib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
            if (xessFgLib) {
                xessFgDllLoaded = true;
                void* pVkEntry = dlsym(xessFgLib, "xefgSwapChainVkCreateContext");
                if (!pVkEntry) pVkEntry = dlsym(xessFgLib, "xefgSwapChainVulkanCreateContext");
                xessFgContextCreated = false;
                xessFgFallbackReason = pVkEntry ? "init_failed" : "vulkan_unsupported_by_sdk";
                std::cout << "[RaySeed FG] Loaded " << path
                          << " (Vulkan XeFG: " << xessFgFallbackReason << ")\n";
                break;
            }
        }
#endif
        if (!xessFgDllLoaded) {
            xessFgFallbackReason = "missing_dll";
        }

        return isFsrFgDllReady();
    }

    // Create FFX Vulkan Frame Generation replacement swapchain + FG effect context
    bool createFsrSwapchain(const VkSwapchainCreateInfoKHR& sci,
                            uint32_t renderW, uint32_t renderH,
                            VkFormat hudlessFmt,
                            VkSwapchainKHR& outSwapchain) {
        if (!isFsrFgDllReady() || vkDevice == VK_NULL_HANDLE || vkPhysDevice == VK_NULL_HANDLE || !pVkGetDeviceProcAddr) {
            return false;
        }
        destroyFsrSwapchain(outSwapchain);

        VkQueueInfoFFXAPI qInfo{};
        qInfo.queue = vkQueue;
        qInfo.familyIndex = vkQueueFamily;
        qInfo.submitFunc = nullptr;

        ffxCreateContextDescFrameGenerationSwapChainVersionVK scVer{};
        scVer.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_VERSION_VK;
        scVer.header.pNext = nullptr;
        scVer.version = FFX_FRAMEGENERATION_SWAPCHAIN_VK_VERSION;

        ffxCreateContextDescFrameGenerationSwapChainVK scDesc{};
        scDesc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FGSWAPCHAIN_VK;
        scDesc.header.pNext = &scVer.header;
        scDesc.physicalDevice = vkPhysDevice;
        scDesc.device = vkDevice;
        scDesc.swapchain = &outSwapchain;
        scDesc.allocator = nullptr;
        scDesc.createInfo = sci;
        scDesc.gameQueue = qInfo;
        scDesc.asyncComputeQueue = qInfo;
        scDesc.presentQueue = qInfo;
        scDesc.imageAcquireQueue = qInfo;

        ffxReturnCode_t rc = pFfxCreateContext(&fsrSwapchainCtx, &scDesc.header, nullptr);
        if (rc != FFX_API_RETURN_OK || !fsrSwapchainCtx || outSwapchain == VK_NULL_HANDLE) {
            std::cerr << "[RaySeed FG] AMD FFX swapchain context creation failed (rc=" << rc << ")\n";
            fsrSwapchainCtx = nullptr;
            fsrFgContextCreated = false;
            fsrFgFallbackReason = "swapchain_init_failed";
            return false;
        }

        std::memset(&fsrSwapFuncs, 0, sizeof(fsrSwapFuncs));
        fsrSwapFuncs.header.type = FFX_API_QUERY_DESC_TYPE_FGSWAPCHAIN_FUNCTIONS_VK;
        fsrSwapFuncs.header.pNext = nullptr;
        rc = pFfxQuery(&fsrSwapchainCtx, &fsrSwapFuncs.header);
        if (rc != FFX_API_RETURN_OK ||
            !fsrSwapFuncs.pOutGetSwapchainImagesKHR ||
            !fsrSwapFuncs.pOutAcquireNextImageKHR ||
            !fsrSwapFuncs.pOutQueuePresentKHR) {
            std::cerr << "[RaySeed FG] AMD FFX swapchain replacement query failed (rc=" << rc << ")\n";
            fsrSwapchainHandle = outSwapchain;
            destroyFsrSwapchain(outSwapchain);
            fsrFgFallbackReason = "swapchain_query_failed";
            return false;
        }
        fsrSwapchainHandle = outSwapchain;

        // Create Frame Generation effect context bound to this Vulkan device
        ffxCreateBackendVKDesc backendDesc{};
        backendDesc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
        backendDesc.header.pNext = nullptr;
        backendDesc.deviceContext.vkDevice = vkDevice;
        backendDesc.deviceContext.vkPhysicalDevice = vkPhysDevice;
        backendDesc.deviceContext.vkDeviceProcAddr = pVkGetDeviceProcAddr;

        ffxCreateContextDescFrameGenerationVersion fgVer{};
        fgVer.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;
        fgVer.header.pNext = &backendDesc.header;
        fgVer.version = FFX_FRAMEGENERATION_VERSION;

        ffxCreateContextDescFrameGenerationHudless hudlessDesc{};
        hudlessDesc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_HUDLESS;
        hudlessDesc.header.pNext = &fgVer.header;
        hudlessDesc.hudlessBackBufferFormat = ffxApiGetSurfaceFormatVK(hudlessFmt);

        ffxCreateContextDescFrameGeneration fgDesc{};
        fgDesc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
        fgDesc.header.pNext = (hudlessDesc.hudlessBackBufferFormat != FFX_API_SURFACE_FORMAT_UNKNOWN)
                              ? &hudlessDesc.header : &fgVer.header;
        fgDesc.flags = 0;
        if (renderW == sci.imageExtent.width && renderH == sci.imageExtent.height) {
            fgDesc.flags |= FFX_FRAMEGENERATION_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS;
        }
        fgDesc.displaySize = {sci.imageExtent.width, sci.imageExtent.height};
        fgDesc.maxRenderSize = {std::max(1u, renderW), std::max(1u, renderH)};
        fgDesc.backBufferFormat = ffxApiGetSurfaceFormatVK(sci.imageFormat);

        rc = pFfxCreateContext(&fsrFgCtx, &fgDesc.header, nullptr);
        if (rc != FFX_API_RETURN_OK || !fsrFgCtx) {
            // Fallback: try deprecated VK backend descriptor for FSR 3.1.4 DLLs
            ffxCreateBackendVKDesc_DEPRECATED legacyBackend{};
            legacyBackend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK_DEPRECATED;
            legacyBackend.header.pNext = nullptr;
            legacyBackend.vkDevice = vkDevice;
            legacyBackend.vkPhysicalDevice = vkPhysDevice;
            legacyBackend.vkDeviceProcAddr = pVkGetDeviceProcAddr;
            fgDesc.header.pNext = &legacyBackend.header;
            rc = pFfxCreateContext(&fsrFgCtx, &fgDesc.header, nullptr);
        }

        if (rc != FFX_API_RETURN_OK || !fsrFgCtx) {
            std::cerr << "[RaySeed FG] AMD FFX FrameGeneration context creation failed (rc=" << rc << ")\n";
            destroyFsrSwapchain(outSwapchain);
            fsrFgFallbackReason = "context_init_failed";
            return false;
        }

        fsrFgContextCreated = true;
        fsrFgDispatched = false;
        fsrFgFrameId = 0;
        fsrFgFallbackReason.clear();
        std::cout << "[RaySeed FG] AMD FSR Frame Generation Vulkan context READY ("
                  << sci.imageExtent.width << "x" << sci.imageExtent.height << ")\n";
        return true;
    }

    void destroyFsrSwapchain(VkSwapchainKHR& swapchain) {
        if (fsrFgCtx && pFfxDestroyContext) {
            pFfxDestroyContext(&fsrFgCtx, nullptr);
            fsrFgCtx = nullptr;
        }
        if (fsrSwapchainCtx && pFfxDestroyContext) {
            if (pFfxDispatch) {
                ffxDispatchDescFrameGenerationSwapChainWaitForPresentsVK waitDesc{};
                waitDesc.header.type = FFX_API_DISPATCH_DESC_TYPE_FGSWAPCHAIN_WAIT_FOR_PRESENTS_VK;
                waitDesc.header.pNext = nullptr;
                pFfxDispatch(&fsrSwapchainCtx, &waitDesc.header);
            }
            pFfxDestroyContext(&fsrSwapchainCtx, nullptr);
            fsrSwapchainCtx = nullptr;
            if (fsrSwapFuncs.pOutDestroySwapchainFFXAPI && swapchain != VK_NULL_HANDLE) {
                fsrSwapFuncs.pOutDestroySwapchainFFXAPI(vkDevice, swapchain, nullptr, fsrSwapchainHandle);
                swapchain = VK_NULL_HANDLE;
            }
        }
        std::memset(&fsrSwapFuncs, 0, sizeof(fsrSwapFuncs));
        fsrSwapchainHandle = VK_NULL_HANDLE;
        fsrFgContextCreated = false;
        fsrFgDispatched = false;
    }

    VkResult vkGetSwapchainImages(uint32_t* count, VkImage* images) const {
        if (!isFsrSwapchainActive()) return VK_ERROR_INITIALIZATION_FAILED;
        return fsrSwapFuncs.pOutGetSwapchainImagesKHR(vkDevice, fsrSwapchainHandle, count, images);
    }

    VkResult vkAcquireNextImage(uint64_t timeout, VkSemaphore sem, VkFence fence, uint32_t* imgIdx) const {
        if (!isFsrSwapchainActive()) return VK_ERROR_INITIALIZATION_FAILED;
        return fsrSwapFuncs.pOutAcquireNextImageKHR(vkDevice, fsrSwapchainHandle, timeout, sem, fence, imgIdx);
    }

    VkResult vkQueuePresent(VkQueue q, const VkPresentInfoKHR* pi) const {
        if (!isFsrSwapchainActive()) return VK_ERROR_INITIALIZATION_FAILED;
        return fsrSwapFuncs.pOutQueuePresentKHR(q, pi);
    }

    bool dispatchFsrFgPrepare(VkCommandBuffer cmd,
                              bool enable,
                              const VkImageDesc& hudlessColor,
                              const VkImageDesc& depthImg,
                              const VkImageDesc& mvecImg,
                              uint32_t renderW, uint32_t renderH,
                              uint32_t displayW, uint32_t displayH,
                              float jitterX, float jitterY,
                              float frameTimeMs,
                              bool reset,
                              float fovRad,
                              const Vec3& camPos, const Vec3& camRight, const Vec3& camUp, const Vec3& camFwd) {
        if (!isFsrFgAvailable() || !pFfxConfigure || !pFfxDispatch) {
            fsrFgDispatched = false;
            return false;
        }

        uint64_t fid = ++fsrFgFrameId;

        ffxConfigureDescFrameGeneration cfg{};
        cfg.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
        cfg.header.pNext = nullptr;
        cfg.swapChain = reinterpret_cast<void*>(fsrSwapchainHandle);
        cfg.presentCallback = nullptr;
        cfg.presentCallbackUserContext = nullptr;
        cfg.frameGenerationCallback = enable ? &FgBridge::fsrFgDispatchCallback : nullptr;
        cfg.frameGenerationCallbackUserContext = this;
        cfg.frameGenerationEnabled = enable;
        cfg.allowAsyncWorkloads = false;
        cfg.HUDLessColor = makeFfxImageResource(hudlessColor, FFX_API_RESOURCE_STATE_COPY_SRC);
        cfg.flags = 0;
        cfg.onlyPresentGenerated = false;
        cfg.generationRect = {0, 0, int32_t(displayW), int32_t(displayH)};
        cfg.frameID = fid;

        ffxReturnCode_t rcCfg = pFfxConfigure(&fsrFgCtx, &cfg.header);
        if (rcCfg != FFX_API_RETURN_OK) {
            fsrFgDispatched = false;
            fsrFgFallbackReason = "configure_failed";
            return false;
        }

        if (!enable) {
            fsrFgDispatched = false;
            return true;
        }

        ffxDispatchDescFrameGenerationPrepareV2 prep{};
        prep.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;
        prep.header.pNext = nullptr;
        prep.frameID = fid;
        prep.flags = 0;
        prep.commandList = reinterpret_cast<void*>(cmd);
        prep.renderSize = {renderW, renderH};
        prep.jitterOffset = {jitterX, jitterY};
        // RaySeed stores motion vectors in UV space (currUV - prevUV); convert to pixel space
        prep.motionVectorScale = {float(renderW), float(renderH)};
        prep.frameTimeDelta = std::max(0.1f, frameTimeMs);
        prep.reset = reset;
        prep.cameraNear = 0.1f;
        prep.cameraFar = 600.0f;
        prep.cameraFovAngleVertical = fovRad;
        prep.viewSpaceToMetersFactor = 1.0f;
        prep.depth = makeFfxImageResource(depthImg, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        prep.motionVectors = makeFfxImageResource(mvecImg, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        prep.cameraPosition[0] = camPos.x;   prep.cameraPosition[1] = camPos.y;   prep.cameraPosition[2] = camPos.z;
        prep.cameraUp[0]       = camUp.x;    prep.cameraUp[1]       = camUp.y;    prep.cameraUp[2]       = camUp.z;
        prep.cameraRight[0]    = camRight.x; prep.cameraRight[1]    = camRight.y; prep.cameraRight[2]    = camRight.z;
        prep.cameraForward[0]  = camFwd.x;   prep.cameraForward[1]  = camFwd.y;   prep.cameraForward[2]  = camFwd.z;

        ffxReturnCode_t rcPrep = pFfxDispatch(&fsrFgCtx, &prep.header);
        if (rcPrep != FFX_API_RETURN_OK) {
            // Fallback to Prepare v1 + CameraInfo for older FSR 3.1.4 DLLs
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#elif defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#endif
            ffxDispatchDescFrameGenerationPrepareCameraInfo camInfo{};
            camInfo.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_CAMERAINFO;
            camInfo.header.pNext = nullptr;
            std::memcpy(camInfo.cameraPosition, prep.cameraPosition, sizeof(camInfo.cameraPosition));
            std::memcpy(camInfo.cameraUp,       prep.cameraUp,       sizeof(camInfo.cameraUp));
            std::memcpy(camInfo.cameraRight,    prep.cameraRight,    sizeof(camInfo.cameraRight));
            std::memcpy(camInfo.cameraForward,  prep.cameraForward,  sizeof(camInfo.cameraForward));

            ffxDispatchDescFrameGenerationPrepare prepV1{};
            prepV1.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE;
            prepV1.header.pNext = &camInfo.header;
            prepV1.frameID = fid;
            prepV1.flags = 0;
            prepV1.commandList = prep.commandList;
            prepV1.renderSize = prep.renderSize;
            prepV1.jitterOffset = prep.jitterOffset;
            prepV1.motionVectorScale = prep.motionVectorScale;
            prepV1.frameTimeDelta = prep.frameTimeDelta;
            prepV1.unused_reset = reset;
            prepV1.cameraNear = prep.cameraNear;
            prepV1.cameraFar = prep.cameraFar;
            prepV1.cameraFovAngleVertical = prep.cameraFovAngleVertical;
            prepV1.viewSpaceToMetersFactor = prep.viewSpaceToMetersFactor;
            prepV1.depth = prep.depth;
            prepV1.motionVectors = prep.motionVectors;

            rcPrep = pFfxDispatch(&fsrFgCtx, &prepV1.header);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif
        }

        fsrFgDispatched = (rcPrep == FFX_API_RETURN_OK);
        if (!fsrFgDispatched) {
            fsrFgFallbackReason = "dispatch_failed";
        }
        return fsrFgDispatched;
    }

    void shutdown() {
        VkSwapchainKHR tmp = fsrSwapchainHandle;
        destroyFsrSwapchain(tmp);
#ifdef _WIN32
        if (fsrFgLib)  { FreeLibrary(fsrFgLib);  fsrFgLib = nullptr; }
        if (xessFgLib) { FreeLibrary(xessFgLib); xessFgLib = nullptr; }
#else
        if (fsrFgLib)  { dlclose(fsrFgLib);  fsrFgLib = nullptr; }
        if (xessFgLib) { dlclose(xessFgLib); xessFgLib = nullptr; }
#endif
        pFfxCreateContext = nullptr;
        pFfxDestroyContext = nullptr;
        pFfxConfigure = nullptr;
        pFfxQuery = nullptr;
        pFfxDispatch = nullptr;
        fsrFgDllLoaded = fsrFgContextCreated = fsrFgDispatched = false;
        xessFgDllLoaded = xessFgContextCreated = xessFgDispatched = false;
        vkInstance = VK_NULL_HANDLE;
        vkPhysDevice = VK_NULL_HANDLE;
        vkDevice = VK_NULL_HANDLE;
        pVkGetDeviceProcAddr = nullptr;
        vkQueue = VK_NULL_HANDLE;
        vkQueueFamily = 0;
    }
};

} // namespace aether
