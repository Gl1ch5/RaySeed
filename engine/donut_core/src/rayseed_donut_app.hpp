#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include <vulkan/vulkan.h>

#include <donut/app/ApplicationBase.h>
#include <donut/app/Camera.h>
#include <donut/engine/CommonRenderPasses.h>
#include <donut/engine/Scene.h>
#include <donut/render/GBufferFillPass.h>
#include <donut/render/SkyPass.h>
#include <donut/render/BloomPass.h>

#include "rtxgi_ddgi_pass.hpp"
#include "nrd_passes.hpp"

namespace rayseed::donut_core {

struct LaunchOptions {
    std::string scenePath = "project/noclip_starter/scene.json";
    std::string gltfPath;
    std::filesystem::path exeDir;
    uint32_t    width     = 1280;
    uint32_t    height    = 720;
    uint32_t    port      = 7777;
    uint32_t    maxFrames = 0;      // 0 = unlimited
    bool        headless  = false;
    bool        paused    = false;
    bool        enableStreamline = true;
};

// RaySeed rendering application built on official NVIDIA Donut + NVRHI + RTXGI-DDGI + NRD + Streamline.
// Zero Path Tracing, zero custom SVGF, zero custom DDGI math.
class RaySeedDonutApp : public donut::app::IRenderPass {
public:
    explicit RaySeedDonutApp(donut::app::DeviceManager* deviceManager, const LaunchOptions& opts);
    ~RaySeedDonutApp() override;

    bool init();

    // donut::app::IRenderPass interface
    void Render(nvrhi::IFramebuffer* framebuffer) override;
    void Animate(float fElapsedTimeSeconds) override;
    void BackBufferResizing() override;
    void BackBufferResized(uint32_t width, uint32_t height, uint32_t sampleCount) override;
    bool KeyboardUpdate(int key, int scancode, int action, int mods) override;
    bool MousePosUpdate(double xpos, double ypos) override;
    bool MouseButtonUpdate(int button, int action, int mods) override;

private:
    bool initNativeVulkanSubsystems();
    void destroyNativeVulkanSubsystems();
    std::filesystem::path resolveSpirvDir() const;

    LaunchOptions m_opts{};
    uint32_t      m_frameIndex = 0;
    float         m_time = 0.0f;
    bool          m_resetHistory = true;

    // Native Vulkan handles extracted from NVRHI for official RTXGI-DDGI & NRDIntegration
    VkInstance       m_vkInstance = VK_NULL_HANDLE;
    VkPhysicalDevice m_vkPhysicalDevice = VK_NULL_HANDLE;
    VkDevice         m_vkDevice = VK_NULL_HANDLE;
    VkQueue          m_vkGraphicsQueue = VK_NULL_HANDLE;
    VkDescriptorPool m_ddgiDescriptorPool = VK_NULL_HANDLE;
    VkCommandPool    m_initCmdPool = VK_NULL_HANDLE;

    donut::app::FirstPersonCamera m_camera;
    std::shared_ptr<donut::vfs::RootFileSystem> m_fs;
    std::shared_ptr<donut::engine::CommonRenderPasses> m_commonPasses;
    std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
    std::unique_ptr<donut::engine::Scene> m_scene;
    std::unique_ptr<donut::render::GBufferFillPass> m_gbufferPass;
    std::unique_ptr<donut::render::SkyPass> m_skyPass;
    std::unique_ptr<donut::render::BloomPass> m_bloomPass;
    nvrhi::CommandListHandle m_commandList;

    RtxgiDdgiPass m_ddgi;
    NrdPasses     m_nrd;
};

} // namespace rayseed::donut_core
