#include "rtxgi_ddgi_pass.hpp"

#include <fstream>
#include <iostream>

namespace rayseed::donut_core {

RtxgiDdgiPass::~RtxgiDdgiPass() {
    destroy();
}

bool RtxgiDdgiPass::loadSpv(const std::filesystem::path& path, std::vector<uint8_t>& out) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        std::cerr << "[RaySeed RTXGI] Missing SPIR-V: " << path << "\n";
        return false;
    }
    const std::streamsize size = ifs.tellg();
    if (size <= 0 || (size % 4) != 0) {
        std::cerr << "[RaySeed RTXGI] Invalid SPIR-V size: " << path << "\n";
        return false;
    }
    out.resize(static_cast<size_t>(size));
    ifs.seekg(0, std::ios::beg);
    return ifs.read(reinterpret_cast<char*>(out.data()), size).good();
}

bool RtxgiDdgiPass::init(VkDevice device,
                         VkPhysicalDevice physicalDevice,
                         VkDescriptorPool descriptorPool,
                         VkCommandBuffer initCmd,
                         const std::filesystem::path& spirvDir,
                         const RtxgiDdgiConfig& cfg) {
    destroy();
    if (device == VK_NULL_HANDLE || physicalDevice == VK_NULL_HANDLE ||
        descriptorPool == VK_NULL_HANDLE || initCmd == VK_NULL_HANDLE) {
        std::cerr << "[RaySeed RTXGI] Invalid Vulkan handles passed to init()\n";
        return false;
    }
    m_device = device;
    m_config = cfg;

    auto ok = loadSpv(spirvDir / "rtxgi_probe_blend_irr.spv", m_blendIrrSpv)
           && loadSpv(spirvDir / "rtxgi_probe_blend_dist.spv", m_blendDistSpv)
           && loadSpv(spirvDir / "rtxgi_probe_relocate.spv", m_relocSpv)
           && loadSpv(spirvDir / "rtxgi_probe_relocate_reset.spv", m_relocResetSpv)
           && loadSpv(spirvDir / "rtxgi_probe_classify.spv", m_classSpv)
           && loadSpv(spirvDir / "rtxgi_probe_classify_reset.spv", m_classResetSpv)
           && loadSpv(spirvDir / "rtxgi_variability_reduce.spv", m_varRedSpv)
           && loadSpv(spirvDir / "rtxgi_variability_extra.spv", m_varExtraSpv);
    if (!ok) return false;

    rtxgi::DDGIVolumeDesc desc{};
    desc.name = "RaySeed_Main_DDGI";
    desc.index = 0;
    desc.rngSeed = 1337u;
    desc.origin = { cfg.origin[0], cfg.origin[1], cfg.origin[2] };
    desc.probeSpacing = { cfg.probeSpacing[0], cfg.probeSpacing[1], cfg.probeSpacing[2] };
    desc.probeCounts = { cfg.probeCounts[0], cfg.probeCounts[1], cfg.probeCounts[2] };
    desc.probeNumRays = cfg.raysPerProbe;
    desc.probeNumIrradianceTexels = 8;
    desc.probeNumDistanceTexels = 16;
    desc.probeHysteresis = cfg.hysteresis;
    desc.probeViewBias = cfg.viewBias;
    desc.probeNormalBias = cfg.normalBias;
    desc.probeRayDataFormat = rtxgi::EDDGIVolumeTextureFormat::F32x4;
    desc.probeIrradianceFormat = rtxgi::EDDGIVolumeTextureFormat::U32;
    desc.probeDistanceFormat = rtxgi::EDDGIVolumeTextureFormat::F16x2;
    desc.probeDataFormat = rtxgi::EDDGIVolumeTextureFormat::F16x4;
    desc.probeVariabilityFormat = rtxgi::EDDGIVolumeTextureFormat::F32;
    desc.probeRelocationEnabled = cfg.enableRelocation;
    desc.probeClassificationEnabled = cfg.enableClassification;
    desc.probeVariabilityEnabled = cfg.enableVariability;
    desc.probeScrollOffsets = { 0, 0, 0 };

    rtxgi::vulkan::DDGIVolumeResources res{};
    res.managed.enabled = true;
    res.managed.device = device;
    res.managed.physicalDevice = physicalDevice;
    res.managed.descriptorPool = descriptorPool;

    res.managed.probeBlendingIrradianceCS = { m_blendIrrSpv.data(), m_blendIrrSpv.size() };
    res.managed.probeBlendingDistanceCS = { m_blendDistSpv.data(), m_blendDistSpv.size() };
    res.managed.probeRelocation.updateCS = { m_relocSpv.data(), m_relocSpv.size() };
    res.managed.probeRelocation.resetCS = { m_relocResetSpv.data(), m_relocResetSpv.size() };
    res.managed.probeClassification.updateCS = { m_classSpv.data(), m_classSpv.size() };
    res.managed.probeClassification.resetCS = { m_classResetSpv.data(), m_classResetSpv.size() };
    res.managed.probeVariability.reductionCS = { m_varRedSpv.data(), m_varRedSpv.size() };
    res.managed.probeVariability.extraReductionCS = { m_varExtraSpv.data(), m_varExtraSpv.size() };

    rtxgi::ERTXGIStatus status = m_volume.Create(initCmd, desc, res);
    if (status != rtxgi::ERTXGIStatus::OK) {
        std::cerr << "[RaySeed RTXGI] DDGIVolume::Create failed (status=" << static_cast<int>(status) << ")\n";
        return false;
    }

    m_volume.ClearProbes(initCmd);
    m_initialized = true;
    std::cout << "[RaySeed RTXGI] Official DDGIVolume initialized ("
              << cfg.probeCounts[0] << "x" << cfg.probeCounts[1] << "x" << cfg.probeCounts[2]
              << ", " << cfg.raysPerProbe << " rpp)\n";
    return true;
}

void RtxgiDdgiPass::destroy() {
    if (m_initialized) {
        m_volume.Destroy();
        m_initialized = false;
    }
    m_device = VK_NULL_HANDLE;
}

void RtxgiDdgiPass::beginFrame(VkCommandBuffer cmd, uint32_t frameIndex, const float cameraPos[3]) {
    if (!m_initialized) return;

    if (m_config.scrollWithCamera) {
        m_volume.ScrollOrigin({ cameraPos[0], cameraPos[1], cameraPos[2] });
    }
    m_volume.Update();

    rtxgi::vulkan::DDGIVolume* vols[1] = { &m_volume };
    rtxgi::vulkan::UploadDDGIVolumeConstants(m_device, cmd, frameIndex & 1u, 1u, vols);
}

void RtxgiDdgiPass::runOfficialUpdates(VkCommandBuffer cmd) {
    if (!m_initialized) return;
    rtxgi::vulkan::DDGIVolume* vols[1] = { &m_volume };

    rtxgi::vulkan::UpdateDDGIVolumeProbes(cmd, 1u, vols);
    if (m_config.enableRelocation) {
        rtxgi::vulkan::RelocateDDGIVolumeProbes(cmd, 1u, vols);
    }
    if (m_config.enableClassification) {
        rtxgi::vulkan::ClassifyDDGIVolumeProbes(cmd, 1u, vols);
    }
    if (m_config.enableVariability) {
        rtxgi::vulkan::CalculateDDGIVolumeVariability(cmd, 1u, vols);
    }
}

float RtxgiDdgiPass::readAverageVariability(VkDevice device) {
    if (!m_initialized || !m_config.enableVariability) return 1.0f;
    rtxgi::vulkan::DDGIVolume* vols[1] = { &m_volume };
    rtxgi::vulkan::ReadbackDDGIVolumeVariability(device, 1u, vols);
    return m_volume.GetVolumeAverageVariability();
}

} // namespace rayseed::donut_core
