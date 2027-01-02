#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>
#include <rtxgi/ddgi/gfx/DDGIVolume_VK.h>

namespace rayseed::donut_core {

struct RtxgiDdgiConfig {
    float    origin[3]       = { 0.0f, 3.0f, 0.0f };
    float    probeSpacing[3] = { 2.0f, 1.5f, 2.0f };
    int32_t  probeCounts[3]  = { 16, 8, 16 };
    int32_t  raysPerProbe    = 128;
    float    hysteresis      = 0.97f;
    float    viewBias        = 0.2f;
    float    normalBias      = 0.1f;
    bool     enableRelocation     = true;
    bool     enableClassification = true;
    bool     enableVariability    = false;
    bool     scrollWithCamera     = true;
};

// Thin host wrapper around official NVIDIA RTXGI-DDGI (rtxgi::vulkan::DDGIVolume).
// Zero custom DDGI math: SDK manages probe textures, borders, relocation, classification & scrolling.
class RtxgiDdgiPass {
public:
    RtxgiDdgiPass() = default;
    ~RtxgiDdgiPass();

    RtxgiDdgiPass(const RtxgiDdgiPass&) = delete;
    RtxgiDdgiPass& operator=(const RtxgiDdgiPass&) = delete;

    bool init(VkDevice device,
              VkPhysicalDevice physicalDevice,
              VkDescriptorPool descriptorPool,
              const std::filesystem::path& spirvDir,
              const RtxgiDdgiConfig& cfg);

    void destroy();

    // Per-frame update: advances rotation matrix / camera scroll and uploads GPU constants.
    void beginFrame(VkCommandBuffer cmd, uint32_t frameIndex, const float cameraPos[3]);

    // Call immediately AFTER RaySeed's RayQuery CS_ProbeTrace writes into probeRayDataView().
    void runOfficialUpdates(VkCommandBuffer cmd);

    // Optional convergence readback to pause probe tracing when light field stabilizes.
    float readAverageVariability(VkDevice device);

    bool isReady() const { return m_initialized; }
    rtxgi::vulkan::DDGIVolume& volume() { return m_volume; }
    const rtxgi::vulkan::DDGIVolume& volume() const { return m_volume; }

    VkImageView probeRayDataView() const { return m_volume.GetProbeRayDataView(); }
    VkImageView probeIrradianceView() const { return m_volume.GetProbeIrradianceView(); }
    VkImageView probeDistanceView() const { return m_volume.GetProbeDistanceView(); }
    VkImageView probeDataView() const { return m_volume.GetProbeDataView(); }
    VkBuffer    constantsBuffer() const { return m_volume.GetConstantsBuffer(); }

private:
    static bool loadSpv(const std::filesystem::path& path, std::vector<uint8_t>& out);

    VkDevice                  m_device = VK_NULL_HANDLE;
    rtxgi::vulkan::DDGIVolume m_volume{};
    RtxgiDdgiConfig           m_config{};
    bool                      m_initialized = false;

    // Keep SPIR-V buffers alive until DDGIVolume::Create consumes them.
    std::vector<uint8_t> m_blendIrrSpv;
    std::vector<uint8_t> m_blendDistSpv;
    std::vector<uint8_t> m_relocSpv;
    std::vector<uint8_t> m_relocResetSpv;
    std::vector<uint8_t> m_classSpv;
    std::vector<uint8_t> m_classResetSpv;
    std::vector<uint8_t> m_varRedSpv;
    std::vector<uint8_t> m_varExtraSpv;
};

} // namespace rayseed::donut_core
