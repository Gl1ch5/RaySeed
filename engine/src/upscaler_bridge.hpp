#pragma once
// RaySeed — Extensible Upscaler Hook (None / DLSS-RR / AMD FSR SDK 2.4 Vulkan)
// Dynamically loads signed AMD FidelityFX Vulkan DLLs (amd_fidelityfx_*.dll) from engine/bin/
// on Windows without hard linking or bundling SDK binaries in git.
// Targets AMD FSR SDK 2.4 Vulkan (FSR 4.1.2 ML with automatic fallback to FSR 3.1.6).
// When FSR DLLs are absent, FSR mode is hidden and the engine stays at native resolution.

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
#endif
#include <vulkan/vulkan.h>

namespace aether {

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
    UpscalerMode activeMode = UpscalerMode::None;
    FsrQualityMode fsrQuality = FsrQualityMode::Quality;
    bool fsrDllLoaded = false;
    bool fsrReady = false;
    std::string fsrVersionLabel = "Unavailable";

#ifdef _WIN32
    HMODULE fsrLoaderLib = nullptr;
    void* pFfxCreateContext = nullptr;
    void* pFfxDestroyContext = nullptr;
    void* pFfxDispatch = nullptr;
    void* pFfxQuery = nullptr;
#endif

    bool isFsrAvailable() const {
        return fsrDllLoaded && fsrReady;
    }

    static float fsrScaleFactor(FsrQualityMode q) {
        switch (q) {
            case FsrQualityMode::NativeAA:         return 1.0f;
            case FsrQualityMode::Quality:          return 1.0f / 1.5f;
            case FsrQualityMode::Balanced:         return 1.0f / 1.7f;
            case FsrQualityMode::Performance:      return 1.0f / 2.0f;
            case FsrQualityMode::UltraPerformance: return 1.0f / 3.0f;
            default:                               return 1.0f;
        }
    }

    void computeRenderResolution(UpscalerMode mode, uint32_t displayW, uint32_t displayH,
                                 uint32_t& outRenderW, uint32_t& outRenderH) const {
        if (mode == UpscalerMode::Fsr && isFsrAvailable()) {
            float sc = fsrScaleFactor(fsrQuality);
            outRenderW = std::max(320u, uint32_t(displayW * sc) & ~1u);
            outRenderH = std::max(180u, uint32_t(displayH * sc) & ~1u);
            return;
        }
        outRenderW = displayW;
        outRenderH = displayH;
    }

    bool init(VkInstance, VkPhysicalDevice, VkDevice) {
        fsrDllLoaded = false;
        fsrReady = false;
#ifdef _WIN32
        // Probe signed AMD FSR SDK 2.4 Vulkan DLLs in engine/bin/ (or current exe directory)
        const char* candidates[] = {
            "amd_fidelityfx_loader_vk.dll",
            "engine/bin/amd_fidelityfx_loader_vk.dll",
            "amd_fidelityfx_upscaler_vk.dll",
            "engine/bin/amd_fidelityfx_upscaler_vk.dll",
            "amd_fidelityfx_vk.dll",
            "engine/bin/amd_fidelityfx_vk.dll"
        };
        for (const char* path : candidates) {
            fsrLoaderLib = LoadLibraryA(path);
            if (fsrLoaderLib) {
                pFfxCreateContext  = reinterpret_cast<void*>(GetProcAddress(fsrLoaderLib, "ffxCreateContext"));
                pFfxDestroyContext = reinterpret_cast<void*>(GetProcAddress(fsrLoaderLib, "ffxDestroyContext"));
                pFfxDispatch       = reinterpret_cast<void*>(GetProcAddress(fsrLoaderLib, "ffxDispatch"));
                pFfxQuery          = reinterpret_cast<void*>(GetProcAddress(fsrLoaderLib, "ffxQuery"));
                fsrDllLoaded = true;
                if (pFfxCreateContext && pFfxDestroyContext && pFfxDispatch && pFfxQuery) {
#ifdef RAYSEED_ENABLE_FSR
                    fsrReady = true;
                    fsrVersionLabel = "FSR SDK 2.4 (4.1.2 ML / 3.1.6)";
#else
                    // DLL discovered dynamically; compile with -DRAYSEED_ENABLE_FSR and AMD FSR SDK headers to dispatch
                    fsrReady = false;
                    fsrVersionLabel = "FSR DLL found (build with -DRAYSEED_ENABLE_FSR)";
#endif
                    std::cout << "[RaySeed Upscaler] Loaded " << path << " (" << fsrVersionLabel << ")\n";
                } else {
                    std::cout << "[RaySeed Upscaler] Loaded " << path << " (missing ffx* C entrypoints — FSR disabled).\n";
                    FreeLibrary(fsrLoaderLib);
                    fsrLoaderLib = nullptr;
                    fsrDllLoaded = false;
                }
                break;
            }
        }
#endif
        return fsrReady;
    }

    void shutdown() {
#ifdef _WIN32
        if (fsrLoaderLib) {
            FreeLibrary(fsrLoaderLib);
            fsrLoaderLib = nullptr;
        }
        pFfxCreateContext = nullptr;
        pFfxDestroyContext = nullptr;
        pFfxDispatch = nullptr;
        pFfxQuery = nullptr;
#endif
        fsrDllLoaded = false;
        fsrReady = false;
    }
};

} // namespace aether
