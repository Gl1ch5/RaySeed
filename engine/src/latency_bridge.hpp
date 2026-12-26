#pragma once
// RaySeed — Low-Latency & Frame Warp Bridge
// Supports:
//   1. NVIDIA Reflex 1 (via Streamline on Windows, or VK_NV_low_latency2 when available)
//   2. AMD Anti-Lag 2 (via native VK_AMD_anti_lag + vkAntiLagUpdateAMD)
//   3. NVIDIA Reflex 2 / Latewarp (dynamic probe for nvngx_latewarp.dll / sl.latewarp.dll)
//      with built-in cross-vendor Vulkan compute Frame Warp (latewarp.comp) fallback.

#include "math_types.hpp"
#include "streamline_bridge.hpp"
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

// Minimal local ABI definitions for VK_AMD_anti_lag when building against older Vulkan headers
#ifndef VK_AMD_anti_lag
static constexpr const char* RS_VK_AMD_ANTI_LAG_EXTENSION_NAME = "VK_AMD_anti_lag";
static constexpr VkStructureType RS_VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD = static_cast<VkStructureType>(1000476001);
static constexpr VkStructureType RS_VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD = static_cast<VkStructureType>(1000476002);

enum RsAntiLagModeAMD : uint32_t {
    RS_ANTI_LAG_MODE_DRIVER_CONTROL_AMD = 0,
    RS_ANTI_LAG_MODE_ON_AMD = 1,
    RS_ANTI_LAG_MODE_OFF_AMD = 2
};

enum RsAntiLagStageAMD : uint32_t {
    RS_ANTI_LAG_STAGE_INPUT_AMD = 0,
    RS_ANTI_LAG_STAGE_PRESENT_AMD = 1
};

struct RsAntiLagPresentationInfoAMD {
    VkStructureType sType;
    void* pNext;
    RsAntiLagStageAMD stage;
    uint64_t frameIndex;
};

struct RsAntiLagDataAMD {
    VkStructureType sType;
    const void* pNext;
    RsAntiLagModeAMD mode;
    uint32_t maxFPS;
    const RsAntiLagPresentationInfoAMD* pPresentationInfo;
};

using PFN_rsVkAntiLagUpdateAMD = void (VKAPI_PTR *)(VkDevice device, const RsAntiLagDataAMD* pData);
#else
static constexpr const char* RS_VK_AMD_ANTI_LAG_EXTENSION_NAME = VK_AMD_ANTI_LAG_EXTENSION_NAME;
#endif

#ifndef VK_NV_low_latency2
static constexpr const char* RS_VK_NV_LOW_LATENCY_2_EXTENSION_NAME = "VK_NV_low_latency2";
#else
static constexpr const char* RS_VK_NV_LOW_LATENCY_2_EXTENSION_NAME = VK_NV_LOW_LATENCY_2_EXTENSION_NAME;
#endif

class LatencyBridge {
public:
    bool reflex1Supported = false;
    bool antiLag2Supported = false;
    bool latewarpNgxDllLoaded = false;
    bool latewarpNgxReady = false;
    bool latewarpShaderAvailable = true; // Built-in latewarp.comp works on any Vulkan 1.2 GPU
    bool headlessMode = false;

    std::string latewarpNgxLabel = "Unavailable";

    VkDevice device = VK_NULL_HANDLE;
#ifndef VK_AMD_anti_lag
    PFN_rsVkAntiLagUpdateAMD pfnAntiLagUpdate = nullptr;
#else
    PFN_vkAntiLagUpdateAMD pfnAntiLagUpdate = nullptr;
#endif

#ifdef _WIN32
    HMODULE latewarpLib = nullptr;
#else
    void* latewarpLib = nullptr;
#endif

    void init(VkDevice dev,
              PFN_vkGetDeviceProcAddr getDeviceProcAddr,
              const StreamlineBridge& sl,
              bool extAntiLag2Enabled,
              bool extNvLowLatency2Enabled,
              bool isHeadless) {
        shutdown();
        device = dev;
        headlessMode = isHeadless;

        // 1. NVIDIA Reflex 1 (Streamline on Windows, or VK_NV_low_latency2)
        reflex1Supported = sl.reflexSupported || extNvLowLatency2Enabled;

        // 2. AMD Anti-Lag 2 (VK_AMD_anti_lag)
        if (extAntiLag2Enabled && dev != VK_NULL_HANDLE && getDeviceProcAddr) {
            void* fn = reinterpret_cast<void*>(getDeviceProcAddr(dev, "vkAntiLagUpdateAMD"));
#ifndef VK_AMD_anti_lag
            pfnAntiLagUpdate = reinterpret_cast<PFN_rsVkAntiLagUpdateAMD>(fn);
#else
            pfnAntiLagUpdate = reinterpret_cast<PFN_vkAntiLagUpdateAMD>(fn);
#endif
            antiLag2Supported = (pfnAntiLagUpdate != nullptr);
        }

        // 3. NVIDIA Reflex 2 / Latewarp dynamic probe (NGX feature 15 / sl.latewarp.dll)
#ifdef _WIN32
        const char* lwCandidates[] = {
            "nvngx_latewarp.dll",
            "engine/bin/nvngx_latewarp.dll",
            "sl.latewarp.dll",
            "engine/bin/sl.latewarp.dll"
        };
        for (const char* path : lwCandidates) {
            latewarpLib = LoadLibraryA(path);
            if (latewarpLib) {
                latewarpNgxDllLoaded = true;
                // Public NGX feature 15 dispatch requires official Reflex 2 SDK headers when released.
#ifdef RAYSEED_ENABLE_REFLEX2_NGX
                latewarpNgxReady = true;
                latewarpNgxLabel = std::string(path) + " (NGX Ready)";
#else
                latewarpNgxReady = false;
                latewarpNgxLabel = std::string(path) + " (DLL found; using latewarp_shader)";
#endif
                std::cout << "[RaySeed Latency] Probed " << latewarpNgxLabel << "\n";
                break;
            }
        }
#else
        const char* lwCandidates[] = {
            "libnvidia-ngx-latewarp.so",
            "./engine/bin/libnvidia-ngx-latewarp.so"
        };
        for (const char* path : lwCandidates) {
            latewarpLib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
            if (latewarpLib) {
                latewarpNgxDllLoaded = true;
#ifdef RAYSEED_ENABLE_REFLEX2_NGX
                latewarpNgxReady = true;
                latewarpNgxLabel = std::string(path) + " (NGX Ready)";
#else
                latewarpNgxReady = false;
                latewarpNgxLabel = std::string(path) + " (SO found; using latewarp_shader)";
#endif
                std::cout << "[RaySeed Latency] Probed " << latewarpNgxLabel << "\n";
                break;
            }
        }
#endif
        if (!latewarpNgxDllLoaded) {
            latewarpNgxLabel = "Unavailable (built-in latewarp_shader active)";
        }

        std::cout << "[RaySeed Latency] Capabilities -> Reflex1: " << (reflex1Supported ? "READY" : "OFF")
                  << " | Anti-Lag 2: " << (antiLag2Supported ? "READY" : "OFF")
                  << " | Latewarp NGX: " << (latewarpNgxReady ? "READY" : (latewarpNgxDllLoaded ? "DLL_ONLY" : "OFF"))
                  << " | Latewarp Shader: READY\n";
    }

    // Resolve effective mode string ("off", "reflex", "reflex_boost", "antilag2", "latewarp_ngx", "latewarp_shader")
    const char* resolveEffectiveName(LatencyMode req, std::string& outFallbackReason) const {
        outFallbackReason.clear();
        switch (req) {
            case LatencyMode::Off:
                return "off";
            case LatencyMode::Reflex:
                if (reflex1Supported) return "reflex";
                outFallbackReason = headlessMode ? "headless" : "unsupported_gpu";
                return "off";
            case LatencyMode::AntiLag2:
                if (antiLag2Supported) return "antilag2";
                outFallbackReason = "unsupported_extension";
                return "off";
            case LatencyMode::Reflex2Latewarp:
                if (latewarpNgxReady) return "latewarp_ngx";
                if (latewarpShaderAvailable) {
                    outFallbackReason = latewarpNgxDllLoaded ? "ngx_sdk_not_compiled" : "missing_ngx_dll_using_shader";
                    return "latewarp_shader";
                }
                outFallbackReason = "unsupported";
                return "off";
        }
        return "off";
    }

    bool isLatewarpShaderActive(LatencyMode req) const {
        return (req == LatencyMode::Reflex2Latewarp) && !latewarpNgxReady && latewarpShaderAvailable;
    }

    void onAntiLag2Input(LatencyMode req, uint64_t frameIdx) const {
        if (!antiLag2Supported || !pfnAntiLagUpdate || device == VK_NULL_HANDLE) return;
        bool enable = (req == LatencyMode::AntiLag2);
#ifndef VK_AMD_anti_lag
        RsAntiLagPresentationInfoAMD pInfo{};
        pInfo.sType = RS_VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD;
        pInfo.stage = RS_ANTI_LAG_STAGE_INPUT_AMD;
        pInfo.frameIndex = frameIdx;

        RsAntiLagDataAMD data{};
        data.sType = RS_VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD;
        data.mode = enable ? RS_ANTI_LAG_MODE_ON_AMD : RS_ANTI_LAG_MODE_OFF_AMD;
        data.maxFPS = 0;
        data.pPresentationInfo = enable ? &pInfo : nullptr;
        pfnAntiLagUpdate(device, &data);
#else
        VkAntiLagPresentationInfoAMD pInfo{};
        pInfo.sType = VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD;
        pInfo.stage = VK_ANTI_LAG_STAGE_INPUT_AMD;
        pInfo.frameIndex = frameIdx;

        VkAntiLagDataAMD data{};
        data.sType = VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD;
        data.mode = enable ? VK_ANTI_LAG_MODE_ON_AMD : VK_ANTI_LAG_MODE_OFF_AMD;
        data.maxFPS = 0;
        data.pPresentationInfo = enable ? &pInfo : nullptr;
        pfnAntiLagUpdate(device, &data);
#endif
    }

    void onAntiLag2Present(LatencyMode req, uint64_t frameIdx) const {
        if (!antiLag2Supported || !pfnAntiLagUpdate || device == VK_NULL_HANDLE) return;
        if (req != LatencyMode::AntiLag2) return;
#ifndef VK_AMD_anti_lag
        RsAntiLagPresentationInfoAMD pInfo{};
        pInfo.sType = RS_VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD;
        pInfo.stage = RS_ANTI_LAG_STAGE_PRESENT_AMD;
        pInfo.frameIndex = frameIdx;

        RsAntiLagDataAMD data{};
        data.sType = RS_VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD;
        data.mode = RS_ANTI_LAG_MODE_ON_AMD;
        data.maxFPS = 0;
        data.pPresentationInfo = &pInfo;
        pfnAntiLagUpdate(device, &data);
#else
        VkAntiLagPresentationInfoAMD pInfo{};
        pInfo.sType = VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD;
        pInfo.stage = VK_ANTI_LAG_STAGE_PRESENT_AMD;
        pInfo.frameIndex = frameIdx;

        VkAntiLagDataAMD data{};
        data.sType = VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD;
        data.mode = VK_ANTI_LAG_MODE_ON_AMD;
        data.maxFPS = 0;
        data.pPresentationInfo = &pInfo;
        pfnAntiLagUpdate(device, &data);
#endif
    }

    void shutdown() {
#ifdef _WIN32
        if (latewarpLib) { FreeLibrary(latewarpLib); latewarpLib = nullptr; }
#else
        if (latewarpLib) { dlclose(latewarpLib); latewarpLib = nullptr; }
#endif
        pfnAntiLagUpdate = nullptr;
        device = VK_NULL_HANDLE;
        reflex1Supported = false;
        antiLag2Supported = false;
        latewarpNgxDllLoaded = false;
        latewarpNgxReady = false;
    }
};

} // namespace aether
