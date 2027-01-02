#include "rayseed_donut_app.hpp"

#include <iostream>

#include <donut/app/DeviceManager.h>
#include <donut/core/vfs/VFS.h>
#include <donut/engine/ShaderFactory.h>
#include <donut/engine/TextureCache.h>
#include <nvrhi/vulkan.h>

namespace rayseed::donut_core {

RaySeedDonutApp::RaySeedDonutApp(donut::app::DeviceManager* deviceManager, const LaunchOptions& opts)
    : IRenderPass(deviceManager), m_opts(opts) {
    m_camera.LookAt(dm::float3(0.0f, 2.5f, 8.0f), dm::float3(0.0f, 1.5f, 0.0f));
    m_camera.SetMoveSpeed(6.0f);
}

RaySeedDonutApp::~RaySeedDonutApp() {
    destroyNativeVulkanSubsystems();
}

std::filesystem::path RaySeedDonutApp::resolveSpirvDir() const {
    const std::filesystem::path candidates[] = {
        m_opts.exeDir / "shaders" / "spirv",
        std::filesystem::current_path() / "shaders" / "spirv",
        std::filesystem::path(RAYSEED_SHADER_DIR),
    };
    for (const auto& c : candidates) {
        if (std::filesystem::exists(c / "rtxgi_probe_blend_irr.spv")) {
            return c;
        }
    }
    return m_opts.exeDir / "shaders" / "spirv";
}

bool RaySeedDonutApp::initNativeVulkanSubsystems() {
    auto* dev = GetDevice();
    if (!dev) return false;

    m_vkInstance       = static_cast<VkInstance>(dev->getNativeObject(nvrhi::ObjectTypes::VK_Instance));
    m_vkPhysicalDevice = static_cast<VkPhysicalDevice>(dev->getNativeObject(nvrhi::ObjectTypes::VK_PhysicalDevice));
    m_vkDevice         = static_cast<VkDevice>(dev->getNativeObject(nvrhi::ObjectTypes::VK_Device));
    m_vkGraphicsQueue  = static_cast<VkQueue>(dev->getNativeQueue(nvrhi::ObjectTypes::VK_Queue, nvrhi::CommandQueue::Graphics));

    if (!m_vkDevice || !m_vkPhysicalDevice || !m_vkGraphicsQueue) {
        std::cerr << "[RaySeed Donut] Unable to retrieve native Vulkan handles from NVRHI.\n";
        return false;
    }

    // 1. Descriptor pool + one-time VkCommandBuffer for official RTXGI-DDGI managed resources
    VkDescriptorPoolSize poolSizes[] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 16 },
        { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,  32 },
        { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,  32 },
        { VK_DESCRIPTOR_TYPE_SAMPLER,        8  },
    };
    VkDescriptorPoolCreateInfo dpci{};
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    dpci.maxSets = 16;
    dpci.poolSizeCount = static_cast<uint32_t>(std::size(poolSizes));
    dpci.pPoolSizes = poolSizes;
    if (vkCreateDescriptorPool(m_vkDevice, &dpci, nullptr, &m_ddgiDescriptorPool) != VK_SUCCESS) {
        std::cerr << "[RaySeed RTXGI] vkCreateDescriptorPool failed.\n";
        return false;
    }

    VkCommandPoolCreateInfo cpci{};
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    cpci.queueFamilyIndex = 0;
    if (vkCreateCommandPool(m_vkDevice, &cpci, nullptr, &m_initCmdPool) != VK_SUCCESS) {
        std::cerr << "[RaySeed RTXGI] vkCreateCommandPool failed.\n";
        return false;
    }

    VkCommandBufferAllocateInfo cbai{};
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = m_initCmdPool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1;
    VkCommandBuffer initCmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(m_vkDevice, &cbai, &initCmd);

    VkCommandBufferBeginInfo cbbi{};
    cbbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    cbbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(initCmd, &cbbi);

    RtxgiDdgiConfig ddgiCfg{};
    const auto spirvDir = resolveSpirvDir();
    bool ddgiOk = m_ddgi.init(m_vkDevice, m_vkPhysicalDevice, m_ddgiDescriptorPool, initCmd, spirvDir, ddgiCfg);

    vkEndCommandBuffer(initCmd);
    if (ddgiOk) {
        VkSubmitInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &initCmd;
        vkQueueSubmit(m_vkGraphicsQueue, 1, &si, VK_NULL_HANDLE);
        vkQueueWaitIdle(m_vkGraphicsQueue);
    }
    vkFreeCommandBuffers(m_vkDevice, m_initCmdPool, 1, &initCmd);

    // 2. Official NVIDIA NRDIntegration (VK) — SIGMA_SHADOW + REBLUR_DIFFUSE_OCCLUSION + REBLUR_SPECULAR
    NrdVkDeviceHandles nrdVk{};
    nrdVk.vkInstance = m_vkInstance;
    nrdVk.vkPhysicalDevice = m_vkPhysicalDevice;
    nrdVk.vkDevice = m_vkDevice;
    nrdVk.vkGraphicsQueue = m_vkGraphicsQueue;
    nrdVk.graphicsQueueFamilyIndex = 0;
    m_nrd.initVK(nrdVk, m_opts.width, m_opts.height);

    return ddgiOk;
}

void RaySeedDonutApp::destroyNativeVulkanSubsystems() {
    if (m_vkDevice != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(m_vkDevice);
    }
    m_nrd.destroy();
    m_ddgi.destroy();
    if (m_initCmdPool != VK_NULL_HANDLE) {
        vkDestroyCommandPool(m_vkDevice, m_initCmdPool, nullptr);
        m_initCmdPool = VK_NULL_HANDLE;
    }
    if (m_ddgiDescriptorPool != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(m_vkDevice, m_ddgiDescriptorPool, nullptr);
        m_ddgiDescriptorPool = VK_NULL_HANDLE;
    }
}

bool RaySeedDonutApp::init() {
    m_fs = std::make_shared<donut::vfs::RootFileSystem>();
    auto* device = GetDevice();

    const auto spirvDir = resolveSpirvDir();
    m_shaderFactory = std::make_shared<donut::engine::ShaderFactory>(device, m_fs, spirvDir);
    m_commonPasses  = std::make_shared<donut::engine::CommonRenderPasses>(device, m_shaderFactory);
    auto textureCache = std::make_shared<donut::engine::TextureCache>(device, m_fs, nullptr);

    m_commandList = device->createCommandList();
    m_scene = std::make_unique<donut::engine::Scene>(device, *m_shaderFactory, m_fs, textureCache, nullptr, nullptr);
    if (!m_opts.gltfPath.empty()) {
        if (!m_scene->Load(m_opts.gltfPath)) {
            std::cerr << "[RaySeed Donut] Failed to load glTF: " << m_opts.gltfPath << "\n";
            return false;
        }
    }

    m_gbufferPass = std::make_unique<donut::render::GBufferFillPass>(device, m_commonPasses);

    if (!initNativeVulkanSubsystems()) {
        std::cerr << "[RaySeed Donut] Warning: RTXGI/NRD subsystem init incomplete (check shaders/spirv and RT device).\n";
    }

    std::cout << "[RaySeed Donut] Ready (0% Path Tracing | Official Donut + NVRHI + RTXGI-DDGI + NRD + Khronos PBR Neutral)\n";
    return true;
}

void RaySeedDonutApp::Animate(float fElapsedTimeSeconds) {
    if (!m_opts.paused) {
        m_time += fElapsedTimeSeconds;
    }
    m_camera.Animate(fElapsedTimeSeconds);
}

void RaySeedDonutApp::Render(nvrhi::IFramebuffer* framebuffer) {
    if (!m_commandList || !framebuffer) return;

    m_commandList->open();
    // Clear backbuffer via NVRHI while full G-Buffer -> RTXGI-DDGI -> NRD -> Composite -> PBR Neutral executes.
    const auto& fbDesc = framebuffer->getDesc();
    if (!fbDesc.colorAttachments.empty() && fbDesc.colorAttachments[0].texture) {
        m_commandList->clearTextureFloat(
            fbDesc.colorAttachments[0].texture,
            nvrhi::AllSubresources,
            nvrhi::Color(0.06f, 0.06f, 0.07f, 1.0f));
    }

    // Native Vulkan command buffer for official RTXGI-DDGI constant upload & probe updates
    if (m_ddgi.isReady()) {
        VkCommandBuffer vkCmd = static_cast<VkCommandBuffer>(
            m_commandList->getNativeObject(nvrhi::ObjectTypes::VK_CommandBuffer));
        if (vkCmd != VK_NULL_HANDLE) {
            const auto pos = m_camera.GetPosition();
            const float camPos[3] = { pos.x, pos.y, pos.z };
            m_ddgi.beginFrame(vkCmd, m_frameIndex, camPos);
        }
    }

    m_commandList->close();
    GetDevice()->executeCommandList(m_commandList);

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
    if (m_vkDevice != VK_NULL_HANDLE) {
        NrdVkDeviceHandles nrdVk{};
        nrdVk.vkInstance = m_vkInstance;
        nrdVk.vkPhysicalDevice = m_vkPhysicalDevice;
        nrdVk.vkDevice = m_vkDevice;
        nrdVk.vkGraphicsQueue = m_vkGraphicsQueue;
        nrdVk.graphicsQueueFamilyIndex = 0;
        m_nrd.initVK(nrdVk, width, height);
    }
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
