#include <filesystem>
#include <iostream>
#include <string>

#include <donut/app/DeviceManager.h>

#include "rayseed_donut_app.hpp"

int main(int argc, char** argv) {
    rayseed::donut_core::LaunchOptions opts{};
    if (argc > 0 && argv[0]) {
        opts.exeDir = std::filesystem::weakly_canonical(std::filesystem::path(argv[0])).parent_path();
    } else {
        opts.exeDir = std::filesystem::current_path();
    }

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--gltf" && i + 1 < argc) opts.gltfPath = argv[++i];
        else if (arg == "--scene" && i + 1 < argc) opts.scenePath = argv[++i];
        else if (arg == "--width" && i + 1 < argc) opts.width = static_cast<uint32_t>(std::stoul(argv[++i]));
        else if (arg == "--height" && i + 1 < argc) opts.height = static_cast<uint32_t>(std::stoul(argv[++i]));
        else if (arg == "--port" && i + 1 < argc) opts.port = static_cast<uint32_t>(std::stoul(argv[++i]));
        else if (arg == "--frames" && i + 1 < argc) opts.maxFrames = static_cast<uint32_t>(std::stoul(argv[++i]));
        else if (arg == "--headless") opts.headless = true;
        else if (arg == "--paused") opts.paused = true;
        else if (arg == "--no-streamline") opts.enableStreamline = false;
    }

    donut::app::DeviceCreationParameters params{};
    params.backBufferWidth = opts.width;
    params.backBufferHeight = opts.height;
    params.headlessDevice = opts.headless;
    params.swapChainFormat = nvrhi::Format::BGRA8_UNORM;
    params.enableRayTracingExtensions = true;
    params.enableComputeQueue = true;

    std::unique_ptr<donut::app::DeviceManager> dm(
        donut::app::DeviceManager::Create(nvrhi::GraphicsAPI::VULKAN));
    if (!dm || !dm->CreateWindowDeviceAndSwapChain(params, "RaySeed — RTXGI-DDGI + NRD (Donut/NVRHI)")) {
        std::cerr << "[RaySeed Donut] Failed to initialize Vulkan DeviceManager.\n";
        return 1;
    }

    rayseed::donut_core::RaySeedDonutApp app(dm.get(), opts);
    if (!app.init()) {
        return 1;
    }

    dm->AddRenderPassToBack(&app);
    dm->RunMessageLoop();
    dm->RemoveRenderPass(&app);
    dm->Shutdown();
    return 0;
}
