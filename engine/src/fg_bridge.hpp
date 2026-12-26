#pragma once
// RaySeed — Cross-Vendor Frame Generation Bridge (AMD FSR FG + Intel XeSS FG)
// NVIDIA DLSS-G (2x/3x/4x/6x) is handled inside StreamlineBridge.
// Dynamically loads optional third-party FG runtimes via LoadLibraryA (Windows) / dlopen (Linux).
// Strictly separates dllLoaded, contextCreated, and dispatched so API/UI never misreport availability.

#include "math_types.hpp"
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

class FgBridge {
public:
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
    void* pFsrFgCreate = nullptr;
    void* pFsrFgDispatch = nullptr;
    void* pXessFgCreate = nullptr;
    void* pXessFgExecute = nullptr;

    bool isFsrFgAvailable() const {
        return !headlessMode && fsrFgDllLoaded && fsrFgContextCreated;
    }

    bool isXessFgAvailable() const {
        return !headlessMode && xessFgDllLoaded && xessFgContextCreated;
    }

    bool init(VkInstance, VkPhysicalDevice, VkDevice, bool isHeadless) {
        shutdown();
        headlessMode = isHeadless;

        if (isHeadless) {
            fsrFgFallbackReason = "headless";
            xessFgFallbackReason = "headless";
            return false;
        }

        // 1. Probe AMD FSR Frame Generation DLL / SO
#ifdef _WIN32
        const char* fsrFgCandidates[] = {
            "amd_fidelityfx_framegeneration_vk.dll",
            "engine/bin/amd_fidelityfx_framegeneration_vk.dll",
            "amd_fidelityfx_framegeneration_dx12.dll"
        };
        for (const char* path : fsrFgCandidates) {
            fsrFgLib = LoadLibraryA(path);
            if (fsrFgLib) {
                pFsrFgCreate   = reinterpret_cast<void*>(GetProcAddress(fsrFgLib, "ffxCreateContext"));
                pFsrFgDispatch = reinterpret_cast<void*>(GetProcAddress(fsrFgLib, "ffxDispatch"));
                fsrFgDllLoaded = true;
#ifdef RAYSEED_ENABLE_FSR_FG
                fsrFgContextCreated = (pFsrFgCreate != nullptr && pFsrFgDispatch != nullptr);
                fsrFgFallbackReason = fsrFgContextCreated ? "" : "init_failed";
#else
                fsrFgContextCreated = false;
                fsrFgFallbackReason = "sdk_headers_not_compiled";
#endif
                std::cout << "[RaySeed FG] Loaded " << path
                          << " (context=" << (fsrFgContextCreated ? "READY" : fsrFgFallbackReason) << ")\n";
                break;
            }
        }
#else
        const char* fsrFgCandidates[] = {
            "libamd_fidelityfx_framegeneration_vk.so",
            "./engine/bin/libamd_fidelityfx_framegeneration_vk.so"
        };
        for (const char* path : fsrFgCandidates) {
            fsrFgLib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
            if (fsrFgLib) {
                pFsrFgCreate   = dlsym(fsrFgLib, "ffxCreateContext");
                pFsrFgDispatch = dlsym(fsrFgLib, "ffxDispatch");
                fsrFgDllLoaded = true;
#ifdef RAYSEED_ENABLE_FSR_FG
                fsrFgContextCreated = (pFsrFgCreate != nullptr && pFsrFgDispatch != nullptr);
                fsrFgFallbackReason = fsrFgContextCreated ? "" : "init_failed";
#else
                fsrFgContextCreated = false;
                fsrFgFallbackReason = "sdk_headers_not_compiled";
#endif
                std::cout << "[RaySeed FG] Loaded " << path
                          << " (context=" << (fsrFgContextCreated ? "READY" : fsrFgFallbackReason) << ")\n";
                break;
            }
        }
#endif
        if (!fsrFgDllLoaded) {
            fsrFgFallbackReason = "missing_dll";
        }

        // 2. Probe Intel XeSS Frame Generation DLL / SO
#ifdef _WIN32
        const char* xessFgCandidates[] = {
            "libxess_fg.dll",
            "engine/bin/libxess_fg.dll"
        };
        for (const char* path : xessFgCandidates) {
            xessFgLib = LoadLibraryA(path);
            if (xessFgLib) {
                pXessFgCreate  = reinterpret_cast<void*>(GetProcAddress(xessFgLib, "xessFGCreateContext"));
                pXessFgExecute = reinterpret_cast<void*>(GetProcAddress(xessFgLib, "xessFGExecute"));
                xessFgDllLoaded = true;
#ifdef RAYSEED_ENABLE_XESS_FG
                xessFgContextCreated = (pXessFgCreate != nullptr && pXessFgExecute != nullptr);
                xessFgFallbackReason = xessFgContextCreated ? "" : "init_failed";
#else
                xessFgContextCreated = false;
                xessFgFallbackReason = "sdk_headers_not_compiled";
#endif
                std::cout << "[RaySeed FG] Loaded " << path
                          << " (context=" << (xessFgContextCreated ? "READY" : xessFgFallbackReason) << ")\n";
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
                pXessFgCreate  = dlsym(xessFgLib, "xessFGCreateContext");
                pXessFgExecute = dlsym(xessFgLib, "xessFGExecute");
                xessFgDllLoaded = true;
#ifdef RAYSEED_ENABLE_XESS_FG
                xessFgContextCreated = (pXessFgCreate != nullptr && pXessFgExecute != nullptr);
                xessFgFallbackReason = xessFgContextCreated ? "" : "init_failed";
#else
                xessFgContextCreated = false;
                xessFgFallbackReason = "sdk_headers_not_compiled";
#endif
                std::cout << "[RaySeed FG] Loaded " << path
                          << " (context=" << (xessFgContextCreated ? "READY" : xessFgFallbackReason) << ")\n";
                break;
            }
        }
#endif
        if (!xessFgDllLoaded) {
            xessFgFallbackReason = "missing_dll";
        }

        return isFsrFgAvailable() || isXessFgAvailable();
    }

    void shutdown() {
#ifdef _WIN32
        if (fsrFgLib)  { FreeLibrary(fsrFgLib);  fsrFgLib = nullptr; }
        if (xessFgLib) { FreeLibrary(xessFgLib); xessFgLib = nullptr; }
#else
        if (fsrFgLib)  { dlclose(fsrFgLib);  fsrFgLib = nullptr; }
        if (xessFgLib) { dlclose(xessFgLib); xessFgLib = nullptr; }
#endif
        pFsrFgCreate = pFsrFgDispatch = nullptr;
        pXessFgCreate = pXessFgExecute = nullptr;
        fsrFgDllLoaded = fsrFgContextCreated = fsrFgDispatched = false;
        xessFgDllLoaded = xessFgContextCreated = xessFgDispatched = false;
    }
};

} // namespace aether
