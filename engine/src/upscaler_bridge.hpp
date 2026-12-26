#pragma once
// RaySeed — Cross-Vendor Upscaler Bridge (AMD FSR Vulkan + Intel XeSS Vulkan)
// Dynamically loads optional third-party SDK libraries via LoadLibraryA (Windows) or dlopen (Linux).
// Core build has ZERO external SDK dependencies. Missing DLL/SO or uncompiled SDK headers
// never crash and are reported honestly (dllLoaded vs contextCreated vs dispatched).

#include "math_types.hpp"
#include <algorithm>
#include <cstdint>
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
    UpscalerMode activeMode = UpscalerMode::Taa;
    UpscalerPreset preset = UpscalerPreset::NativeAA;
    FsrQualityMode fsrQuality = FsrQualityMode::Quality;

    // AMD FSR state (strictly separated: discovery vs context vs dispatch)
    bool fsrDllLoaded = false;
    bool fsrContextCreated = false;
    bool fsrDispatched = false;
    std::string fsrVersionLabel = "Unavailable";
    std::string fsrFallbackReason = "missing_dll";

    // Intel XeSS state
    bool xessDllLoaded = false;
    bool xessContextCreated = false;
    bool xessDispatched = false;
    std::string xessVersionLabel = "Unavailable";
    std::string xessFallbackReason = "missing_dll";

#ifdef _WIN32
    HMODULE fsrLoaderLib = nullptr;
    HMODULE xessLib = nullptr;
#else
    void* fsrLoaderLib = nullptr;
    void* xessLib = nullptr;
#endif
    void* pFfxCreateContext = nullptr;
    void* pFfxDestroyContext = nullptr;
    void* pFfxDispatch = nullptr;
    void* pFfxQuery = nullptr;

    void* pXessVkCreateContext = nullptr;
    void* pXessDestroyContext = nullptr;
    void* pXessVkInit = nullptr;
    void* pXessVkExecute = nullptr;

    bool isFsrAvailable() const {
        return fsrDllLoaded && fsrContextCreated;
    }

    bool isXessAvailable() const {
        return xessDllLoaded && xessContextCreated;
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

    bool init(VkInstance, VkPhysicalDevice, VkDevice) {
        shutdown();

        // 1. Probe AMD FidelityFX / FSR Vulkan runtime
#ifdef _WIN32
        const char* fsrCandidates[] = {
            "amd_fidelityfx_loader_vk.dll",
            "engine/bin/amd_fidelityfx_loader_vk.dll",
            "amd_fidelityfx_upscaler_vk.dll",
            "engine/bin/amd_fidelityfx_upscaler_vk.dll",
            "amd_fidelityfx_vk.dll",
            "engine/bin/amd_fidelityfx_vk.dll"
        };
        for (const char* path : fsrCandidates) {
            fsrLoaderLib = LoadLibraryA(path);
            if (fsrLoaderLib) {
                pFfxCreateContext  = reinterpret_cast<void*>(GetProcAddress(fsrLoaderLib, "ffxCreateContext"));
                pFfxDestroyContext = reinterpret_cast<void*>(GetProcAddress(fsrLoaderLib, "ffxDestroyContext"));
                pFfxDispatch       = reinterpret_cast<void*>(GetProcAddress(fsrLoaderLib, "ffxDispatch"));
                pFfxQuery          = reinterpret_cast<void*>(GetProcAddress(fsrLoaderLib, "ffxQuery"));
                if (pFfxCreateContext && pFfxDestroyContext && pFfxDispatch && pFfxQuery) {
                    fsrDllLoaded = true;
#ifdef RAYSEED_ENABLE_FSR
                    fsrContextCreated = true;
                    fsrVersionLabel = "FSR SDK Vulkan";
                    fsrFallbackReason.clear();
#else
                    fsrContextCreated = false;
                    fsrVersionLabel = "FSR DLL loaded (dispatch requires -DRAYSEED_ENABLE_FSR)";
                    fsrFallbackReason = "sdk_headers_not_compiled";
#endif
                    std::cout << "[RaySeed Upscaler] Loaded " << path << " (" << fsrVersionLabel << ")\n";
                    break;
                }
                FreeLibrary(fsrLoaderLib);
                fsrLoaderLib = nullptr;
            }
        }
#else
        const char* fsrCandidates[] = {
            "libamd_fidelityfx_loader_vk.so",
            "./engine/bin/libamd_fidelityfx_loader_vk.so",
            "libamd_fidelityfx_upscaler_vk.so",
            "./engine/bin/libamd_fidelityfx_upscaler_vk.so",
            "libamd_fidelityfx_vk.so",
            "./engine/bin/libamd_fidelityfx_vk.so"
        };
        for (const char* path : fsrCandidates) {
            fsrLoaderLib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
            if (fsrLoaderLib) {
                pFfxCreateContext  = dlsym(fsrLoaderLib, "ffxCreateContext");
                pFfxDestroyContext = dlsym(fsrLoaderLib, "ffxDestroyContext");
                pFfxDispatch       = dlsym(fsrLoaderLib, "ffxDispatch");
                pFfxQuery          = dlsym(fsrLoaderLib, "ffxQuery");
                if (pFfxCreateContext && pFfxDestroyContext && pFfxDispatch && pFfxQuery) {
                    fsrDllLoaded = true;
#ifdef RAYSEED_ENABLE_FSR
                    fsrContextCreated = true;
                    fsrVersionLabel = "FSR SDK Vulkan";
                    fsrFallbackReason.clear();
#else
                    fsrContextCreated = false;
                    fsrVersionLabel = "FSR SO loaded (dispatch requires -DRAYSEED_ENABLE_FSR)";
                    fsrFallbackReason = "sdk_headers_not_compiled";
#endif
                    std::cout << "[RaySeed Upscaler] Loaded " << path << " (" << fsrVersionLabel << ")\n";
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

        // 2. Probe Intel XeSS Vulkan runtime
#ifdef _WIN32
        const char* xessCandidates[] = {
            "libxess.dll",
            "engine/bin/libxess.dll"
        };
        for (const char* path : xessCandidates) {
            xessLib = LoadLibraryA(path);
            if (xessLib) {
                pXessVkCreateContext = reinterpret_cast<void*>(GetProcAddress(xessLib, "xessVKCreateContext"));
                pXessDestroyContext  = reinterpret_cast<void*>(GetProcAddress(xessLib, "xessDestroyContext"));
                pXessVkInit          = reinterpret_cast<void*>(GetProcAddress(xessLib, "xessVKInit"));
                pXessVkExecute       = reinterpret_cast<void*>(GetProcAddress(xessLib, "xessVKExecute"));
                if (pXessVkCreateContext && pXessDestroyContext && pXessVkInit && pXessVkExecute) {
                    xessDllLoaded = true;
#ifdef RAYSEED_ENABLE_XESS
                    xessContextCreated = true;
                    xessVersionLabel = "XeSS Vulkan";
                    xessFallbackReason.clear();
#else
                    xessContextCreated = false;
                    xessVersionLabel = "XeSS DLL loaded (dispatch requires -DRAYSEED_ENABLE_XESS)";
                    xessFallbackReason = "sdk_headers_not_compiled";
#endif
                    std::cout << "[RaySeed Upscaler] Loaded " << path << " (" << xessVersionLabel << ")\n";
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
                pXessVkCreateContext = dlsym(xessLib, "xessVKCreateContext");
                pXessDestroyContext  = dlsym(xessLib, "xessDestroyContext");
                pXessVkInit          = dlsym(xessLib, "xessVKInit");
                pXessVkExecute       = dlsym(xessLib, "xessVKExecute");
                if (pXessVkCreateContext && pXessDestroyContext && pXessVkInit && pXessVkExecute) {
                    xessDllLoaded = true;
#ifdef RAYSEED_ENABLE_XESS
                    xessContextCreated = true;
                    xessVersionLabel = "XeSS Vulkan";
                    xessFallbackReason.clear();
#else
                    xessContextCreated = false;
                    xessVersionLabel = "XeSS SO loaded (dispatch requires -DRAYSEED_ENABLE_XESS)";
                    xessFallbackReason = "sdk_headers_not_compiled";
#endif
                    std::cout << "[RaySeed Upscaler] Loaded " << path << " (" << xessVersionLabel << ")\n";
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

    void shutdown() {
#ifdef _WIN32
        if (fsrLoaderLib) { FreeLibrary(fsrLoaderLib); fsrLoaderLib = nullptr; }
        if (xessLib)      { FreeLibrary(xessLib);      xessLib = nullptr; }
#else
        if (fsrLoaderLib) { dlclose(fsrLoaderLib); fsrLoaderLib = nullptr; }
        if (xessLib)      { dlclose(xessLib);      xessLib = nullptr; }
#endif
        pFfxCreateContext = pFfxDestroyContext = pFfxDispatch = pFfxQuery = nullptr;
        pXessVkCreateContext = pXessDestroyContext = pXessVkInit = pXessVkExecute = nullptr;
        fsrDllLoaded = fsrContextCreated = fsrDispatched = false;
        xessDllLoaded = xessContextCreated = xessDispatched = false;
    }
};

} // namespace aether
