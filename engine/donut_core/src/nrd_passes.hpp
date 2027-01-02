#pragma once

#include <cstdint>

#include <NRD.h>
#include <NRDSettings.h>
#ifdef RAYSEED_HAS_NRD_INTEGRATION
  #include <NRDIntegration.hpp>
#endif

namespace rayseed::donut_core {

// Single NRD instance running all 3 specialized denoisers (ZERO diffuse DDGI denoising!):
//   - SIGMA_SHADOW              (RT Sun Shadows, R16F penumbra -> shadow visibility)
//   - REBLUR_DIFFUSE_OCCLUSION  (RT AO, single-channel hitDist -> occlusion)
//   - REBLUR_SPECULAR           (RT Reflections, demodulated radiance + hitT, virtual motion)
enum : nrd::Identifier {
    kNrdIdSigmaShadow     = 1,
    kNrdIdReblurAo        = 2,
    kNrdIdReblurSpecular  = 3,
};

struct NrdFrameSettings {
    uint32_t width  = 1280;
    uint32_t height = 720;
    uint32_t frameIndex = 0;
    float    deltaTimeMs = 16.666f;
    float    sunDir[3] = { 0.4f, 0.8f, 0.4f };
    float    sunAngularDiameterRad = 0.0093f;
    float    worldToView[16] = {};
    float    worldToViewPrev[16] = {};
    float    viewToClip[16] = {};
    float    viewToClipPrev[16] = {};
    float    jitter[2] = { 0.0f, 0.0f };
    float    jitterPrev[2] = { 0.0f, 0.0f };
    bool     resetHistory = false;
    bool     enableAntiFirefly = true;
    bool     enableSpecularMvMod = true;
};

class NrdPasses {
public:
    NrdPasses() = default;
    ~NrdPasses() = default;

    bool isReady() const { return m_initialized; }

    // Configures official NRD CommonSettings + SIGMA_SHADOW + REBLUR_DIFFUSE_OCCLUSION + REBLUR_SPECULAR
    // tuned for sharp, noise-free, non-blurry hybrid reflections and tight contact shadows.
    static void fillDefaultCommonSettings(nrd::CommonSettings& cs, const NrdFrameSettings& fs);
    static void fillDefaultSigmaSettings(nrd::SigmaSettings& ss, const NrdFrameSettings& fs);
    static void fillDefaultAoSettings(nrd::ReblurSettings& rs, const NrdFrameSettings& fs);
    static void fillDefaultSpecularSettings(nrd::ReblurSettings& rs, const NrdFrameSettings& fs);

#ifdef RAYSEED_HAS_NRD_INTEGRATION
    bool init(nri::Device& nriDevice, const nri::CoreInterface& nriCore, uint32_t width, uint32_t height);
    void denoise(nri::CommandBuffer& cmd, const NrdFrameSettings& fs, const nrd::ResourceSnapshot& snapshot);
    void destroy();
#endif

private:
    bool m_initialized = false;
#ifdef RAYSEED_HAS_NRD_INTEGRATION
    nrd::Integration m_integration{};
#endif
};

} // namespace rayseed::donut_core
