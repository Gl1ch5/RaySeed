#pragma once
#include "math_types.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#if defined(_WIN32) && defined(RAYSEED_ENABLE_STREAMLINE)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
  #include <vulkan/vulkan.h>
  #include "sl.h"
  #include "sl_consts.h"
  #include "sl_dlss.h"
  #include "sl_dlss_d.h"
  #include "sl_helpers_vk.h"
  #include "sl_pcl.h"
  #include "sl_reflex.h"
  #if __has_include("sl_dlss_g.h")
    #include "sl_dlss_g.h"
  #else
    namespace sl {
    enum class DLSSGMode : uint32_t { eOff = 0, eOn = 1, eAuto = 2 };
    enum class DLSSGFlags : uint32_t { eNone = 0 };
    SL_STRUCT_BEGIN(DLSSGOptions, StructType({ 0xfac5f1cb, 0x2DFD, 0x4F36, { 0xA1, 0xE6, 0x3A, 0x9E, 0x86, 0x52, 0x56, 0xC5 } }), kStructVersion1)
        DLSSGMode mode = DLSSGMode::eOff;
        uint32_t numFramesToGenerate = 1;
        DLSSGFlags flags = DLSSGFlags::eNone;
        uint32_t dynamicResWidth = 0;
        uint32_t dynamicResHeight = 0;
        uint32_t numBackBuffers = 0;
        uint32_t mvecDepthWidth = 0;
        uint32_t mvecDepthHeight = 0;
        uint32_t colorWidth = 0;
        uint32_t colorHeight = 0;
        uint32_t colorBufferFormat = 0;
        uint32_t mvecBufferFormat = 0;
        uint32_t depthBufferFormat = 0;
        uint32_t hudLessBufferFormat = 0;
        uint32_t uiBufferFormat = 0;
        Boolean queueParallelismMode = Boolean::eFalse;
    SL_STRUCT_END()
    }
    using PFun_slDLSSGSetOptions = sl::Result(const sl::ViewportHandle& viewport, const sl::DLSSGOptions& options);
  #endif
#else
  #include <vulkan/vulkan.h>
#endif

namespace aether {

enum class DlssMode : int {
    Off = 0,         // DLAA (native 100%) when RR is active
    Quality = 1,
    Balanced = 2,
    Performance = 3,
    UltraPerf = 4
};

enum class ReflexMode : int {
    Off = 0,
    On = 1,
    OnBoost = 2
};

inline const char* dlssModeName(DlssMode m) {
    switch (m) {
        case DlssMode::Quality:     return "QUALITY";
        case DlssMode::Balanced:    return "BALANCED";
        case DlssMode::Performance: return "PERF";
        case DlssMode::UltraPerf:   return "ULTRA PERF";
        default:                    return "DLAA";
    }
}

inline const char* reflexModeName(ReflexMode m) {
    switch (m) {
        case ReflexMode::On:      return "ON";
        case ReflexMode::OnBoost: return "ON+BOOST";
        default:                  return "OFF";
    }
}

class StreamlineBridge {
public:
    bool initialized = false;
    bool dlssRRSupported = false;
    bool dlssSRSupported = false;
    bool dlssGSupported = false;
    bool reflexSupported = false;
    bool pclSupported = false;
    bool rrEvalFailedOnce = false;
    bool srEvalFailedOnce = false;
    bool dlssGEnabled = false;
    int  dlssGMaxMult = 2;
    int  dlssGActiveMult = 1;
    std::string dlssGFallbackReason = "missing_dll";
    bool mfgUnlockerAvailable = false;
    bool mfgUnlockerEnabled = false;
    bool mfgUnlockerLoaded = false;
    bool loggedResourceTags = false;
    bool pendingReset = true;

    DlssMode dlssMode = DlssMode::Quality;
    ReflexMode reflexMode = ReflexMode::OnBoost;
    RrPreset rrPreset = RrPreset::Default;

    uint32_t displayW = 1280;
    uint32_t displayH = 720;
    uint32_t renderW = 1280;
    uint32_t renderH = 720;

    struct VkResDesc {
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDeviceMemory mem = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        uint32_t width = 0;
        uint32_t height = 0;
    };

#if defined(_WIN32) && defined(RAYSEED_ENABLE_STREAMLINE)
    HMODULE slModule = nullptr;
    PFun_slInit* pSlInit = nullptr;
    PFun_slShutdown* pSlShutdown = nullptr;
    PFun_slSetVulkanInfo* pSlSetVulkanInfo = nullptr;
    PFun_slIsFeatureSupported* pSlIsFeatureSupported = nullptr;
    PFun_slGetFeatureFunction* pSlGetFeatureFunction = nullptr;
    PFun_slGetNewFrameToken* pSlGetNewFrameToken = nullptr;
    PFun_slSetConstants* pSlSetConstants = nullptr;
    PFun_slSetTagForFrame* pSlSetTagForFrame = nullptr;
    PFun_slEvaluateFeature* pSlEvaluateFeature = nullptr;

    PFun_slDLSSDSetOptions* pSlDLSSDSetOptions = nullptr;
    PFun_slDLSSDGetOptimalSettings* pSlDLSSDGetOptimalSettings = nullptr;
    PFun_slDLSSSetOptions* pSlDLSSSetOptions = nullptr;
    PFun_slDLSSGetOptimalSettings* pSlDLSSGetOptimalSettings = nullptr;
    PFun_slDLSSGSetOptions* pSlDLSSGSetOptions = nullptr;
    PFun_slDLSSGGetState* pSlDLSSGGetState = nullptr;
    PFun_slReflexSetOptions* pSlReflexSetOptions = nullptr;
    PFun_slReflexSleep* pSlReflexSleep = nullptr;
    PFun_slPCLSetMarker* pSlPCLSetMarker = nullptr;

    sl::FrameToken* currentFrameToken = nullptr;
    sl::ViewportHandle viewport{0};

    static void slLogCallback(sl::LogType type, const char* msg) {
        if (!msg) return;
        const char* tag = (type == sl::LogType::eError) ? "[SL-ERROR] "
                        : (type == sl::LogType::eWarn)  ? "[SL-WARN]  "
                                                        : "[SL-INFO]  ";
        if (type == sl::LogType::eError) {
            std::cerr << tag << msg << std::flush;
        } else {
            std::cout << tag << msg << std::flush;
        }
    }

    static const char* slResultName(sl::Result r) {
        switch (r) {
            case sl::Result::eOk:                           return "eOk";
            case sl::Result::eErrorIO:                      return "eErrorIO";
            case sl::Result::eErrorDriverOutOfDate:         return "eErrorDriverOutOfDate";
            case sl::Result::eErrorOSOutOfDate:             return "eErrorOSOutOfDate";
            case sl::Result::eErrorOSDisabledHWS:           return "eErrorOSDisabledHWS";
            case sl::Result::eErrorDeviceNotCreated:        return "eErrorDeviceNotCreated";
            case sl::Result::eErrorNoSupportedAdapterFound: return "eErrorNoSupportedAdapterFound";
            case sl::Result::eErrorAdapterNotSupported:     return "eErrorAdapterNotSupported";
            case sl::Result::eErrorNoPlugins:               return "eErrorNoPlugins";
            case sl::Result::eErrorVulkanAPI:               return "eErrorVulkanAPI";
            case sl::Result::eErrorNGXFailed:               return "eErrorNGXFailed";
            case sl::Result::eErrorMissingProxy:            return "eErrorMissingProxy";
            case sl::Result::eErrorMissingResourceState:    return "eErrorMissingResourceState";
            case sl::Result::eErrorInvalidIntegration:      return "eErrorInvalidIntegration";
            case sl::Result::eErrorMissingInputParameter:   return "eErrorMissingInputParameter";
            case sl::Result::eErrorNotInitialized:          return "eErrorNotInitialized";
            case sl::Result::eErrorComputeFailed:           return "eErrorComputeFailed";
            case sl::Result::eErrorInitNotCalled:           return "eErrorInitNotCalled";
            case sl::Result::eErrorInvalidParameter:        return "eErrorInvalidParameter";
            case sl::Result::eErrorMissingConstants:        return "eErrorMissingConstants";
            case sl::Result::eErrorDuplicatedConstants:     return "eErrorDuplicatedConstants";
            case sl::Result::eErrorMissingOrInvalidAPI:     return "eErrorMissingOrInvalidAPI";
            case sl::Result::eErrorCommonConstantsMissing:  return "eErrorCommonConstantsMissing";
            case sl::Result::eErrorUnsupportedInterface:    return "eErrorUnsupportedInterface";
            case sl::Result::eErrorFeatureMissing:          return "eErrorFeatureMissing";
            case sl::Result::eErrorFeatureNotSupported:     return "eErrorFeatureNotSupported";
            case sl::Result::eErrorFeatureMissingHooks:     return "eErrorFeatureMissingHooks";
            case sl::Result::eErrorFeatureFailedToLoad:     return "eErrorFeatureFailedToLoad";
            case sl::Result::eErrorFeatureMissingDependency:return "eErrorFeatureMissingDependency";
            case sl::Result::eErrorInvalidState:            return "eErrorInvalidState";
            default:                                        return "UnknownResult";
        }
    }

    static sl::float4x4 toSlMat4RowMajor(const Mat4& colMajor) {
        sl::float4x4 out{};
        for (int r = 0; r < 4; ++r) {
            out.row[r] = { colMajor.m[0 * 4 + r], colMajor.m[1 * 4 + r], colMajor.m[2 * 4 + r], colMajor.m[3 * 4 + r] };
        }
        return out;
    }

    static sl::float4x4 slIdentity() {
        sl::float4x4 out{};
        out.row[0] = {1, 0, 0, 0};
        out.row[1] = {0, 1, 0, 0};
        out.row[2] = {0, 0, 1, 0};
        out.row[3] = {0, 0, 0, 1};
        return out;
    }

    static sl::DLSSMode toSlDlssModeFromPreset(UpscalerPreset p) {
        switch (p) {
            case UpscalerPreset::Quality:          return sl::DLSSMode::eMaxQuality;
            case UpscalerPreset::Balanced:         return sl::DLSSMode::eBalanced;
            case UpscalerPreset::Performance:      return sl::DLSSMode::eMaxPerformance;
            default:                               return sl::DLSSMode::eDLAA;
        }
    }

    static sl::DLSSMode toSlDlssMode(DlssMode m) {
        if (m == DlssMode::Quality)     return sl::DLSSMode::eMaxQuality;
        if (m == DlssMode::Balanced)    return sl::DLSSMode::eBalanced;
        if (m == DlssMode::Performance) return sl::DLSSMode::eMaxPerformance;
        if (m == DlssMode::UltraPerf)   return sl::DLSSMode::eUltraPerformance;
        return sl::DLSSMode::eDLAA;
    }

    static const char* vkFormatName(uint32_t fmt) {
        switch (VkFormat(fmt)) {
            case VK_FORMAT_UNDEFINED:           return "VK_FORMAT_UNDEFINED (0!)";
            case VK_FORMAT_R8_UNORM:            return "VK_FORMAT_R8_UNORM";
            case VK_FORMAT_R16_SFLOAT:          return "VK_FORMAT_R16_SFLOAT";
            case VK_FORMAT_R16G16_SFLOAT:       return "VK_FORMAT_R16G16_SFLOAT";
            case VK_FORMAT_R32_SFLOAT:          return "VK_FORMAT_R32_SFLOAT";
            case VK_FORMAT_R16G16B16A16_SFLOAT: return "VK_FORMAT_R16G16B16A16_SFLOAT";
            case VK_FORMAT_R32G32B32A32_SFLOAT: return "VK_FORMAT_R32G32B32A32_SFLOAT";
            case VK_FORMAT_R8G8B8A8_UNORM:      return "VK_FORMAT_R8G8B8A8_UNORM";
            default:                            return "VK_FORMAT_OTHER";
        }
    }

    static sl::DLSSDPreset toSlRrPreset(RrPreset p) {
        switch (p) {
            case RrPreset::PresetD: return sl::DLSSDPreset::ePresetD;
            case RrPreset::PresetE: return sl::DLSSDPreset::ePresetE;
            case RrPreset::PresetF: return sl::DLSSDPreset::ePresetF;
            default:                return sl::DLSSDPreset::eDefault;
        }
    }

    static std::wstring getExeDirW() {
        wchar_t modBuf[MAX_PATH] = {};
        DWORD modLen = GetModuleFileNameW(nullptr, modBuf, MAX_PATH);
        std::wstring dir(modBuf, modLen);
        for (wchar_t& ch : dir) { if (ch == L'/') ch = L'\\'; }
        size_t slashPos = dir.find_last_of(L'\\');
        if (slashPos != std::wstring::npos) dir.resize(slashPos);
        return dir;
    }

    static std::wstring getMfgConfigPathW() {
        return getExeDirW() + L"\\rayseed_mfg_unlocker.cfg";
    }

    static bool readMfgUnlockerConfig() {
        std::wstring p = getMfgConfigPathW();
        HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        char buf[128] = {};
        DWORD rd = 0;
        ReadFile(h, buf, sizeof(buf) - 1, &rd, nullptr);
        CloseHandle(h);
        std::string s(buf, rd);
        return (s.find("enabled=1") != std::string::npos || s.find("enabled=true") != std::string::npos);
    }

    static bool writeMfgUnlockerConfig(bool enabled) {
        std::wstring p = getMfgConfigPathW();
        HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        const char* data = enabled ? "enabled=1\n" : "enabled=0\n";
        DWORD wr = 0;
        BOOL ok = WriteFile(h, data, DWORD(std::strlen(data)), &wr, nullptr);
        CloseHandle(h);
        return ok != 0;
    }

    static bool relaunchSelfWithMfg(bool enableMfg, const std::string& scenePath) {
        wchar_t exeBuf[MAX_PATH] = {};
        if (!GetModuleFileNameW(nullptr, exeBuf, MAX_PATH)) return false;
        std::wstring cmd = L"\"";
        cmd += exeBuf;
        cmd += L"\" ";
        cmd += enableMfg ? L"--mfg-unlocker" : L"--no-mfg-unlocker";
        if (enableMfg) cmd += L" --fg dlss_g";
        if (!scenePath.empty()) {
            int wlen = MultiByteToWideChar(CP_UTF8, 0, scenePath.c_str(), -1, nullptr, 0);
            if (wlen > 1) {
                std::wstring wScene(size_t(wlen - 1), L'\0');
                MultiByteToWideChar(CP_UTF8, 0, scenePath.c_str(), -1, &wScene[0], wlen);
                cmd += L" --scene \"";
                cmd += wScene;
                cmd += L"\"";
            }
        }
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
        cmdBuf.push_back(L'\0');
        if (!CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr, &si, &pi)) {
            return false;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }

    bool initPreVulkan(bool enableMfgUnlocker = false) {
        // Probe bundled Universal MFG Unlocker (RTX 20/30/40/50 DLSS-G unlock) and load BEFORE Streamline if enabled
        std::wstring mfgPath = getExeDirW() + L"\\MFGUnlocker.dll";
        DWORD mfgAttr = GetFileAttributesW(mfgPath.c_str());
        mfgUnlockerAvailable = (mfgAttr != INVALID_FILE_ATTRIBUTES && !(mfgAttr & FILE_ATTRIBUTE_DIRECTORY));
        mfgUnlockerEnabled = enableMfgUnlocker;
        mfgUnlockerLoaded = false;
        if (enableMfgUnlocker) {
            if (mfgUnlockerAvailable) {
                HMODULE hMfg = LoadLibraryW(mfgPath.c_str());
                if (hMfg) {
                    mfgUnlockerLoaded = true;
                    std::cout << "[RaySeed MFG] Loaded MFGUnlocker.dll before Streamline init (RTX 20/30/40/50 DLSS MFG active; press Backspace for MFG menu).\n";
                } else {
                    std::cerr << "[RaySeed MFG] WARNING: Failed to load MFGUnlocker.dll (err=" << GetLastError() << ").\n";
                }
            } else {
                std::cerr << "[RaySeed MFG] WARNING: --mfg-unlocker requested, but engine/bin/MFGUnlocker.dll not found.\n";
            }
        }

        slModule = LoadLibraryA("sl.interposer.dll");
        if (!slModule) {
            std::cout << "[Streamline] sl.interposer.dll not found — running native Vulkan.\n";
            return false;
        }
        pSlInit               = reinterpret_cast<PFun_slInit*>(GetProcAddress(slModule, "slInit"));
        pSlShutdown           = reinterpret_cast<PFun_slShutdown*>(GetProcAddress(slModule, "slShutdown"));
        pSlSetVulkanInfo      = reinterpret_cast<PFun_slSetVulkanInfo*>(GetProcAddress(slModule, "slSetVulkanInfo"));
        pSlIsFeatureSupported = reinterpret_cast<PFun_slIsFeatureSupported*>(GetProcAddress(slModule, "slIsFeatureSupported"));
        pSlGetFeatureFunction = reinterpret_cast<PFun_slGetFeatureFunction*>(GetProcAddress(slModule, "slGetFeatureFunction"));
        pSlGetNewFrameToken   = reinterpret_cast<PFun_slGetNewFrameToken*>(GetProcAddress(slModule, "slGetNewFrameToken"));
        pSlSetConstants       = reinterpret_cast<PFun_slSetConstants*>(GetProcAddress(slModule, "slSetConstants"));
        pSlSetTagForFrame     = reinterpret_cast<PFun_slSetTagForFrame*>(GetProcAddress(slModule, "slSetTagForFrame"));
        pSlEvaluateFeature    = reinterpret_cast<PFun_slEvaluateFeature*>(GetProcAddress(slModule, "slEvaluateFeature"));

        if (!pSlInit || !pSlShutdown || !pSlSetVulkanInfo || !pSlEvaluateFeature) {
            std::cerr << "[Streamline] Missing core exports in sl.interposer.dll.\n";
            return false;
        }

        sl::Feature features[] = {
            sl::kFeatureDLSS,
            sl::kFeatureDLSS_RR,
            sl::kFeatureDLSS_G,
            sl::kFeatureReflex,
            sl::kFeaturePCL
        };
        static std::wstring exeDirW;
        wchar_t modBuf[MAX_PATH] = {};
        DWORD modLen = GetModuleFileNameW(nullptr, modBuf, MAX_PATH);
        exeDirW.assign(modBuf, modLen);
        for (wchar_t& ch : exeDirW) { if (ch == L'/') ch = L'\\'; }
        size_t slashPos = exeDirW.find_last_of(L'\\');
        if (slashPos != std::wstring::npos) exeDirW.resize(slashPos);
        const wchar_t* pluginPaths[1] = { exeDirW.c_str() };

        sl::Preferences pref{};
        pref.showConsole = false;
        pref.logLevel = sl::LogLevel::eDefault;
        pref.pathsToPlugins = pluginPaths;
        pref.numPathsToPlugins = 1;
        pref.pathToLogsAndData = exeDirW.c_str();
        pref.logMessageCallback = &slLogCallback;
        // All Streamline/NGX plugins are bundled next to RaySeed.exe — skip slow OTA/ProgramData probing at startup
        pref.flags = sl::PreferenceFlags::eUseFrameBasedResourceTagging;
        pref.featuresToLoad = features;
        pref.numFeaturesToLoad = 5;
        pref.applicationId = 231313132;
        pref.engine = sl::EngineType::eCustom;
        pref.engineVersion = "1.0.0";
        pref.projectId = "a0f57b54-1daf-4934-90ae-c4035c19df04";
        pref.renderAPI = sl::RenderAPI::eVulkan;

        std::cout << "[Streamline] sl::Preferences (v" << pref.structVersion << ", sizeof=" << sizeof(pref) << ") ready.\n";

        sl::Result res = pSlInit(pref, sl::kSDKVersion);
        if (SL_FAILED(r, res)) {
            std::cerr << "[Streamline] slInit failed: code=" << int(res)
                      << " (" << slResultName(res) << ") — falling back to native Vulkan.\n";
            return false;
        }
        initialized = true;
        std::cout << "[Streamline] Initialized NVIDIA Streamline Interposer v2.14.16 (Vulkan, eDefault).\n";
        return true;
    }

    void* getInterposedVkProcAddr() const {
        if (initialized && slModule) {
            return reinterpret_cast<void*>(GetProcAddress(slModule, "vkGetInstanceProcAddr"));
        }
        return nullptr;
    }

    void* getInterposerModule() const {
        return initialized ? reinterpret_cast<void*>(slModule) : nullptr;
    }

    void initPostVulkan(VkInstance inst, VkPhysicalDevice phys, VkDevice dev, uint32_t qFamily,
                        uint32_t dispW, uint32_t dispH, bool usingInterposerProxy) {
        displayW = dispW;
        displayH = dispH;
        renderW = dispW;
        renderH = dispH;
        if (!initialized) return;

        sl::VulkanInfo vkInfo{};
        vkInfo.device = dev;
        vkInfo.instance = inst;
        vkInfo.physicalDevice = phys;
        vkInfo.computeQueueIndex = 0;
        vkInfo.computeQueueFamily = qFamily;
        vkInfo.graphicsQueueIndex = 0;
        vkInfo.graphicsQueueFamily = qFamily;
        vkInfo.opticalFlowQueueIndex = 0;
        vkInfo.opticalFlowQueueFamily = qFamily;
        vkInfo.useNativeOpticalFlowMode = false;
        vkInfo.computeQueueCreateFlags = 0;
        vkInfo.graphicsQueueCreateFlags = 0;
        vkInfo.opticalFlowQueueCreateFlags = 0;

        if (!usingInterposerProxy) {
            sl::Result vkRes = pSlSetVulkanInfo(vkInfo);
            if (vkRes != sl::Result::eOk) {
                std::cerr << "[Streamline] slSetVulkanInfo failed: code=" << int(vkRes)
                          << " (" << slResultName(vkRes) << ")\n";
            }
        }

        sl::AdapterInfo adapterInfo{};
        adapterInfo.vkPhysicalDevice = reinterpret_cast<void*>(phys);

        void* fn = nullptr;
        sl::Result rGetOpt = pSlGetFeatureFunction(sl::kFeatureDLSS_RR, "slDLSSDSetOptions", fn);
        if (rGetOpt == sl::Result::eOk && fn) {
            pSlDLSSDSetOptions = reinterpret_cast<PFun_slDLSSDSetOptions*>(fn);
        }
        fn = nullptr;
        sl::Result rGetSet = pSlGetFeatureFunction(sl::kFeatureDLSS_RR, "slDLSSDGetOptimalSettings", fn);
        if (rGetSet == sl::Result::eOk && fn) {
            pSlDLSSDGetOptimalSettings = reinterpret_cast<PFun_slDLSSDGetOptimalSettings*>(fn);
        }
        sl::Result rrSup = sl::Result::eErrorFeatureMissing;
        if (pSlDLSSDSetOptions && pSlDLSSDGetOptimalSettings) {
            rrSup = pSlIsFeatureSupported ? pSlIsFeatureSupported(sl::kFeatureDLSS_RR, adapterInfo) : sl::Result::eOk;
            dlssRRSupported = (rrSup == sl::Result::eOk);
        }

        fn = nullptr;
        if (pSlGetFeatureFunction(sl::kFeatureDLSS, "slDLSSSetOptions", fn) == sl::Result::eOk && fn) {
            pSlDLSSSetOptions = reinterpret_cast<PFun_slDLSSSetOptions*>(fn);
        }
        fn = nullptr;
        if (pSlGetFeatureFunction(sl::kFeatureDLSS, "slDLSSGetOptimalSettings", fn) == sl::Result::eOk && fn) {
            pSlDLSSGetOptimalSettings = reinterpret_cast<PFun_slDLSSGetOptimalSettings*>(fn);
        }
        sl::Result srSup = sl::Result::eErrorFeatureMissing;
        if (pSlDLSSSetOptions && pSlDLSSGetOptimalSettings) {
            srSup = pSlIsFeatureSupported ? pSlIsFeatureSupported(sl::kFeatureDLSS, adapterInfo) : sl::Result::eOk;
            dlssSRSupported = (srSup == sl::Result::eOk);
        }

        // Query DLSS-G feature support BEFORE fetching feature functions to avoid
        // Streamline's "'kFeatureDLSS_G' context is missing" error on RTX 20/30 without MFG Unlocker.
        sl::Result fgSup = pSlIsFeatureSupported
            ? pSlIsFeatureSupported(sl::kFeatureDLSS_G, adapterInfo)
            : sl::Result::eErrorFeatureNotSupported;
        if (fgSup == sl::Result::eOk) {
            fn = nullptr;
            if (pSlGetFeatureFunction(sl::kFeatureDLSS_G, "slDLSSGSetOptions", fn) == sl::Result::eOk && fn) {
                pSlDLSSGSetOptions = reinterpret_cast<PFun_slDLSSGSetOptions*>(fn);
            }
            fn = nullptr;
            if (pSlGetFeatureFunction(sl::kFeatureDLSS_G, "slDLSSGGetState", fn) == sl::Result::eOk && fn) {
                pSlDLSSGGetState = reinterpret_cast<PFun_slDLSSGGetState*>(fn);
            }
            dlssGSupported = (pSlDLSSGSetOptions != nullptr);
            dlssGFallbackReason = dlssGSupported ? "" : "missing_dll";
            if (dlssGSupported && pSlDLSSGGetState) {
                sl::DLSSGState fgState{};
                if (pSlDLSSGGetState(viewport, fgState, nullptr) == sl::Result::eOk && fgState.numFramesToGenerateMax > 0) {
                    dlssGMaxMult = std::max(2, int(fgState.numFramesToGenerateMax) + 1);
                }
            }
        } else {
            dlssGSupported = false;
            dlssGFallbackReason = slResultName(fgSup);
        }

        fn = nullptr;
        if (pSlGetFeatureFunction(sl::kFeatureReflex, "slReflexSetOptions", fn) == sl::Result::eOk && fn) {
            pSlReflexSetOptions = reinterpret_cast<PFun_slReflexSetOptions*>(fn);
        }
        fn = nullptr;
        if (pSlGetFeatureFunction(sl::kFeatureReflex, "slReflexSleep", fn) == sl::Result::eOk && fn) {
            pSlReflexSleep = reinterpret_cast<PFun_slReflexSleep*>(fn);
        }
        reflexSupported = (pSlReflexSetOptions != nullptr && pSlReflexSleep != nullptr);

        fn = nullptr;
        if (pSlGetFeatureFunction(sl::kFeaturePCL, "slPCLSetMarker", fn) == sl::Result::eOk && fn) {
            pSlPCLSetMarker = reinterpret_cast<PFun_slPCLSetMarker*>(fn);
        }
        pclSupported = (pSlPCLSetMarker != nullptr);

        std::cout << "[Streamline] Features -> DLSS-RR: " << (dlssRRSupported ? "READY" : "OFF")
                  << " | DLSS-SR: " << (dlssSRSupported ? "READY" : "OFF")
                  << " | DLSS-G: " << (dlssGSupported ? "READY" : "OFF")
                  << " | Reflex: " << (reflexSupported ? "READY" : "OFF")
                  << " | PCL: " << (pclSupported ? "READY" : "OFF") << "\n";

        applyReflexOptions();
        updateDlssResolution(dlssRRSupported ? ReconstructMode::DlssRR : ReconstructMode::Svgf);
    }

    void applyReflexOptions() {
        if (!initialized || !reflexSupported) return;
        sl::ReflexOptions opt{};
        if (reflexMode == ReflexMode::OnBoost) opt.mode = sl::ReflexMode::eLowLatencyWithBoost;
        else if (reflexMode == ReflexMode::On) opt.mode = sl::ReflexMode::eLowLatency;
        else opt.mode = sl::ReflexMode::eOff;
        opt.frameLimitUs = 0;
        pSlReflexSetOptions(opt);
    }

    void updateDlssResolution(ReconstructMode recMode, bool clearEvalFailure = true) {
        if (clearEvalFailure) rrEvalFailedOnce = false;
        loggedResourceTags = false;
        pendingReset = true;
        if (recMode == ReconstructMode::DlssRR && initialized && dlssRRSupported && !rrEvalFailedOnce) {
            sl::DLSSDOptions opt{};
            opt.mode = toSlDlssMode(dlssMode);
            opt.outputWidth = displayW;
            opt.outputHeight = displayH;
            opt.colorBuffersHDR = sl::Boolean::eTrue;
            opt.normalRoughnessMode = sl::DLSSDNormalRoughnessMode::eUnpacked;
            opt.preExposure = 1.0f;
            opt.exposureScale = 1.0f;
            opt.worldToCameraView = slIdentity();
            opt.cameraViewToWorld = slIdentity();
            sl::DLSSDPreset pr = toSlRrPreset(rrPreset);
            opt.dlaaPreset = pr;
            opt.qualityPreset = pr;
            opt.balancedPreset = pr;
            opt.performancePreset = pr;

            sl::DLSSDOptimalSettings settings{};
            sl::Result rOpt = pSlDLSSDGetOptimalSettings(opt, settings);
            if (rOpt == sl::Result::eOk && settings.optimalRenderWidth > 0 && settings.optimalRenderHeight > 0) {
                renderW = settings.optimalRenderWidth;
                renderH = settings.optimalRenderHeight;
            } else {
                float scale = (dlssMode == DlssMode::Off) ? 1.0f
                            : (dlssMode == DlssMode::Quality ? 0.667f
                            : (dlssMode == DlssMode::Balanced ? 0.58f : 0.50f));
                renderW = std::max(320u, uint32_t(displayW * scale) & ~1u);
                renderH = std::max(180u, uint32_t(displayH * scale) & ~1u);
            }
            sl::Result rSet = pSlDLSSDSetOptions(viewport, opt);
            std::cout << "[Streamline] DLSS-RR " << dlssModeName(dlssMode) << " (" << rrPresetName(rrPreset) << "): "
                      << renderW << "x" << renderH << " -> " << displayW << "x" << displayH
                      << " [setOpt=" << int(rSet) << " " << slResultName(rSet) << "]\n";
            return;
        }
        renderW = displayW;
        renderH = displayH;
    }

    bool isDlssRRActive() const {
        return initialized && dlssRRSupported && !rrEvalFailedOnce;
    }

    void beginFrameReflex(uint32_t frameIdx) {
        if (!initialized || !pSlGetNewFrameToken) return;
        pSlGetNewFrameToken(currentFrameToken, &frameIdx);
        if (reflexSupported && currentFrameToken) pSlReflexSleep(*currentFrameToken);
        if (pclSupported && currentFrameToken) pSlPCLSetMarker(sl::PCLMarker::eSimulationStart, *currentFrameToken);
    }
    void markSimulationEnd()    { if (initialized && pclSupported && currentFrameToken) pSlPCLSetMarker(sl::PCLMarker::eSimulationEnd, *currentFrameToken); }
    void markRenderSubmitStart(){ if (initialized && pclSupported && currentFrameToken) pSlPCLSetMarker(sl::PCLMarker::eRenderSubmitStart, *currentFrameToken); }
    void markRenderSubmitEnd()  { if (initialized && pclSupported && currentFrameToken) pSlPCLSetMarker(sl::PCLMarker::eRenderSubmitEnd, *currentFrameToken); }
    void markPresentStart()     { if (initialized && pclSupported && currentFrameToken) pSlPCLSetMarker(sl::PCLMarker::ePresentStart, *currentFrameToken); }
    void markPresentEnd()       { if (initialized && pclSupported && currentFrameToken) pSlPCLSetMarker(sl::PCLMarker::ePresentEnd, *currentFrameToken); }

    bool evaluateDlssRR(VkCommandBuffer cmd,
                        const VkResDesc& inColor,
                        const VkResDesc& outColor,
                        const VkResDesc& depthImg,
                        const VkResDesc& mvecImg,
                        const VkResDesc& reactImg,
                        const VkResDesc& albImg,
                        const VkResDesc& specAlbImg,
                        const VkResDesc& nrmImg,
                        const VkResDesc& roughImg,
                        const VkResDesc& specHitImg,
                        const Vec3& camPos, const Vec3& camRight, const Vec3& camUp, const Vec3& camFwd,
                        float fovRad, float aspect, float jitterX, float jitterY,
                        const Mat4& currViewProj, const Mat4& prevViewProj, bool reset) {
        if (!isDlssRRActive() || !currentFrameToken) return false;

        float tanHalfFov = std::tan(fovRad * 0.5f);
        Mat4 worldToView = Mat4::viewMatrix(camPos, camRight, camUp, camFwd);
        Mat4 viewToWorld{};
        viewToWorld.m[0] = camRight.x;  viewToWorld.m[4] = camUp.x;  viewToWorld.m[8]  = -camFwd.x; viewToWorld.m[12] = camPos.x;
        viewToWorld.m[1] = camRight.y;  viewToWorld.m[5] = camUp.y;  viewToWorld.m[9]  = -camFwd.y; viewToWorld.m[13] = camPos.y;
        viewToWorld.m[2] = camRight.z;  viewToWorld.m[6] = camUp.z;  viewToWorld.m[10] = -camFwd.z; viewToWorld.m[14] = camPos.z;
        viewToWorld.m[3] = 0.0f;        viewToWorld.m[7] = 0.0f;     viewToWorld.m[11] = 0.0f;      viewToWorld.m[15] = 1.0f;

        Mat4 viewToClip = Mat4::projMatrix(tanHalfFov, aspect, 0.1f, 600.0f);
        Mat4 clipToView = Mat4::inverse(viewToClip);
        Mat4 invCurrVP  = Mat4::inverse(currViewProj);
        Mat4 invPrevVP  = Mat4::inverse(prevViewProj);
        Mat4 clipToPrev = Mat4::mul(prevViewProj, invCurrVP);
        Mat4 prevToClip = Mat4::mul(currViewProj, invPrevVP);

        sl::DLSSDOptions rrOpt{};
        rrOpt.mode = toSlDlssMode(dlssMode);
        rrOpt.outputWidth = displayW;
        rrOpt.outputHeight = displayH;
        rrOpt.sharpness = 0.0f;
        rrOpt.preExposure = 1.0f;
        rrOpt.exposureScale = 1.0f;
        rrOpt.colorBuffersHDR = sl::Boolean::eTrue;
        rrOpt.normalRoughnessMode = sl::DLSSDNormalRoughnessMode::eUnpacked;
        rrOpt.worldToCameraView = toSlMat4RowMajor(worldToView);
        rrOpt.cameraViewToWorld = toSlMat4RowMajor(viewToWorld);
        sl::DLSSDPreset pr = toSlRrPreset(rrPreset);
        rrOpt.dlaaPreset = pr;
        rrOpt.qualityPreset = pr;
        rrOpt.balancedPreset = pr;
        rrOpt.performancePreset = pr;

        sl::Result rOpt = pSlDLSSDSetOptions(viewport, rrOpt);
        if (rOpt != sl::Result::eOk) {
            std::cerr << "[Streamline] slDLSSDSetOptions failed: code=" << int(rOpt)
                      << " (" << slResultName(rOpt) << ") — falling back.\n";
            rrEvalFailedOnce = true;
            return false;
        }

        sl::Constants consts{};
        consts.cameraViewToClip = toSlMat4RowMajor(viewToClip);
        consts.clipToCameraView = toSlMat4RowMajor(clipToView);
        consts.clipToLensClip   = slIdentity();
        consts.clipToPrevClip   = toSlMat4RowMajor(clipToPrev);
        consts.prevClipToClip   = toSlMat4RowMajor(prevToClip);
        consts.jitterOffset     = {-jitterX, -jitterY};
        consts.mvecScale        = {1.0f, 1.0f};
        consts.cameraPinholeOffset = {0.0f, 0.0f};
        consts.cameraPos        = {camPos.x, camPos.y, camPos.z};
        consts.cameraRight      = {camRight.x, camRight.y, camRight.z};
        consts.cameraUp         = {camUp.x, camUp.y, camUp.z};
        consts.cameraFwd        = {camFwd.x, camFwd.y, camFwd.z};
        consts.cameraNear       = 0.1f;
        consts.cameraFar        = 600.0f;
        consts.cameraFOV        = fovRad;
        consts.cameraAspectRatio = aspect;
        consts.depthInverted    = sl::Boolean::eFalse;
        consts.cameraMotionIncluded = sl::Boolean::eTrue;
        consts.motionVectors3D  = sl::Boolean::eFalse;
        consts.motionVectorsJittered = sl::Boolean::eFalse;
        bool doReset = reset || pendingReset;
        pendingReset = false;
        consts.reset            = doReset ? sl::Boolean::eTrue : sl::Boolean::eFalse;

        sl::Result rConst = pSlSetConstants(consts, *currentFrameToken, viewport);
        if (rConst != sl::Result::eOk) {
            std::cerr << "[Streamline] slSetConstants failed: code=" << int(rConst)
                      << " (" << slResultName(rConst) << ") — falling back.\n";
            rrEvalFailedOnce = true;
            return false;
        }

        auto makeRes = [](const VkResDesc& d, VkImageLayout layout, uint32_t usage) {
            sl::Resource r(sl::ResourceType::eTex2d, d.image, d.mem, d.view, uint32_t(layout));
            r.width = d.width;
            r.height = d.height;
            r.nativeFormat = uint32_t(d.format);
            r.mipLevels = 1;
            r.arrayLayers = 1;
            r.gpuVirtualAddress = 0;
            r.flags = 0;
            r.usage = usage;
            r.internalFlags = 0;
            r.reserved = 0;
            return r;
        };

        const uint32_t rwUsage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        sl::Resource rIn      = makeRes(inColor,    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rOut     = makeRes(outColor,   VK_IMAGE_LAYOUT_GENERAL,                  rwUsage);
        sl::Resource rDepth   = makeRes(depthImg,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rMvec    = makeRes(mvecImg,    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rReact   = makeRes(reactImg,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rAlb     = makeRes(albImg,     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rSpecAlb = makeRes(specAlbImg, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rNrm     = makeRes(nrmImg,     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rRough   = makeRes(roughImg,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rSpecHit = makeRes(specHitImg, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);

        sl::Extent renExt{0, 0, renderW, renderH};
        sl::Extent outExt{0, 0, displayW, displayH};

        sl::ResourceTag tags[10] = {
            sl::ResourceTag(&rIn,      sl::kBufferTypeScalingInputColor,    sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rOut,     sl::kBufferTypeScalingOutputColor,   sl::ResourceLifecycle::eOnlyValidNow, &outExt),
            sl::ResourceTag(&rDepth,   sl::kBufferTypeDepth,                sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rMvec,    sl::kBufferTypeMotionVectors,        sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rReact,   sl::kBufferTypeBiasCurrentColorHint, sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rAlb,     sl::kBufferTypeAlbedo,               sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rSpecAlb, sl::kBufferTypeSpecularAlbedo,       sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rNrm,     sl::kBufferTypeNormals,              sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rRough,   sl::kBufferTypeRoughness,            sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rSpecHit, sl::kBufferTypeSpecularHitDistance,  sl::ResourceLifecycle::eOnlyValidNow, &renExt)
        };
        if (!loggedResourceTags) {
            loggedResourceTags = true;
            static const char* tagNames[10] = {
                "ScalingInputColor", "ScalingOutputColor", "Depth", "MotionVectors",
                "BiasCurrentColorHint(Reactive)", "Albedo", "SpecularAlbedo",
                "Normals", "Roughness", "SpecularHitDistance"
            };
            int zeroCount = 0;
            std::cout << "[Streamline] ResourceTag Audit (sizeof(sl::Resource)=" << sizeof(sl::Resource) << "):\n";
            for (int ti = 0; ti < 10; ++ti) {
                const sl::Resource* res = tags[ti].resource;
                if (!res || res->nativeFormat == 0) zeroCount++;
                std::cout << "  [" << ti << "] " << tagNames[ti]
                          << " | nativeFormat=" << (res ? res->nativeFormat : 0)
                          << " (" << vkFormatName(res ? res->nativeFormat : 0) << ")"
                          << " | " << (res ? res->width : 0) << "x" << (res ? res->height : 0) << "\n";
            }
            std::cout << "[Streamline] ResourceTag Audit complete: "
                      << (zeroCount == 0 ? "ALL VALID (0 undefined formats)" : "WARNING: UNDEFINED FORMATS DETECTED!") << "\n";
        }
        sl::Result rTag = pSlSetTagForFrame(*currentFrameToken, viewport, tags, 10, cmd);
        if (rTag != sl::Result::eOk) {
            std::cerr << "[Streamline] slSetTagForFrame failed: code=" << int(rTag)
                      << " (" << slResultName(rTag) << ") — falling back.\n";
            rrEvalFailedOnce = true;
            return false;
        }

        const sl::BaseStructure* inputs[] = { &viewport };
        sl::Result rEval = pSlEvaluateFeature(sl::kFeatureDLSS_RR, *currentFrameToken, inputs, 1, cmd);
        if (rEval != sl::Result::eOk) {
            std::cerr << "[Streamline] slEvaluateFeature(DLSS_RR) failed: code=" << int(rEval)
                      << " (" << slResultName(rEval) << ") — falling back.\n";
            rrEvalFailedOnce = true;
            return false;
        }
        return true;
    }

    bool isDlssSRActive() const {
        return initialized && dlssSRSupported && !srEvalFailedOnce;
    }

    bool isDlssGActive() const {
        return initialized && dlssGSupported && dlssGEnabled;
    }

    void updateDlssSRResolution(UpscalerPreset preset, bool clearEvalFailure = true) {
        if (clearEvalFailure) srEvalFailedOnce = false;
        pendingReset = true;
        if (initialized && dlssSRSupported && !srEvalFailedOnce && pSlDLSSSetOptions && pSlDLSSGetOptimalSettings) {
            sl::DLSSOptions opt{};
            opt.mode = toSlDlssModeFromPreset(preset);
            opt.outputWidth = displayW;
            opt.outputHeight = displayH;
            opt.colorBuffersHDR = sl::Boolean::eTrue;
            opt.preExposure = 1.0f;
            opt.exposureScale = 1.0f;
            sl::DLSSOptimalSettings settings{};
            sl::Result rOpt = pSlDLSSGetOptimalSettings(opt, settings);
            if (rOpt == sl::Result::eOk && settings.optimalRenderWidth > 0 && settings.optimalRenderHeight > 0) {
                renderW = settings.optimalRenderWidth;
                renderH = settings.optimalRenderHeight;
            } else {
                float sc = (preset == UpscalerPreset::NativeAA) ? 1.0f
                         : (preset == UpscalerPreset::Quality ? (1.0f / 1.5f)
                         : (preset == UpscalerPreset::Balanced ? (1.0f / 1.7f)
                         : (preset == UpscalerPreset::Performance ? 0.5f : (1.0f / 3.0f))));
                renderW = std::max(320u, uint32_t(displayW * sc) & ~1u);
                renderH = std::max(180u, uint32_t(displayH * sc) & ~1u);
            }
            pSlDLSSSetOptions(viewport, opt);
            return;
        }
        renderW = displayW;
        renderH = displayH;
    }

    bool configureDlssG(bool enable, int requestedMult, bool isHeadless,
                        uint32_t swapImgCount = 0,
                        VkFormat swapFmt = VK_FORMAT_UNDEFINED,
                        VkFormat depthFmt = VK_FORMAT_UNDEFINED,
                        VkFormat mvecFmt = VK_FORMAT_UNDEFINED,
                        VkFormat hudlessFmt = VK_FORMAT_UNDEFINED) {
        if (isHeadless) {
            dlssGEnabled = false;
            dlssGActiveMult = 1;
            dlssGFallbackReason = "headless";
            return false;
        }
        if (!initialized || !dlssGSupported || !pSlDLSSGSetOptions) {
            dlssGEnabled = false;
            dlssGActiveMult = 1;
            if (dlssGFallbackReason.empty()) dlssGFallbackReason = "missing_dll";
            return false;
        }
        // Streamline DLSS-G requires Reflex active at runtime (eFailReflexNotDetectedAtRuntime otherwise)
        if (enable && reflexSupported && reflexMode == ReflexMode::Off) {
            reflexMode = ReflexMode::OnBoost;
            applyReflexOptions();
        }
        sl::DLSSGOptions opt{};
        int mult = sanitizeFrameGenMult(requestedMult);
        if (dlssGMaxMult >= 2) {
            mult = std::min(mult, dlssGMaxMult);
        }
        opt.mode = enable ? sl::DLSSGMode::eOn : sl::DLSSGMode::eOff;
        opt.numFramesToGenerate = enable ? uint32_t(std::max(1, mult - 1)) : 0u;
        opt.numBackBuffers = swapImgCount;
        opt.colorWidth = displayW;
        opt.colorHeight = displayH;
        opt.mvecDepthWidth = renderW;
        opt.mvecDepthHeight = renderH;
        opt.colorBufferFormat = uint32_t(swapFmt);
        opt.depthBufferFormat = uint32_t(depthFmt);
        opt.mvecBufferFormat = uint32_t(mvecFmt);
        opt.hudLessBufferFormat = uint32_t(hudlessFmt);
        sl::Result r = pSlDLSSGSetOptions(viewport, opt);
        if (r != sl::Result::eOk) {
            dlssGEnabled = false;
            dlssGActiveMult = 1;
            dlssGFallbackReason = slResultName(r);
            return false;
        }
        if (enable && pSlDLSSGGetState) {
            sl::DLSSGState st{};
            if (pSlDLSSGGetState(viewport, st, &opt) == sl::Result::eOk) {
                if (st.numFramesToGenerateMax > 0) {
                    dlssGMaxMult = std::max(2, int(st.numFramesToGenerateMax) + 1);
                    mult = std::min(mult, dlssGMaxMult);
                }
                if (st.status != sl::DLSSGStatus::eOk) {
                    std::cout << "[Streamline] DLSS-G state status=0x" << std::hex << uint32_t(st.status) << std::dec << "\n";
                }
            }
        }
        dlssGEnabled = enable;
        dlssGActiveMult = enable ? mult : 1;
        dlssGFallbackReason.clear();
        return enable;
    }

    // Returns actual frames presented to display since the last poll (including DLSS-G / MFG generated frames)
    uint32_t pollDlssGPresentedFrames() {
        if (!isDlssGActive()) return 1u;
        if (pSlDLSSGGetState) {
            sl::DLSSGState st{};
            if (pSlDLSSGGetState(viewport, st, nullptr) == sl::Result::eOk && st.numFramesActuallyPresented > 0) {
                return st.numFramesActuallyPresented;
            }
        }
        return uint32_t(std::max(1, dlssGActiveMult));
    }

    // Tag HUDLess color (pre-ImGui) and, when DLSS-RR/SR did not run, supply camera constants + depth + motion vectors for DLSS-G
    void tagFrameForDlssG(VkCommandBuffer cmd,
                          bool constantsAlreadySet,
                          const VkResDesc& hudlessColor,
                          VkImageLayout hudlessLayout,
                          const VkResDesc& depthImg,
                          const VkResDesc& mvecImg,
                          const Vec3& camPos, const Vec3& camRight, const Vec3& camUp, const Vec3& camFwd,
                          float fovRad, float aspect, float jitterX, float jitterY,
                          const Mat4& currViewProj, const Mat4& prevViewProj, bool reset) {
        if (!isDlssGActive() || !currentFrameToken || !pSlSetTagForFrame) return;

        if (!constantsAlreadySet && pSlSetConstants) {
            float tanHalfFov = std::tan(fovRad * 0.5f);
            Mat4 viewToClip = Mat4::projMatrix(tanHalfFov, aspect, 0.1f, 600.0f);
            Mat4 clipToView = Mat4::inverse(viewToClip);
            Mat4 invCurrVP  = Mat4::inverse(currViewProj);
            Mat4 invPrevVP  = Mat4::inverse(prevViewProj);
            Mat4 clipToPrev = Mat4::mul(prevViewProj, invCurrVP);
            Mat4 prevToClip = Mat4::mul(currViewProj, invPrevVP);

            sl::Constants consts{};
            consts.cameraViewToClip = toSlMat4RowMajor(viewToClip);
            consts.clipToCameraView = toSlMat4RowMajor(clipToView);
            consts.clipToLensClip   = slIdentity();
            consts.clipToPrevClip   = toSlMat4RowMajor(clipToPrev);
            consts.prevClipToClip   = toSlMat4RowMajor(prevToClip);
            consts.jitterOffset     = {-jitterX, -jitterY};
            consts.mvecScale        = {1.0f, 1.0f};
            consts.cameraPinholeOffset = {0.0f, 0.0f};
            consts.cameraPos        = {camPos.x, camPos.y, camPos.z};
            consts.cameraRight      = {camRight.x, camRight.y, camRight.z};
            consts.cameraUp         = {camUp.x, camUp.y, camUp.z};
            consts.cameraFwd        = {camFwd.x, camFwd.y, camFwd.z};
            consts.cameraNear       = 0.1f;
            consts.cameraFar        = 600.0f;
            consts.cameraFOV        = fovRad;
            consts.cameraAspectRatio = aspect;
            consts.depthInverted    = sl::Boolean::eFalse;
            consts.cameraMotionIncluded = sl::Boolean::eTrue;
            consts.motionVectors3D  = sl::Boolean::eFalse;
            consts.motionVectorsJittered = sl::Boolean::eFalse;
            bool doReset = reset || pendingReset;
            pendingReset = false;
            consts.reset            = doReset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
            pSlSetConstants(consts, *currentFrameToken, viewport);
        }

        auto makeRes = [](const VkResDesc& d, VkImageLayout layout, uint32_t usage) {
            sl::Resource r(sl::ResourceType::eTex2d, d.image, d.mem, d.view, uint32_t(layout));
            r.width = d.width; r.height = d.height; r.nativeFormat = uint32_t(d.format);
            r.mipLevels = 1; r.arrayLayers = 1; r.usage = usage;
            return r;
        };
        const uint32_t rwUsage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        sl::Resource rHudless = makeRes(hudlessColor, hudlessLayout, rwUsage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        sl::Resource rDepth   = makeRes(depthImg, VK_IMAGE_LAYOUT_GENERAL, rwUsage);
        sl::Resource rMvec    = makeRes(mvecImg,  VK_IMAGE_LAYOUT_GENERAL, rwUsage);

        sl::Extent renExt{0, 0, depthImg.width, depthImg.height};
        sl::Extent outExt{0, 0, hudlessColor.width, hudlessColor.height};
        sl::ResourceTag tags[3] = {
            sl::ResourceTag(&rHudless, sl::kBufferTypeHUDLessColor,  sl::ResourceLifecycle::eValidUntilPresent, &outExt),
            sl::ResourceTag(&rDepth,   sl::kBufferTypeDepth,         sl::ResourceLifecycle::eValidUntilPresent, &renExt),
            sl::ResourceTag(&rMvec,    sl::kBufferTypeMotionVectors, sl::ResourceLifecycle::eValidUntilPresent, &renExt)
        };
        pSlSetTagForFrame(*currentFrameToken, viewport, tags, 3, cmd);
    }

    bool evaluateDlssSR(VkCommandBuffer cmd,
                        UpscalerPreset preset,
                        const VkResDesc& inColor,
                        const VkResDesc& outColor,
                        const VkResDesc& depthImg,
                        const VkResDesc& mvecImg,
                        const VkResDesc& reactImg,
                        const Vec3& camPos, const Vec3& camRight, const Vec3& camUp, const Vec3& camFwd,
                        float fovRad, float aspect, float jitterX, float jitterY,
                        const Mat4& currViewProj, const Mat4& prevViewProj, bool reset) {
        if (!isDlssSRActive() || !currentFrameToken) return false;

        float tanHalfFov = std::tan(fovRad * 0.5f);
        Mat4 viewToClip = Mat4::projMatrix(tanHalfFov, aspect, 0.1f, 600.0f);
        Mat4 clipToView = Mat4::inverse(viewToClip);
        Mat4 invCurrVP  = Mat4::inverse(currViewProj);
        Mat4 invPrevVP  = Mat4::inverse(prevViewProj);
        Mat4 clipToPrev = Mat4::mul(prevViewProj, invCurrVP);
        Mat4 prevToClip = Mat4::mul(currViewProj, invPrevVP);

        sl::DLSSOptions srOpt{};
        srOpt.mode = toSlDlssModeFromPreset(preset);
        srOpt.outputWidth = displayW;
        srOpt.outputHeight = displayH;
        srOpt.preExposure = 1.0f;
        srOpt.exposureScale = 1.0f;
        srOpt.colorBuffersHDR = sl::Boolean::eTrue;
        if (pSlDLSSSetOptions(viewport, srOpt) != sl::Result::eOk) {
            srEvalFailedOnce = true;
            return false;
        }

        sl::Constants consts{};
        consts.cameraViewToClip = toSlMat4RowMajor(viewToClip);
        consts.clipToCameraView = toSlMat4RowMajor(clipToView);
        consts.clipToLensClip   = slIdentity();
        consts.clipToPrevClip   = toSlMat4RowMajor(clipToPrev);
        consts.prevClipToClip   = toSlMat4RowMajor(prevToClip);
        consts.jitterOffset     = {-jitterX, -jitterY};
        consts.mvecScale        = {1.0f, 1.0f};
        consts.cameraPos        = {camPos.x, camPos.y, camPos.z};
        consts.cameraRight      = {camRight.x, camRight.y, camRight.z};
        consts.cameraUp         = {camUp.x, camUp.y, camUp.z};
        consts.cameraFwd        = {camFwd.x, camFwd.y, camFwd.z};
        consts.cameraNear       = 0.1f;
        consts.cameraFar        = 600.0f;
        consts.cameraFOV        = fovRad;
        consts.cameraAspectRatio = aspect;
        consts.depthInverted    = sl::Boolean::eFalse;
        consts.cameraMotionIncluded = sl::Boolean::eTrue;
        consts.motionVectors3D  = sl::Boolean::eFalse;
        consts.motionVectorsJittered = sl::Boolean::eFalse;
        bool doReset = reset || pendingReset;
        pendingReset = false;
        consts.reset            = doReset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
        if (pSlSetConstants(consts, *currentFrameToken, viewport) != sl::Result::eOk) {
            srEvalFailedOnce = true;
            return false;
        }

        auto makeRes = [](const VkResDesc& d, VkImageLayout layout, uint32_t usage) {
            sl::Resource r(sl::ResourceType::eTex2d, d.image, d.mem, d.view, uint32_t(layout));
            r.width = d.width; r.height = d.height; r.nativeFormat = uint32_t(d.format);
            r.mipLevels = 1; r.arrayLayers = 1; r.usage = usage;
            return r;
        };
        const uint32_t rwUsage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        sl::Resource rIn    = makeRes(inColor,  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rOut   = makeRes(outColor, VK_IMAGE_LAYOUT_GENERAL,                  rwUsage);
        sl::Resource rDepth = makeRes(depthImg, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rMvec  = makeRes(mvecImg,  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);
        sl::Resource rReact = makeRes(reactImg, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, rwUsage);

        sl::Extent renExt{0, 0, inColor.width, inColor.height};
        sl::Extent outExt{0, 0, outColor.width, outColor.height};
        sl::ResourceTag tags[5] = {
            sl::ResourceTag(&rIn,    sl::kBufferTypeScalingInputColor,    sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rOut,   sl::kBufferTypeScalingOutputColor,   sl::ResourceLifecycle::eOnlyValidNow, &outExt),
            sl::ResourceTag(&rDepth, sl::kBufferTypeDepth,                sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rMvec,  sl::kBufferTypeMotionVectors,        sl::ResourceLifecycle::eOnlyValidNow, &renExt),
            sl::ResourceTag(&rReact, sl::kBufferTypeBiasCurrentColorHint, sl::ResourceLifecycle::eOnlyValidNow, &renExt)
        };
        if (pSlSetTagForFrame(*currentFrameToken, viewport, tags, 5, cmd) != sl::Result::eOk) {
            srEvalFailedOnce = true;
            return false;
        }
        const sl::BaseStructure* inputs[] = { &viewport };
        if (pSlEvaluateFeature(sl::kFeatureDLSS, *currentFrameToken, inputs, 1, cmd) != sl::Result::eOk) {
            srEvalFailedOnce = true;
            return false;
        }
        return true;
    }

    void shutdown() {
        if (initialized && pSlShutdown) {
            pSlShutdown();
            initialized = false;
        }
    }
#else
    static bool readMfgUnlockerConfig() { return false; }
    static bool writeMfgUnlockerConfig(bool) { return false; }
    static bool relaunchSelfWithMfg(bool, const std::string&) { return false; }
    bool initPreVulkan(bool = false) { return false; }
    void* getInterposedVkProcAddr() const { return nullptr; }
    void* getInterposerModule() const { return nullptr; }
    void initPostVulkan(VkInstance, VkPhysicalDevice, VkDevice, uint32_t, uint32_t w, uint32_t h, bool = false) {
        displayW = renderW = w;
        displayH = renderH = h;
    }
    void applyReflexOptions() {}
    void updateDlssResolution(ReconstructMode = ReconstructMode::Svgf, bool = true) {
        renderW = displayW;
        renderH = displayH;
        pendingReset = true;
    }
    bool isDlssRRActive() const { return false; }
    bool isDlssSRActive() const { return false; }
    bool isDlssGActive() const { return false; }
    uint32_t pollDlssGPresentedFrames() { return 1u; }
    void updateDlssSRResolution(UpscalerPreset = UpscalerPreset::NativeAA, bool = true) {
        renderW = displayW;
        renderH = displayH;
        pendingReset = true;
    }
    bool configureDlssG(bool, int, bool isHeadless,
                        uint32_t = 0, VkFormat = VK_FORMAT_UNDEFINED,
                        VkFormat = VK_FORMAT_UNDEFINED, VkFormat = VK_FORMAT_UNDEFINED,
                        VkFormat = VK_FORMAT_UNDEFINED) {
        dlssGEnabled = false;
        dlssGActiveMult = 1;
        dlssGFallbackReason = isHeadless ? "headless" : "unsupported_platform";
        return false;
    }
    void tagFrameForDlssG(VkCommandBuffer, bool, const VkResDesc&, VkImageLayout,
                          const VkResDesc&, const VkResDesc&,
                          const Vec3&, const Vec3&, const Vec3&, const Vec3&,
                          float, float, float, float, const Mat4&, const Mat4&, bool) {}
    bool evaluateDlssSR(VkCommandBuffer, UpscalerPreset, const VkResDesc&, const VkResDesc&,
                        const VkResDesc&, const VkResDesc&, const VkResDesc&,
                        const Vec3&, const Vec3&, const Vec3&, const Vec3&,
                        float, float, float, float, const Mat4&, const Mat4&, bool) {
        return false;
    }
    void beginFrameReflex(uint32_t) {}
    void markSimulationEnd() {}
    void markRenderSubmitStart() {}
    void markRenderSubmitEnd() {}
    void markPresentStart() {}
    void markPresentEnd() {}
    bool evaluateDlssRR(VkCommandBuffer, const VkResDesc&, const VkResDesc&, const VkResDesc&,
                        const VkResDesc&, const VkResDesc&, const VkResDesc&, const VkResDesc&,
                        const VkResDesc&, const VkResDesc&, const VkResDesc&,
                        const Vec3&, const Vec3&, const Vec3&, const Vec3&,
                        float, float, float, float, const Mat4&, const Mat4&, bool) {
        return false;
    }
    void shutdown() {}
#endif
};

} // namespace aether
