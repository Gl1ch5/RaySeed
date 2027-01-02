#include "nrd_passes.hpp"

#include <cstdio>
#include <cstring>
#include <iostream>

#ifdef RAYSEED_HAS_NRD_INTEGRATION
  #include <NRDIntegration.hpp>
#endif

namespace rayseed::donut_core {

NrdPasses::~NrdPasses() {
    destroy();
}

void NrdPasses::fillDefaultCommonSettings(nrd::CommonSettings& cs, const NrdFrameSettings& fs) {
    std::memset(&cs, 0, sizeof(cs));
    std::memcpy(cs.viewToClipMatrix, fs.viewToClip, sizeof(fs.viewToClip));
    std::memcpy(cs.viewToClipMatrixPrev, fs.viewToClipPrev, sizeof(fs.viewToClipPrev));
    std::memcpy(cs.worldToViewMatrix, fs.worldToView, sizeof(fs.worldToView));
    std::memcpy(cs.worldToViewMatrixPrev, fs.worldToViewPrev, sizeof(fs.worldToViewPrev));

    cs.cameraJitter[0] = fs.jitter[0];
    cs.cameraJitter[1] = fs.jitter[1];
    cs.cameraJitterPrev[0] = fs.jitterPrev[0];
    cs.cameraJitterPrev[1] = fs.jitterPrev[1];

    cs.resourceSize[0] = static_cast<uint16_t>(fs.width);
    cs.resourceSize[1] = static_cast<uint16_t>(fs.height);
    cs.resourceSizePrev[0] = static_cast<uint16_t>(fs.width);
    cs.resourceSizePrev[1] = static_cast<uint16_t>(fs.height);
    cs.rectSize[0] = static_cast<uint16_t>(fs.width);
    cs.rectSize[1] = static_cast<uint16_t>(fs.height);
    cs.rectSizePrev[0] = static_cast<uint16_t>(fs.width);
    cs.rectSizePrev[1] = static_cast<uint16_t>(fs.height);

    cs.frameIndex = fs.frameIndex;
    cs.accumulationMode = fs.resetHistory ? nrd::AccumulationMode::RESTART : nrd::AccumulationMode::CONTINUE;
    cs.motionVectorScale[0] = 1.0f;
    cs.motionVectorScale[1] = 1.0f;
    cs.isMotionVectorInWorldSpace = false;
    cs.enableValidation = false;
    cs.isBaseColorMetalnessAvailable = fs.enableSpecularMvMod;
}

void NrdPasses::fillDefaultSigmaSettings(nrd::SigmaSettings& ss, const NrdFrameSettings& fs) {
    ss = {};
    ss.lightDirection[0] = fs.sunDir[0];
    ss.lightDirection[1] = fs.sunDir[1];
    ss.lightDirection[2] = fs.sunDir[2];
    ss.planeDistanceSensitivity = 0.02f;
    ss.maxStabilizedFrameNum = 5;
}

void NrdPasses::fillDefaultAoSettings(nrd::ReblurSettings& rs, const NrdFrameSettings& fs) {
    rs = {};
    rs.hitDistanceParameters = { 3.0f, 0.1f, 20.0f, -25.0f };
    rs.maxAccumulatedFrameNum = 30;
    rs.maxFastAccumulatedFrameNum = 6;
    rs.diffusePrepassBlurRadius = 30.0f;
    rs.maxBlurRadius = 30.0f;
    rs.minBlurRadius = 1.0f;
    rs.enableAntiFirefly = fs.enableAntiFirefly;
    rs.hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::AREA_3X3;
    rs.checkerboardMode = nrd::CheckerboardMode::OFF;
}

void NrdPasses::fillDefaultSpecularSettings(nrd::ReblurSettings& rs, const NrdFrameSettings& fs) {
    rs = {};
    rs.hitDistanceParameters = { 3.0f, 0.1f, 20.0f, -25.0f };
    rs.maxAccumulatedFrameNum = 24;
    rs.maxFastAccumulatedFrameNum = 5;
    rs.specularPrepassBlurRadius = 20.0f;
    rs.maxBlurRadius = 24.0f;
    rs.minBlurRadius = 0.5f;
    rs.lobeAngleFraction = 0.15f;
    rs.roughnessFraction = 0.15f;
    rs.enableAntiFirefly = fs.enableAntiFirefly;
    rs.hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::AREA_3X3;
    rs.checkerboardMode = nrd::CheckerboardMode::OFF;
}

#ifdef RAYSEED_HAS_NRD_INTEGRATION
bool NrdPasses::initVK(const NrdVkDeviceHandles& vk, uint32_t width, uint32_t height) {
    destroy();
    if (!vk.vkDevice || !vk.vkPhysicalDevice || !vk.vkInstance) {
        std::cerr << "[RaySeed NRD] Missing native Vulkan handles for RecreateVK\n";
        return false;
    }

    const nrd::DenoiserDesc denoisers[3] = {
        { kNrdIdSigmaShadow,    nrd::Denoiser::SIGMA_SHADOW },
        { kNrdIdReblurAo,       nrd::Denoiser::REBLUR_DIFFUSE_OCCLUSION },
        { kNrdIdReblurSpecular, nrd::Denoiser::REBLUR_SPECULAR },
    };

    nrd::InstanceCreationDesc icd{};
    icd.denoisers = denoisers;
    icd.denoisersNum = 3;

    nrd::IntegrationCreationDesc intDesc{};
    std::snprintf(intDesc.name, sizeof(intDesc.name), "RaySeed_NRD");
    intDesc.residencyPriority = 0.0f;
    intDesc.resourceWidth = static_cast<uint16_t>(width);
    intDesc.resourceHeight = static_cast<uint16_t>(height);
    intDesc.queuedFrameNum = 3;
    intDesc.enableWholeLifetimeDescriptorCaching = false;
    intDesc.autoWaitForIdle = true;
    intDesc.demoteFloat32to16 = true;

    nri::QueueFamilyVKDesc qf{};
    qf.queueNum = 1;
    qf.queueType = nri::QueueType::GRAPHICS;
    qf.familyIndex = vk.graphicsQueueFamilyIndex;

    nri::DeviceCreationVKDesc vkDesc{};
    vkDesc.vkInstance = vk.vkInstance;
    vkDesc.vkDevice = vk.vkDevice;
    vkDesc.vkPhysicalDevice = vk.vkPhysicalDevice;
    vkDesc.queueFamilies = &qf;
    vkDesc.queueFamilyNum = 1;

    if (m_integration.RecreateVK(intDesc, icd, vkDesc) != nrd::Result::SUCCESS) {
        std::cerr << "[RaySeed NRD] Integration::RecreateVK failed\n";
        return false;
    }

    m_initialized = true;
    std::cout << "[RaySeed NRD] Official NRDIntegration (VK) ready ("
              << width << "x" << height
              << ": SIGMA_SHADOW + REBLUR_DIFFUSE_OCCLUSION + REBLUR_SPECULAR)\n";
    return true;
}

void NrdPasses::denoiseVK(VkCommandBuffer vkCmd, const NrdFrameSettings& fs, nrd::ResourceSnapshot& snapshot) {
    if (!m_initialized || vkCmd == VK_NULL_HANDLE) return;

    m_integration.NewFrame();

    nrd::CommonSettings cs{};
    nrd::SigmaSettings sigma{};
    nrd::ReblurSettings ao{};
    nrd::ReblurSettings spec{};

    fillDefaultCommonSettings(cs, fs);
    fillDefaultSigmaSettings(sigma, fs);
    fillDefaultAoSettings(ao, fs);
    fillDefaultSpecularSettings(spec, fs);

    m_integration.SetCommonSettings(cs);
    m_integration.SetDenoiserSettings(kNrdIdSigmaShadow, &sigma);
    m_integration.SetDenoiserSettings(kNrdIdReblurAo, &ao);
    m_integration.SetDenoiserSettings(kNrdIdReblurSpecular, &spec);

    nri::CommandBufferVKDesc cmdDesc{};
    cmdDesc.vkCommandBuffer = vkCmd;
    cmdDesc.queueType = nri::QueueType::GRAPHICS;

    snapshot.restoreInitialState = true;
    const nrd::Identifier ids[3] = { kNrdIdSigmaShadow, kNrdIdReblurAo, kNrdIdReblurSpecular };
    m_integration.DenoiseVK(ids, 3, cmdDesc, snapshot);
}

void NrdPasses::destroy() {
    if (m_initialized) {
        m_integration.Destroy();
        m_initialized = false;
    }
}
#endif

} // namespace rayseed::donut_core
