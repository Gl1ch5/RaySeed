#pragma once
// RaySeed — Cross-Vendor Upscaler Bridge (AMD FSR Vulkan + Intel XeSS Vulkan)
// Dynamically loads bundled optional SDK libraries via LoadLibraryA (Windows) or dlopen (Linux)
// using vendored MIT C headers (zero link-time dependency, enabled out of the box).
// GPU contexts are created lazily on first dispatch so startup stays instant.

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
#include "../external/ffx_api/ffx_upscale.h"
#include "../external/ffx_api/vk/ffx_api_vk.h"
#include "../external/xess/xess_vk.h"

namespace aether {

// Legacy alias kept for compatibility with existing configs/scripts
enum class FsrQualityMode : uint32_t {
    NativeAA = 0,
    Quality = 1,
    Balanced = 2,
    Performance = 3,
    UltraPerformance = 4
};

inline const char* fsrQualityModeName(FsrQualityMode m) {
    switch (m) {
        case FsrQualityMode::NativeAA:         return "Native AA";
        case FsrQualityMode::Quality:          return "Quality";
        case FsrQualityMode::Balanced:         return "Balanced";
        case FsrQualityMode::Performance:      return "Performance";
        case FsrQualityMode::UltraPerformance: return "Ultra Perf";
        default:                               return "Quality";
    }
}

class UpscalerBridge {
public:
    struct VkImageDesc {
        VkImage     image  = VK_NULL_HANDLE;
        VkImageView view   = VK_NULL_HANDLE;
        VkFormat    format = VK_FORMAT_UNDEFINED;
        uint32_t    width  = 0;
        uint32_t    height = 0;
        VkImageUsageFlags usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    };

    UpscalerMode activeMode = UpscalerMode::Taa;
    UpscalerPreset preset = UpscalerPreset::NativeAA;
    FsrQualityMode fsrQuality = FsrQualityMode::Quality;

    // AMD FSR state
    bool fsrDllLoaded = false;
    bool fsrContextCreated = false;
    bool fsrDispatched = false;
    bool fsrInitFailed = false;
    std::string fsrVersionLabel = "Unavailable";
    std::string fsrFallbackReason = "missing_dll";

    // Intel XeSS state
    bool xessDllLoaded = false;
    bool xessContextCreated = false;
    bool xessDispatched = false;
    bool xessInitFailed = false;
    std::string xessVersionLabel = "Unavailable";
    std::string xessFallbackReason = "missing_dll";

#ifdef _WIN32
    HMODULE fsrLoaderLib = nullptr;
    HMODULE xessLib = nullptr;
#else
    void* fsrLoaderLib = nullptr;
    void* xessLib = nullptr;
#endif

    // Saved Vulkan handles for lazy context creation
    VkInstance              vkInstance           = VK_NULL_HANDLE;
    VkPhysicalDevice        vkPhysDevice         = VK_NULL_HANDLE;
    VkDevice                vkDevice             = VK_NULL_HANDLE;
    PFN_vkGetDeviceProcAddr pVkGetDeviceProcAddr = nullptr;
    VkPipelineCache         vkPipelineCache      = VK_NULL_HANDLE;

    // AMD FFX API function pointers + context
    PfnFfxCreateContext  pFfxCreateContext  = nullptr;
    PfnFfxDestroyContext pFfxDestroyContext = nullptr;
    PfnFfxDispatch       pFfxDispatch       = nullptr;
    PfnFfxQuery          pFfxQuery          = nullptr;
    ffxContext fsrCtx = nullptr;
    uint32_t fsrCtxRenderW = 0, fsrCtxRenderH = 0;
    uint32_t fsrCtxDisplayW = 0, fsrCtxDisplayH = 0;

    // Intel XeSS Vulkan function pointers + context
    using PFn_xessVKCreateContext  = xess_result_t (*)(VkInstance, VkPhysicalDevice, VkDevice, xess_context_handle_t*);
    using PFn_xessDestroyContext   = xess_result_t (*)(xess_context_handle_t);
    using PFn_xessVKInit           = xess_result_t (*)(xess_context_handle_t, const xess_vk_init_params_t*);
    using PFn_xessVKExecute        = xess_result_t (*)(xess_context_handle_t, VkCommandBuffer, const xess_vk_execute_params_t*);
    using PFn_xessSetVelocityScale = xess_result_t (*)(xess_context_handle_t, float, float);

    PFn_xessVKCreateContext  pXessVkCreateContext  = nullptr;
    PFn_xessDestroyContext   pXessDestroyContext   = nullptr;
    PFn_xessVKInit           pXessVkInit           = nullptr;
    PFn_xessVKExecute        pXessVkExecute        = nullptr;
    PFn_xessSetVelocityScale pXessSetVelocityScale = nullptr;
    xess_context_handle_t xessCtx = nullptr;
    uint32_t xessCtxDisplayW = 0, xessCtxDisplayH = 0;
    UpscalerPreset xessCtxPreset = UpscalerPreset::NativeAA;

    bool isFsrAvailable() const {
        return fsrDllLoaded && !fsrInitFailed;
    }

    bool isXessAvailable() const {
        return xessDllLoaded && !xessInitFailed;
    }

    static float scaleFactorForPreset(UpscalerPreset p) {
        switch (p) {
            case UpscalerPreset::NativeAA:         return 1.0f;
            case UpscalerPreset::Quality:          return 1.0f / 1.5f;
            case UpscalerPreset::Balanced:         return 1.0f / 1.7f;
            case UpscalerPreset::Performance:      return 1.0f / 2.0f;
            default:                               return 1.0f;
        }
    }

    static float fsrScaleFactor(FsrQualityMode q) {
        return scaleFactorForPreset(static_cast<UpscalerPreset>(q));
    }

    static xess_quality_settings_t toXessQuality(UpscalerPreset p) {
        switch (p) {
            case UpscalerPreset::NativeAA:    return XESS_QUALITY_SETTING_AA;
            case UpscalerPreset::Quality:     return XESS_QUALITY_SETTING_QUALITY;
            case UpscalerPreset::Balanced:    return XESS_QUALITY_SETTING_BALANCED;
            case UpscalerPreset::Performance: return XESS_QUALITY_SETTING_PERFORMANCE;
            default:                          return XESS_QUALITY_SETTING_QUALITY;
        }
    }

    void computeRenderResolution(UpscalerMode mode, UpscalerPreset pr,
                                 uint32_t displayW, uint32_t displayH,
                                 uint32_t& outRenderW, uint32_t& outRenderH) const {
        if ((mode == UpscalerMode::Fsr && isFsrAvailable()) ||
            (mode == UpscalerMode::XeSS && isXessAvailable())) {
            float sc = scaleFactorForPreset(pr);
            outRenderW = std::max(320u, uint32_t(displayW * sc) & ~1u);
            outRenderH = std::max(180u, uint32_t(displayH * sc) & ~1u);
            return;
        }
        outRenderW = displayW;
        outRenderH = displayH;
    }

    bool init(VkInstance inst, VkPhysicalDevice phys, VkDevice dev,
              PFN_vkGetDeviceProcAddr getDeviceProcAddr = nullptr,
              VkPipelineCache pipeCache = VK_NULL_HANDLE) {
        shutdown();
        vkInstance = inst;
        vkPhysDevice = phys;
        vkDevice = dev;
        pVkGetDeviceProcAddr = getDeviceProcAddr;
        vkPipelineCache = pipeCache;

        // 1. Fast DLL probe for AMD FidelityFX / FSR Vulkan runtime (GPU context created lazily on first use)
#ifdef _WIN32
        const char* fsrCandidates[] = {
            "amd_fidelityfx_upscaler_vk.dll",
            "engine/bin/amd_fidelityfx_upscaler_vk.dll",
            "amd_fidelityfx_loader_vk.dll",
            "engine/bin/amd_fidelityfx_loader_vk.dll",
            "amd_fidelityfx_vk.dll",
            "engine/bin/amd_fidelityfx_vk.dll"
        };
        for (const char* path : fsrCandidates) {
            fsrLoaderLib = LoadLibraryA(path);
            if (fsrLoaderLib) {
                pFfxCreateContext  = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(fsrLoaderLib, "ffxCreateContext"));
                pFfxDestroyContext = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(fsrLoaderLib, "ffxDestroyContext"));
                pFfxDispatch       = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(fsrLoaderLib, "ffxDispatch"));
                pFfxQuery          = reinterpret_cast<PfnFfxQuery>(GetProcAddress(fsrLoaderLib, "ffxQuery"));
                if (pFfxCreateContext && pFfxDestroyContext && pFfxDispatch && pFfxQuery) {
                    fsrDllLoaded = true;
                    fsrVersionLabel = "FSR SDK Vulkan";
                    fsrFallbackReason.clear();
                    std::cout << "[RaySeed Upscaler] Loaded " << path << " (FSR SDK Vulkan ready)\n";
                    break;
                }
                FreeLibrary(fsrLoaderLib);
                fsrLoaderLib = nullptr;
            }
        }
#else
        const char* fsrCandidates[] = {
            "libamd_fidelityfx_upscaler_vk.so",
            "./engine/bin/libamd_fidelityfx_upscaler_vk.so",
            "libamd_fidelityfx_loader_vk.so",
            "./engine/bin/libamd_fidelityfx_loader_vk.so",
            "libamd_fidelityfx_vk.so",
            "./engine/bin/libamd_fidelityfx_vk.so"
        };
        for (const char* path : fsrCandidates) {
            fsrLoaderLib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
            if (fsrLoaderLib) {
                pFfxCreateContext  = reinterpret_cast<PfnFfxCreateContext>(dlsym(fsrLoaderLib, "ffxCreateContext"));
                pFfxDestroyContext = reinterpret_cast<PfnFfxDestroyContext>(dlsym(fsrLoaderLib, "ffxDestroyContext"));
                pFfxDispatch       = reinterpret_cast<PfnFfxDispatch>(dlsym(fsrLoaderLib, "ffxDispatch"));
                pFfxQuery          = reinterpret_cast<PfnFfxQuery>(dlsym(fsrLoaderLib, "ffxQuery"));
                if (pFfxCreateContext && pFfxDestroyContext && pFfxDispatch && pFfxQuery) {
                    fsrDllLoaded = true;
                    fsrVersionLabel = "FSR SDK Vulkan";
                    fsrFallbackReason.clear();
                    std::cout << "[RaySeed Upscaler] Loaded " << path << " (FSR SDK Vulkan ready)\n";
                    break;
                }
                dlclose(fsrLoaderLib);
                fsrLoaderLib = nullptr;
            }
        }
#endif
        if (!fsrDllLoaded) {
            fsrVersionLabel = "Unavailable";
            fsrFallbackReason = "missing_dll";
        }

        // 2. Fast DLL probe for Intel XeSS Vulkan runtime (GPU context created lazily on first use)
#ifdef _WIN32
        const char* xessCandidates[] = {
            "libxess.dll",
            "engine/bin/libxess.dll"
        };
        for (const char* path : xessCandidates) {
            xessLib = LoadLibraryA(path);
            if (xessLib) {
                pXessVkCreateContext  = reinterpret_cast<PFn_xessVKCreateContext>(GetProcAddress(xessLib, "xessVKCreateContext"));
                pXessDestroyContext   = reinterpret_cast<PFn_xessDestroyContext>(GetProcAddress(xessLib, "xessDestroyContext"));
                pXessVkInit           = reinterpret_cast<PFn_xessVKInit>(GetProcAddress(xessLib, "xessVKInit"));
                pXessVkExecute        = reinterpret_cast<PFn_xessVKExecute>(GetProcAddress(xessLib, "xessVKExecute"));
                pXessSetVelocityScale = reinterpret_cast<PFn_xessSetVelocityScale>(GetProcAddress(xessLib, "xessSetVelocityScale"));
                if (pXessVkCreateContext && pXessDestroyContext && pXessVkInit && pXessVkExecute) {
                    xessDllLoaded = true;
                    xessVersionLabel = "XeSS Vulkan";
                    xessFallbackReason.clear();
                    std::cout << "[RaySeed Upscaler] Loaded " << path << " (XeSS Vulkan ready)\n";
                    break;
                }
                FreeLibrary(xessLib);
                xessLib = nullptr;
            }
        }
#else
        const char* xessCandidates[] = {
            "libxess.so",
            "./engine/bin/libxess.so"
        };
        for (const char* path : xessCandidates) {
            xessLib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
            if (xessLib) {
                pXessVkCreateContext  = reinterpret_cast<PFn_xessVKCreateContext>(dlsym(xessLib, "xessVKCreateContext"));
                pXessDestroyContext   = reinterpret_cast<PFn_xessDestroyContext>(dlsym(xessLib, "xessDestroyContext"));
                pXessVkInit           = reinterpret_cast<PFn_xessVKInit>(dlsym(xessLib, "xessVKInit"));
                pXessVkExecute        = reinterpret_cast<PFn_xessVKExecute>(dlsym(xessLib, "xessVKExecute"));
                pXessSetVelocityScale = reinterpret_cast<PFn_xessSetVelocityScale>(dlsym(xessLib, "xessSetVelocityScale"));
                if (pXessVkCreateContext && pXessDestroyContext && pXessVkInit && pXessVkExecute) {
                    xessDllLoaded = true;
                    xessVersionLabel = "XeSS Vulkan";
                    xessFallbackReason.clear();
                    std::cout << "[RaySeed Upscaler] Loaded " << path << " (XeSS Vulkan ready)\n";
                    break;
                }
                dlclose(xessLib);
                xessLib = nullptr;
            }
        }
#endif
        if (!xessDllLoaded) {
            xessVersionLabel = "Unavailable";
            xessFallbackReason = "missing_dll";
        }

        return isFsrAvailable() || isXessAvailable();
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

    bool ensureFsrContext(uint32_t renderW, uint32_t renderH, uint32_t displayW, uint32_t displayH) {
        if (!fsrDllLoaded || fsrInitFailed || !pFfxCreateContext || !vkDevice || !vkPhysDevice || !pVkGetDeviceProcAddr) {
            return false;
        }
        if (fsrCtx && fsrCtxDisplayW == displayW && fsrCtxDisplayH == displayH &&
            renderW <= fsrCtxRenderW && renderH <= fsrCtxRenderH) {
            return true;
        }
        destroyFsrContext();

        ffxCreateBackendVKDesc backendDesc{};
        backendDesc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
        backendDesc.header.pNext = nullptr;
        backendDesc.deviceContext.vkDevice = vkDevice;
        backendDesc.deviceContext.vkPhysicalDevice = vkPhysDevice;
        backendDesc.deviceContext.vkDeviceProcAddr = pVkGetDeviceProcAddr;

        ffxCreateContextDescUpscale upDesc{};
        upDesc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        upDesc.header.pNext = &backendDesc.header;
        upDesc.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
        upDesc.maxRenderSize = {std::max(renderW, displayW), std::max(renderH, displayH)};
        upDesc.maxUpscaleSize = {displayW, displayH};
        upDesc.fpMessage = nullptr;

        ffxReturnCode_t rc = pFfxCreateContext(&fsrCtx, &upDesc.header, nullptr);
        if (rc != FFX_API_RETURN_OK || !fsrCtx) {
            // Fallback for FSR 3.1.4 Vulkan backend descriptor
            ffxCreateBackendVKDesc_DEPRECATED legacyBackend{};
            legacyBackend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK_DEPRECATED;
            legacyBackend.header.pNext = nullptr;
            legacyBackend.vkDevice = vkDevice;
            legacyBackend.vkPhysicalDevice = vkPhysDevice;
            legacyBackend.vkDeviceProcAddr = pVkGetDeviceProcAddr;
            upDesc.header.pNext = &legacyBackend.header;
            rc = pFfxCreateContext(&fsrCtx, &upDesc.header, nullptr);
        }
        if (rc != FFX_API_RETURN_OK || !fsrCtx) {
            std::cerr << "[RaySeed Upscaler] AMD FSR Vulkan context creation failed (rc=" << rc << ")\n";
            fsrCtx = nullptr;
            fsrContextCreated = false;
            fsrInitFailed = true;
            fsrFallbackReason = "context_init_failed";
            return false;
        }
        fsrCtxRenderW = upDesc.maxRenderSize.width;
        fsrCtxRenderH = upDesc.maxRenderSize.height;
        fsrCtxDisplayW = displayW;
        fsrCtxDisplayH = displayH;
        fsrContextCreated = true;
        fsrFallbackReason.clear();
        std::cout << "[RaySeed Upscaler] AMD FSR Vulkan context READY (" << renderW << "x" << renderH
                  << " -> " << displayW << "x" << displayH << ")\n";
        return true;
    }

    bool dispatchFsr(VkCommandBuffer cmd,
                     const VkImageDesc& inColor,
                     const VkImageDesc& outColor,
                     const VkImageDesc& depthImg,
                     const VkImageDesc& mvecImg,
                     const VkImageDesc& reactiveImg,
                     uint32_t renderW, uint32_t renderH,
                     uint32_t displayW, uint32_t displayH,
                     float jitterX, float jitterY,
                     float frameTimeMs, bool reset, float fovRad) {
        if (!ensureFsrContext(renderW, renderH, displayW, displayH) || !pFfxDispatch) {
            fsrDispatched = false;
            return false;
        }
        ffxDispatchDescUpscale disp{};
        disp.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        disp.header.pNext = nullptr;
        disp.commandList = reinterpret_cast<void*>(cmd);
        disp.color = makeFfxImageResource(inColor, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        disp.depth = makeFfxImageResource(depthImg, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        disp.motionVectors = makeFfxImageResource(mvecImg, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        disp.reactive = makeFfxImageResource(reactiveImg, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        disp.output = makeFfxImageResource(outColor, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        disp.jitterOffset = {jitterX, jitterY};
        disp.motionVectorScale = {float(renderW), float(renderH)};
        disp.renderSize = {renderW, renderH};
        disp.upscaleSize = {displayW, displayH};
        disp.enableSharpening = true;
        disp.sharpness = 0.25f;
        disp.frameTimeDelta = std::max(0.1f, frameTimeMs);
        disp.preExposure = 1.0f;
        disp.reset = reset;
        disp.cameraNear = 0.1f;
        disp.cameraFar = 600.0f;
        disp.cameraFovAngleVertical = fovRad;
        disp.viewSpaceToMetersFactor = 1.0f;
        disp.flags = 0;

        ffxReturnCode_t rc = pFfxDispatch(&fsrCtx, &disp.header);
        fsrDispatched = (rc == FFX_API_RETURN_OK);
        if (!fsrDispatched) {
            std::cerr << "[RaySeed Upscaler] AMD FSR dispatch failed (rc=" << rc << ") — falling back to TAA.\n";
            fsrInitFailed = true;
            fsrFallbackReason = "dispatch_failed";
        }
        return fsrDispatched;
    }

    bool ensureXessContext(uint32_t displayW, uint32_t displayH, UpscalerPreset pr) {
        if (!xessDllLoaded || xessInitFailed || !pXessVkCreateContext || !pXessVkInit || !vkInstance || !vkPhysDevice || !vkDevice) {
            return false;
        }
        if (xessCtx && xessCtxDisplayW == displayW && xessCtxDisplayH == displayH && xessCtxPreset == pr) {
            return true;
        }
        destroyXessContext();

        xess_result_t r = pXessVkCreateContext(vkInstance, vkPhysDevice, vkDevice, &xessCtx);
        if (r != XESS_RESULT_SUCCESS || !xessCtx) {
            std::cerr << "[RaySeed Upscaler] Intel XeSS context creation failed (rc=" << int(r) << ")\n";
            xessCtx = nullptr;
            xessContextCreated = false;
            xessInitFailed = true;
            xessFallbackReason = "context_init_failed";
            return false;
        }

        xess_vk_init_params_t ip{};
        ip.outputResolution.x = displayW;
        ip.outputResolution.y = displayH;
        ip.qualitySetting = toXessQuality(pr);
        ip.initFlags = XESS_INIT_FLAG_ENABLE_AUTOEXPOSURE | XESS_INIT_FLAG_RESPONSIVE_PIXEL_MASK;
        ip.creationNodeMask = 0;
        ip.visibleNodeMask = 0;
        ip.tempBufferHeap = VK_NULL_HANDLE;
        ip.bufferHeapOffset = 0;
        ip.tempTextureHeap = VK_NULL_HANDLE;
        ip.textureHeapOffset = 0;
        ip.pipelineCache = vkPipelineCache;

        r = pXessVkInit(xessCtx, &ip);
        if (r != XESS_RESULT_SUCCESS) {
            std::cerr << "[RaySeed Upscaler] Intel XeSS init failed (rc=" << int(r) << ")\n";
            destroyXessContext();
            xessInitFailed = true;
            xessFallbackReason = "init_failed";
            return false;
        }
        xessCtxDisplayW = displayW;
        xessCtxDisplayH = displayH;
        xessCtxPreset = pr;
        xessContextCreated = true;
        xessFallbackReason.clear();
        std::cout << "[RaySeed Upscaler] Intel XeSS Vulkan context READY (" << displayW << "x" << displayH << ")\n";
        return true;
    }

    static xess_vk_image_view_info makeXessView(const VkImageDesc& d) {
        xess_vk_image_view_info v{};
        v.imageView = d.view;
        v.image = d.image;
        v.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        v.format = d.format;
        v.width = d.width;
        v.height = d.height;
        return v;
    }

    bool dispatchXess(VkCommandBuffer cmd,
                      const VkImageDesc& inColor,
                      const VkImageDesc& outColor,
                      const VkImageDesc& depthImg,
                      const VkImageDesc& mvecImg,
                      const VkImageDesc& reactiveImg,
                      uint32_t renderW, uint32_t renderH,
                      uint32_t displayW, uint32_t displayH,
                      UpscalerPreset pr,
                      float jitterX, float jitterY, bool reset) {
        if (!ensureXessContext(displayW, displayH, pr) || !pXessVkExecute) {
            xessDispatched = false;
            return false;
        }
        if (pXessSetVelocityScale) {
            pXessSetVelocityScale(xessCtx, float(renderW), float(renderH));
        }
        xess_vk_execute_params_t ep{};
        ep.colorTexture = makeXessView(inColor);
        ep.velocityTexture = makeXessView(mvecImg);
        ep.depthTexture = makeXessView(depthImg);
        ep.responsivePixelMaskTexture = makeXessView(reactiveImg);
        ep.outputTexture = makeXessView(outColor);
        ep.jitterOffsetX = jitterX;
        ep.jitterOffsetY = jitterY;
        ep.exposureScale = 1.0f;
        ep.resetHistory = reset ? 1u : 0u;
        ep.inputWidth = renderW;
        ep.inputHeight = renderH;

        xess_result_t r = pXessVkExecute(xessCtx, cmd, &ep);
        xessDispatched = (r == XESS_RESULT_SUCCESS);
        if (!xessDispatched) {
            std::cerr << "[RaySeed Upscaler] Intel XeSS execute failed (rc=" << int(r) << ") — falling back to TAA.\n";
            xessInitFailed = true;
            xessFallbackReason = "dispatch_failed";
        }
        return xessDispatched;
    }

    void destroyFsrContext() {
        if (fsrCtx && pFfxDestroyContext) {
            pFfxDestroyContext(&fsrCtx, nullptr);
            fsrCtx = nullptr;
        }
        fsrCtxRenderW = fsrCtxRenderH = fsrCtxDisplayW = fsrCtxDisplayH = 0;
        fsrContextCreated = false;
        fsrDispatched = false;
    }

    void destroyXessContext() {
        if (xessCtx && pXessDestroyContext) {
            pXessDestroyContext(xessCtx);
            xessCtx = nullptr;
        }
        xessCtxDisplayW = xessCtxDisplayH = 0;
        xessContextCreated = false;
        xessDispatched = false;
    }

    void onResolutionChanged() {
        destroyFsrContext();
        destroyXessContext();
    }

    void shutdown() {
        destroyFsrContext();
        destroyXessContext();
#ifdef _WIN32
        if (fsrLoaderLib) { FreeLibrary(fsrLoaderLib); fsrLoaderLib = nullptr; }
        if (xessLib)      { FreeLibrary(xessLib);      xessLib = nullptr; }
#else
        if (fsrLoaderLib) { dlclose(fsrLoaderLib); fsrLoaderLib = nullptr; }
        if (xessLib)      { dlclose(xessLib);      xessLib = nullptr; }
#endif
        pFfxCreateContext = nullptr;
        pFfxDestroyContext = nullptr;
        pFfxDispatch = nullptr;
        pFfxQuery = nullptr;
        pXessVkCreateContext = nullptr;
        pXessDestroyContext = nullptr;
        pXessVkInit = nullptr;
        pXessVkExecute = nullptr;
        pXessSetVelocityScale = nullptr;
        fsrDllLoaded = fsrContextCreated = fsrDispatched = fsrInitFailed = false;
        xessDllLoaded = xessContextCreated = xessDispatched = xessInitFailed = false;
        vkInstance = VK_NULL_HANDLE;
        vkPhysDevice = VK_NULL_HANDLE;
        vkDevice = VK_NULL_HANDLE;
        pVkGetDeviceProcAddr = nullptr;
        vkPipelineCache = VK_NULL_HANDLE;
    }
};

} // namespace aether
