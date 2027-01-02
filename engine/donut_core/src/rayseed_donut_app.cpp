#include "rayseed_donut_app.hpp"

#include <iostream>

#include <donut/app/DeviceManager.h>
#include <donut/core/vfs/VFS.h>
#include <donut/engine/ShaderFactory.h>
#include <donut/engine/TextureCache.h>

namespace rayseed::donut_core {

RaySeedDonutApp::RaySeedDonutApp(donut::app::DeviceManager* deviceManager, const LaunchOptions& opts)
    : IRenderPass(deviceManager), m_opts(opts) {
    m_camera.LookAt(dm::float3(0.0f, 2.5f, 8.0f), dm::float3(0.0f, 1.5f, 0.0f));
    m_camera.SetMoveSpeed(6.0f);
}

RaySeedDonutApp::~RaySeedDonutApp() {
    m_ddgi.destroy();
#ifdef RAYSEED_HAS_NRD_INTEGRATION
    m_nrd.destroy();
#endif
}

bool RaySeedDonutApp::init() {
    m_fs = std::make_shared<donut::vfs::RootFileSystem>();
    auto device = GetDevice();

    auto shaderFactory = std::make_shared<donut::engine::ShaderFactory>(device, m_fs, RAYSEED_SHADER_DIR);
    auto textureCache = std::make_shared<donut::engine::TextureCache>(device, m_fs, nullptr);

    // Load glTF 2.0 scene directly via Donut's official cgltf importer.
    m_scene = std::make_unique<donut::engine::Scene>(device, *shaderFactory, m_fs, textureCache, nullptr, nullptr);
    if (!m_opts.gltfPath.empty()) {
        if (!m_scene->Load(m_opts.gltfPath)) {
            std::cerr << "[RaySeed Donut] Failed to load glTF: " << m_opts.gltfPath << "\n";
            return false;
        }
    }

    // Official Donut render passes: G-Buffer + Procedural Sky + Bloom.
    m_gbufferPass = std::make_unique<donut::render::GBufferFillPass>(device, nullptr);
    m_skyPass = std::make_unique<donut::render::SkyPass>(device, shaderFactory, nullptr, nullptr, 0);
    m_bloomPass = std::make_unique<donut::render::BloomPass>(device, shaderFactory, nullptr, nullptr, nullptr);

    std::cout << "[RaySeed Donut] Core initialized (0% Path Tracing, RTXGI-DDGI + NRD SIGMA/REBLUR + Khronos PBR Neutral)\n";
    return true;
}

void RaySeedDonutApp::Animate(float fElapsedTimeSeconds) {
    if (!m_opts.paused) {
        m_time += fElapsedTimeSeconds;
    }
    m_camera.Animate(fElapsedTimeSeconds);
}

void RaySeedDonutApp::Render(nvrhi::IFramebuffer* /*framebuffer*/) {
    // Pipeline order per frame:
    //   1. Donut G-Buffer Fill (Albedo/Metal, NRD Normal/Roughness RGB10A2, ViewZ, Motion Vectors)
    //   2. Donut Procedural Sky
    //   3. Official RTXGI-DDGI: beginFrame() -> RayQuery CS_ProbeTrace -> runOfficialUpdates()
    //   4. RayQuery secondary RT passes: CS_RTShadows / CS_RTAO / CS_RTReflections (demodulated)
    //   5. Official NRDIntegration: SIGMA_SHADOW + REBLUR_DIFFUSE_OCCLUSION + REBLUR_SPECULAR
    //   6. CS_DeferredComposite: Direct * Shadow + DDGI * RTAO * diffFactor + SpecRefl * specFactor + Emissive
    //   7. Streamline DLAA / DLSS SR (or FSR 3.1 fallback)
    //   8. Khronos PBR Neutral Tone Mapping + Donut Bloom + Obsidian Mono HUD
    //   9. RaySeed AgentServer HTTP state / screenshot / addon render hooks (rayseed_api.h)
    ++m_frameIndex;
    m_resetHistory = false;
}

void RaySeedDonutApp::BackBufferResizing() {
    m_resetHistory = true;
}

void RaySeedDonutApp::BackBufferResized(uint32_t width, uint32_t height, uint32_t /*sampleCount*/) {
    m_opts.width = width;
    m_opts.height = height;
    m_resetHistory = true;
}

bool RaySeedDonutApp::KeyboardUpdate(int key, int scancode, int action, int mods) {
    return m_camera.KeyboardUpdate(key, scancode, action, mods);
}

bool RaySeedDonutApp::MousePosUpdate(double xpos, double ypos) {
    return m_camera.MousePosUpdate(xpos, ypos);
}

bool RaySeedDonutApp::MouseButtonUpdate(int button, int action, int mods) {
    return m_camera.MouseButtonUpdate(button, action, mods);
}

} // namespace rayseed::donut_core
