#pragma once
// RaySeed — Native Vulkan Integration for NVIDIA Real-Time Denoisers (NRD: REBLUR / RELAX)
// Optional SDK: enabled via -DRAYSEED_ENABLE_NRD (Windows + Linux).
// When RAYSEED_ENABLE_NRD is not defined, compiles as a zero-overhead stub and the engine
// cleanly falls back to built-in SVGF without build errors.

#include "math_types.hpp"
#include "vk_loader.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

#ifdef RAYSEED_ENABLE_NRD
  #include "NRD.h"
  #include "NRDDescs.h"
#endif

namespace aether {

struct NrdSettings {
    bool useRelax = false;             // false = REBLUR, true = RELAX
    bool enableAntiFirefly = true;     // strongly recommended for 1-SPP stochastic PT
    float prepassBlurRadius = 30.0f;   // 20..50 px for stochastic single-lobe BRDF
};

struct NrdVkImageDesc {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t width = 0;
    uint32_t height = 0;
};

struct NrdFrameInputs {
    NrdVkImageDesc viewZ;          // IN_VIEWZ (R32F linear planar depth)
    NrdVkImageDesc normalRough;    // IN_NORMAL_ROUGHNESS (RGBA16F)
    NrdVkImageDesc motionVec;      // IN_MV (RG16F)
    NrdVkImageDesc diffRadiance;   // IN_DIFF_RADIANCE_HITDIST (RGBA16F: demodulated diff + hitT)
    NrdVkImageDesc specRadiance;   // IN_SPEC_RADIANCE_HITDIST (RGBA16F: demodulated spec + hitT)
    NrdVkImageDesc outDiff;        // OUT_DIFF_RADIANCE_HITDIST (RGBA16F)
    NrdVkImageDesc outSpec;        // OUT_SPEC_RADIANCE_HITDIST (RGBA16F)

    Mat4 worldToView{};
    Mat4 worldToViewPrev{};
    Mat4 viewToClip{};
    Mat4 viewToClipPrev{};
    float jitterX = 0.0f;
    float jitterY = 0.0f;
    float jitterPrevX = 0.0f;
    float jitterPrevY = 0.0f;
    uint32_t frameIndex = 0;
    bool resetHistory = true;
};

class NrdBridge {
public:
    NrdSettings settings{};
    bool initialized = false;
    uint32_t width = 0;
    uint32_t height = 0;

    static bool isCompiled() {
#ifdef RAYSEED_ENABLE_NRD
        return true;
#else
        return false;
#endif
    }

    bool isAvailable() const {
#ifdef RAYSEED_ENABLE_NRD
        return initialized && instance != nullptr;
#else
        return false;
#endif
    }

#ifdef RAYSEED_ENABLE_NRD
    static constexpr nrd::Identifier kIdReblur = 0;
    static constexpr nrd::Identifier kIdRelax  = 1;

    VkApi* vk = nullptr;
    VkPhysicalDevice physDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkPipelineCache pipeCache = VK_NULL_HANDLE;
    nrd::Instance* instance = nullptr;

    struct PoolTex {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
        uint32_t w = 0, h = 0;
    };

    struct PipelineEntry {
        VkDescriptorSetLayout descLayoutCb = VK_NULL_HANDLE;
        VkDescriptorSetLayout descLayoutRes = VK_NULL_HANDLE;
        VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        bool separateSets = false;
        uint32_t cbSpace = 0;
        uint32_t resSpace = 0;
    };

    std::vector<PoolTex> permanentPool;
    std::vector<PoolTex> transientPool;
    std::vector<PipelineEntry> pipelines;
    std::vector<VkSampler> samplers;

    VkDescriptorPool descPool = VK_NULL_HANDLE;
    VkBuffer constBuf = VK_NULL_HANDLE;
    VkDeviceMemory constMem = VK_NULL_HANDLE;
    void* constMapped = nullptr;
    VkDeviceSize constStride = 256;
    uint32_t constMaxDispatches = 128;

    static VkFormat toVkFormat(nrd::Format fmt) {
        switch (fmt) {
            case nrd::Format::R8_UNORM:              return VK_FORMAT_R8_UNORM;
            case nrd::Format::R8_SNORM:              return VK_FORMAT_R8_SNORM;
            case nrd::Format::R8_UINT:               return VK_FORMAT_R8_UINT;
            case nrd::Format::R8_SINT:               return VK_FORMAT_R8_SINT;
            case nrd::Format::RG8_UNORM:             return VK_FORMAT_R8G8_UNORM;
            case nrd::Format::RG8_SNORM:             return VK_FORMAT_R8G8_SNORM;
            case nrd::Format::RG8_UINT:              return VK_FORMAT_R8G8_UINT;
            case nrd::Format::RG8_SINT:              return VK_FORMAT_R8G8_SINT;
            case nrd::Format::RGBA8_UNORM:           return VK_FORMAT_R8G8B8A8_UNORM;
            case nrd::Format::RGBA8_SNORM:           return VK_FORMAT_R8G8B8A8_SNORM;
            case nrd::Format::RGBA8_UINT:            return VK_FORMAT_R8G8B8A8_UINT;
            case nrd::Format::RGBA8_SINT:            return VK_FORMAT_R8G8B8A8_SINT;
            case nrd::Format::R16_UNORM:             return VK_FORMAT_R16_UNORM;
            case nrd::Format::R16_SNORM:             return VK_FORMAT_R16_SNORM;
            case nrd::Format::R16_UINT:              return VK_FORMAT_R16_UINT;
            case nrd::Format::R16_SINT:              return VK_FORMAT_R16_SINT;
            case nrd::Format::R16_SFLOAT:            return VK_FORMAT_R16_SFLOAT;
            case nrd::Format::RG16_UNORM:            return VK_FORMAT_R16G16_UNORM;
            case nrd::Format::RG16_SNORM:            return VK_FORMAT_R16G16_SNORM;
            case nrd::Format::RG16_UINT:             return VK_FORMAT_R16G16_UINT;
            case nrd::Format::RG16_SINT:             return VK_FORMAT_R16G16_SINT;
            case nrd::Format::RG16_SFLOAT:           return VK_FORMAT_R16G16_SFLOAT;
            case nrd::Format::RGBA16_UNORM:          return VK_FORMAT_R16G16B16A16_UNORM;
            case nrd::Format::RGBA16_SNORM:          return VK_FORMAT_R16G16B16A16_SNORM;
            case nrd::Format::RGBA16_UINT:           return VK_FORMAT_R16G16B16A16_UINT;
            case nrd::Format::RGBA16_SINT:           return VK_FORMAT_R16G16B16A16_SINT;
            case nrd::Format::RGBA16_SFLOAT:         return VK_FORMAT_R16G16B16A16_SFLOAT;
            case nrd::Format::R32_UINT:              return VK_FORMAT_R32_UINT;
            case nrd::Format::R32_SINT:              return VK_FORMAT_R32_SINT;
            case nrd::Format::R32_SFLOAT:            return VK_FORMAT_R32_SFLOAT;
            case nrd::Format::RG32_UINT:             return VK_FORMAT_R32G32_UINT;
            case nrd::Format::RG32_SINT:             return VK_FORMAT_R32G32_SINT;
            case nrd::Format::RG32_SFLOAT:           return VK_FORMAT_R32G32_SFLOAT;
            case nrd::Format::RGBA32_UINT:           return VK_FORMAT_R32G32B32A32_UINT;
            case nrd::Format::RGBA32_SINT:           return VK_FORMAT_R32G32B32A32_SINT;
            case nrd::Format::RGBA32_SFLOAT:         return VK_FORMAT_R32G32B32A32_SFLOAT;
            case nrd::Format::R10_G10_B10_A2_UNORM:  return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
            case nrd::Format::R11_G11_B10_UFLOAT:    return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
            default:                                 return VK_FORMAT_R16G16B16A16_SFLOAT;
        }
    }

    uint32_t findMemType(uint32_t typeBits, VkMemoryPropertyFlags props) const {
        VkPhysicalDeviceMemoryProperties mp{};
        vk->vkGetPhysicalDeviceMemoryProperties(physDevice, &mp);
        for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
            if ((typeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props) {
                return i;
            }
        }
        return 0;
    }

    bool createPoolTex(PoolTex& tex, uint32_t w, uint32_t h, VkFormat fmt) {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = fmt;
        ci.extent = {std::max(1u, w), std::max(1u, h), 1};
        ci.mipLevels = 1;
        ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vk->vkCreateImage(device, &ci, nullptr, &tex.image) != VK_SUCCESS) return false;

        VkMemoryRequirements mr{};
        vk->vkGetImageMemoryRequirements(device, tex.image, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size;
        ai.memoryTypeIndex = findMemType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (vk->vkAllocateMemory(device, &ai, nullptr, &tex.memory) != VK_SUCCESS) return false;
        vk->vkBindImageMemory(device, tex.image, tex.memory, 0);

        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = tex.image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = fmt;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vk->vkCreateImageView(device, &vi, nullptr, &tex.view) != VK_SUCCESS) return false;

        tex.format = fmt;
        tex.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        tex.w = ci.extent.width;
        tex.h = ci.extent.height;
        return true;
    }

    void destroyPoolTex(PoolTex& tex) {
        if (!vk || !device) return;
        if (tex.view)   { vk->vkDestroyImageView(device, tex.view, nullptr); tex.view = VK_NULL_HANDLE; }
        if (tex.image)  { vk->vkDestroyImage(device, tex.image, nullptr); tex.image = VK_NULL_HANDLE; }
        if (tex.memory) { vk->vkFreeMemory(device, tex.memory, nullptr); tex.memory = VK_NULL_HANDLE; }
        tex.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    }

    bool init(VkApi* vkApi, VkPhysicalDevice phys, VkDevice dev, uint32_t w, uint32_t h,
              VkPipelineCache cache = VK_NULL_HANDLE) {
        shutdown();
        vk = vkApi;
        physDevice = phys;
        device = dev;
        pipeCache = cache;
        width = std::max(1u, w);
        height = std::max(1u, h);

        const nrd::LibraryDesc& libDesc = *nrd::GetLibraryDesc();
        std::cout << "[RaySeed NRD] NVIDIA NRD v" << int(libDesc.versionMajor) << "."
                  << int(libDesc.versionMinor) << "." << int(libDesc.versionBuild) << "\n";

        nrd::DenoiserDesc denoisers[2] = {
            { kIdReblur, nrd::Denoiser::REBLUR_DIFFUSE_SPECULAR },
            { kIdRelax,  nrd::Denoiser::RELAX_DIFFUSE_SPECULAR  }
        };
        nrd::InstanceCreationDesc icd{};
        icd.denoisers = denoisers;
        icd.denoisersNum = 2;
        if (nrd::CreateInstance(icd, instance) != nrd::Result::SUCCESS || !instance) {
            std::cerr << "[RaySeed NRD] nrd::CreateInstance failed — falling back to SVGF.\n";
            return false;
        }

        const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance);

        // 1. Samplers
        samplers.resize(desc.samplersNum, VK_NULL_HANDLE);
        for (uint32_t i = 0; i < desc.samplersNum; ++i) {
            VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            bool isLinear = (desc.samplers[i] == nrd::Sampler::LINEAR_CLAMP);
            sci.magFilter = isLinear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
            sci.minFilter = isLinear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
            sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
            sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            vk->vkCreateSampler(device, &sci, nullptr, &samplers[i]);
        }

        // 2. Permanent & transient texture pools
        permanentPool.resize(desc.permanentPoolSize);
        for (uint32_t i = 0; i < desc.permanentPoolSize; ++i) {
            const auto& td = desc.permanentPool[i];
            uint32_t tw = std::max(1u, width / std::max<uint16_t>(1, td.downsampleFactor));
            uint32_t th = std::max(1u, height / std::max<uint16_t>(1, td.downsampleFactor));
            if (!createPoolTex(permanentPool[i], tw, th, toVkFormat(td.format))) {
                shutdown();
                return false;
            }
        }
        transientPool.resize(desc.transientPoolSize);
        for (uint32_t i = 0; i < desc.transientPoolSize; ++i) {
            const auto& td = desc.transientPool[i];
            uint32_t tw = std::max(1u, width / std::max<uint16_t>(1, td.downsampleFactor));
            uint32_t th = std::max(1u, height / std::max<uint16_t>(1, td.downsampleFactor));
            if (!createPoolTex(transientPool[i], tw, th, toVkFormat(td.format))) {
                shutdown();
                return false;
            }
        }

        // 3. Constant buffer (host-visible ring for per-dispatch constants)
        VkPhysicalDeviceProperties props{};
        vk->vkGetPhysicalDeviceProperties(physDevice, &props);
        VkDeviceSize align = std::max<VkDeviceSize>(256, props.limits.minUniformBufferOffsetAlignment);
        constStride = ((desc.constantBufferMaxDataSize + align - 1) / align) * align;
        VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bci.size = constStride * constMaxDispatches;
        bci.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vk->vkCreateBuffer(device, &bci, nullptr, &constBuf) != VK_SUCCESS) { shutdown(); return false; }
        VkMemoryRequirements mr{};
        vk->vkGetBufferMemoryRequirements(device, constBuf, &mr);
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = findMemType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (vk->vkAllocateMemory(device, &mai, nullptr, &constMem) != VK_SUCCESS) { shutdown(); return false; }
        vk->vkBindBufferMemory(device, constBuf, constMem, 0);
        vk->vkMapMemory(device, constMem, 0, bci.size, 0, &constMapped);

        // 4. Pipelines from embedded SPIR-V shaders (batched into a single vkCreateComputePipelines call with VkPipelineCache)
        pipelines.resize(desc.pipelinesNum);
        std::vector<VkShaderModule> shaderMods(desc.pipelinesNum, VK_NULL_HANDLE);
        std::vector<VkComputePipelineCreateInfo> cpcis(desc.pipelinesNum);
        auto cleanupMods = [&]() {
            for (VkShaderModule m : shaderMods) {
                if (m) vk->vkDestroyShaderModule(device, m, nullptr);
            }
            shaderMods.clear();
        };
        for (uint32_t p = 0; p < desc.pipelinesNum; ++p) {
            const nrd::PipelineDesc& pd = desc.pipelines[p];
            if (!pd.computeShaderSPIRV.bytecode || pd.computeShaderSPIRV.size == 0) {
                std::cerr << "[RaySeed NRD] Pipeline " << p << " missing embedded SPIR-V (build NRD with -DNRD_EMBEDS_SPIRV_SHADERS=ON).\n";
                cleanupMods();
                shutdown();
                return false;
            }

            PipelineEntry& pe = pipelines[p];
            pe.cbSpace = desc.constantBufferAndSamplersSpaceIndex;
            pe.resSpace = desc.resourcesSpaceIndex;
            pe.separateSets = (pe.cbSpace != pe.resSpace);

            std::vector<VkDescriptorSetLayoutBinding> cbBindings;
            std::vector<VkDescriptorSetLayoutBinding> resBindings;
            auto& cbTarget = pe.separateSets ? cbBindings : resBindings;

            if (pd.hasConstantData) {
                VkDescriptorSetLayoutBinding cb{};
                cb.binding = desc.constantBufferRegisterIndex + libDesc.spirvBindingOffsets.constantBufferOffset;
                cb.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                cb.descriptorCount = 1;
                cb.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
                cbTarget.push_back(cb);
            }
            for (uint32_t s = 0; s < desc.samplersNum; ++s) {
                VkDescriptorSetLayoutBinding sb{};
                sb.binding = desc.samplersBaseRegisterIndex + s + libDesc.spirvBindingOffsets.samplerOffset;
                sb.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
                sb.descriptorCount = 1;
                sb.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
                sb.pImmutableSamplers = &samplers[s];
                cbTarget.push_back(sb);
            }
            for (uint32_t r = 0; r < pd.resourceRangesNum; ++r) {
                const nrd::ResourceRangeDesc& rr = pd.resourceRanges[r];
                bool isUav = (rr.descriptorType == nrd::DescriptorType::STORAGE_TEXTURE);
                uint32_t baseOff = isUav ? libDesc.spirvBindingOffsets.storageTextureAndBufferOffset
                                         : libDesc.spirvBindingOffsets.textureOffset;
                for (uint32_t d = 0; d < rr.descriptorsNum; ++d) {
                    VkDescriptorSetLayoutBinding tb{};
                    tb.binding = desc.resourcesBaseRegisterIndex + d + baseOff;
                    tb.descriptorType = isUav ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                    tb.descriptorCount = 1;
                    tb.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
                    resBindings.push_back(tb);
                }
            }

            VkDescriptorSetLayoutCreateInfo dlRes{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            dlRes.bindingCount = uint32_t(resBindings.size());
            dlRes.pBindings = resBindings.data();
            if (vk->vkCreateDescriptorSetLayout(device, &dlRes, nullptr, &pe.descLayoutRes) != VK_SUCCESS) { cleanupMods(); shutdown(); return false; }

            VkDescriptorSetLayout setLayouts[2] = { pe.descLayoutRes, VK_NULL_HANDLE };
            uint32_t setCount = 1;
            if (pe.separateSets) {
                VkDescriptorSetLayoutCreateInfo dlCb{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
                dlCb.bindingCount = uint32_t(cbBindings.size());
                dlCb.pBindings = cbBindings.data();
                if (vk->vkCreateDescriptorSetLayout(device, &dlCb, nullptr, &pe.descLayoutCb) != VK_SUCCESS) { cleanupMods(); shutdown(); return false; }
                setCount = 2;
                setLayouts[pe.cbSpace & 1u] = pe.descLayoutCb;
                setLayouts[pe.resSpace & 1u] = pe.descLayoutRes;
            }

            VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            plci.setLayoutCount = setCount;
            plci.pSetLayouts = setLayouts;
            if (vk->vkCreatePipelineLayout(device, &plci, nullptr, &pe.pipeLayout) != VK_SUCCESS) { cleanupMods(); shutdown(); return false; }

            VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            smci.codeSize = pd.computeShaderSPIRV.size;
            smci.pCode = reinterpret_cast<const uint32_t*>(pd.computeShaderSPIRV.bytecode);
            if (vk->vkCreateShaderModule(device, &smci, nullptr, &shaderMods[p]) != VK_SUCCESS) { cleanupMods(); shutdown(); return false; }

            VkComputePipelineCreateInfo cpci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            cpci.layout = pe.pipeLayout;
            cpci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            cpci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
            cpci.stage.module = shaderMods[p];
            cpci.stage.pName = desc.shaderEntryPoint ? desc.shaderEntryPoint : "main";
            cpcis[p] = cpci;
        }
        if (!cpcis.empty()) {
            std::vector<VkPipeline> createdPipes(cpcis.size(), VK_NULL_HANDLE);
            VkResult pr = vk->vkCreateComputePipelines(device, pipeCache, uint32_t(cpcis.size()), cpcis.data(), nullptr, createdPipes.data());
            cleanupMods();
            if (pr != VK_SUCCESS) { shutdown(); return false; }
            for (uint32_t p = 0; p < desc.pipelinesNum; ++p) {
                pipelines[p].pipeline = createdPipes[p];
            }
        }

        // 5. Resettable per-frame descriptor pool
        VkDescriptorPoolSize poolSizes[4] = {
            { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, constMaxDispatches },
            { VK_DESCRIPTOR_TYPE_SAMPLER,        constMaxDispatches * std::max(1u, desc.samplersNum) },
            { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,  constMaxDispatches * 16 },
            { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,  constMaxDispatches * 8 }
        };
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.maxSets = constMaxDispatches * 2;
        dpci.poolSizeCount = 4;
        dpci.pPoolSizes = poolSizes;
        if (vk->vkCreateDescriptorPool(device, &dpci, nullptr, &descPool) != VK_SUCCESS) { shutdown(); return false; }

        initialized = true;
        std::cout << "[RaySeed NRD] Ready (" << width << "x" << height << ", "
                  << desc.pipelinesNum << " pipelines, "
                  << desc.permanentPoolSize << " perm / " << desc.transientPoolSize << " trans textures).\n";
        return true;
    }

    bool resize(uint32_t w, uint32_t h) {
        if (!vk || !device) return false;
        w = std::max(1u, w);
        h = std::max(1u, h);
        if (w == width && h == height && initialized) return true;
        if (!initialized || !instance) {
            return init(vk, physDevice, device, w, h, pipeCache);
        }
        // Fast resize: recreate ONLY permanent & transient pool textures — keep all compiled NRD pipelines!
        vk->vkDeviceWaitIdle(device);
        width = w;
        height = h;
        const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance);
        for (auto& t : permanentPool) destroyPoolTex(t);
        permanentPool.assign(desc.permanentPoolSize, PoolTex{});
        for (uint32_t i = 0; i < desc.permanentPoolSize; ++i) {
            const auto& td = desc.permanentPool[i];
            uint32_t tw = std::max(1u, width / std::max<uint16_t>(1, td.downsampleFactor));
            uint32_t th = std::max(1u, height / std::max<uint16_t>(1, td.downsampleFactor));
            if (!createPoolTex(permanentPool[i], tw, th, toVkFormat(td.format))) {
                shutdown();
                return false;
            }
        }
        for (auto& t : transientPool) destroyPoolTex(t);
        transientPool.assign(desc.transientPoolSize, PoolTex{});
        for (uint32_t i = 0; i < desc.transientPoolSize; ++i) {
            const auto& td = desc.transientPool[i];
            uint32_t tw = std::max(1u, width / std::max<uint16_t>(1, td.downsampleFactor));
            uint32_t th = std::max(1u, height / std::max<uint16_t>(1, td.downsampleFactor));
            if (!createPoolTex(transientPool[i], tw, th, toVkFormat(td.format))) {
                shutdown();
                return false;
            }
        }
        return true;
    }

    bool evaluate(VkCommandBuffer cmd, const NrdFrameInputs& in) {
        if (!isAvailable() || !cmd) return false;
        if (in.diffRadiance.width != width || in.diffRadiance.height != height) return false;

        nrd::CommonSettings cs{};
        std::memcpy(cs.viewToClipMatrix, in.viewToClip.m, sizeof(cs.viewToClipMatrix));
        std::memcpy(cs.viewToClipMatrixPrev, in.viewToClipPrev.m, sizeof(cs.viewToClipMatrixPrev));
        std::memcpy(cs.worldToViewMatrix, in.worldToView.m, sizeof(cs.worldToViewMatrix));
        std::memcpy(cs.worldToViewMatrixPrev, in.worldToViewPrev.m, sizeof(cs.worldToViewMatrixPrev));
        cs.motionVectorScale[0] = 1.0f;
        cs.motionVectorScale[1] = 1.0f;
        cs.motionVectorScale[2] = 0.0f;
        cs.cameraJitter[0] = in.jitterX;
        cs.cameraJitter[1] = in.jitterY;
        cs.cameraJitterPrev[0] = in.jitterPrevX;
        cs.cameraJitterPrev[1] = in.jitterPrevY;
        cs.resourceSize[0] = uint16_t(width);
        cs.resourceSize[1] = uint16_t(height);
        cs.resourceSizePrev[0] = uint16_t(width);
        cs.resourceSizePrev[1] = uint16_t(height);
        cs.rectSize[0] = uint16_t(width);
        cs.rectSize[1] = uint16_t(height);
        cs.rectSizePrev[0] = uint16_t(width);
        cs.rectSizePrev[1] = uint16_t(height);
        cs.frameIndex = in.frameIndex;
        cs.accumulationMode = in.resetHistory ? nrd::AccumulationMode::CLEAR_AND_RESTART : nrd::AccumulationMode::CONTINUE;
        cs.isMotionVectorInWorldSpace = false;
        cs.enableValidation = false;

        if (nrd::SetCommonSettings(*instance, cs) != nrd::Result::SUCCESS) return false;

        const float prepassRadius = std::clamp(settings.prepassBlurRadius, 0.0f, 60.0f);
        const nrd::Identifier activeId = settings.useRelax ? kIdRelax : kIdReblur;
        if (settings.useRelax) {
            nrd::RelaxSettings rs{};
            rs.enableAntiFirefly = settings.enableAntiFirefly;
            rs.hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::AREA_3X3;
            rs.diffusePrepassBlurRadius = prepassRadius;
            rs.specularPrepassBlurRadius = prepassRadius;
            if (nrd::SetDenoiserSettings(*instance, kIdRelax, &rs) != nrd::Result::SUCCESS) return false;
        } else {
            nrd::ReblurSettings rs{};
            rs.enableAntiFirefly = settings.enableAntiFirefly;
            rs.hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::AREA_3X3;
            rs.diffusePrepassBlurRadius = prepassRadius;
            rs.specularPrepassBlurRadius = prepassRadius;
            if (nrd::SetDenoiserSettings(*instance, kIdReblur, &rs) != nrd::Result::SUCCESS) return false;
        }

        const nrd::DispatchDesc* dispatches = nullptr;
        uint32_t dispatchCount = 0;
        if (nrd::GetComputeDispatches(*instance, &activeId, 1, dispatches, dispatchCount) != nrd::Result::SUCCESS) {
            return false;
        }

        const nrd::LibraryDesc& libDesc = *nrd::GetLibraryDesc();
        const nrd::InstanceDesc& desc = *nrd::GetInstanceDesc(*instance);
        vk->vkResetDescriptorPool(device, descPool, 0);

        auto resolveExternal = [&](nrd::ResourceType rt) -> NrdVkImageDesc {
            switch (rt) {
                case nrd::ResourceType::IN_VIEWZ:                  return in.viewZ;
                case nrd::ResourceType::IN_NORMAL_ROUGHNESS:       return in.normalRough;
                case nrd::ResourceType::IN_MV:                     return in.motionVec;
                case nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST:  return in.diffRadiance;
                case nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST:  return in.specRadiance;
                case nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST: return in.outDiff;
                case nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST: return in.outSpec;
                default:                                           return {};
            }
        };

        for (uint32_t di = 0; di < dispatchCount && di < constMaxDispatches; ++di) {
            const nrd::DispatchDesc& dd = dispatches[di];
            const PipelineEntry& pe = pipelines[dd.pipelineIndex];
            const nrd::PipelineDesc& pd = desc.pipelines[dd.pipelineIndex];

            VkDescriptorSet dsetRes = VK_NULL_HANDLE;
            VkDescriptorSet dsetCb = VK_NULL_HANDLE;
            {
                VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
                dsai.descriptorPool = descPool;
                dsai.descriptorSetCount = 1;
                dsai.pSetLayouts = &pe.descLayoutRes;
                if (vk->vkAllocateDescriptorSets(device, &dsai, &dsetRes) != VK_SUCCESS) return false;
            }
            if (pe.separateSets) {
                VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
                dsai.descriptorPool = descPool;
                dsai.descriptorSetCount = 1;
                dsai.pSetLayouts = &pe.descLayoutCb;
                if (vk->vkAllocateDescriptorSets(device, &dsai, &dsetCb) != VK_SUCCESS) return false;
            } else {
                dsetCb = dsetRes;
            }

            std::vector<VkWriteDescriptorSet> writes;
            std::vector<VkDescriptorImageInfo> imgInfos;
            imgInfos.reserve(dd.resourcesNum);
            VkDescriptorBufferInfo cbInfo{};

            if (pd.hasConstantData && dd.constantBufferData && dd.constantBufferDataSize > 0) {
                VkDeviceSize off = VkDeviceSize(di) * constStride;
                std::memcpy(static_cast<uint8_t*>(constMapped) + off, dd.constantBufferData, dd.constantBufferDataSize);
                cbInfo = { constBuf, off, dd.constantBufferDataSize };
                VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                w.dstSet = dsetCb;
                w.dstBinding = desc.constantBufferRegisterIndex + libDesc.spirvBindingOffsets.constantBufferOffset;
                w.descriptorCount = 1;
                w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                w.pBufferInfo = &cbInfo;
                writes.push_back(w);
            }

            std::vector<VkImageMemoryBarrier> barriers;
            uint32_t resCursor = 0;
            for (uint32_t r = 0; r < pd.resourceRangesNum; ++r) {
                const nrd::ResourceRangeDesc& rr = pd.resourceRanges[r];
                bool isUav = (rr.descriptorType == nrd::DescriptorType::STORAGE_TEXTURE);
                uint32_t baseOff = isUav ? libDesc.spirvBindingOffsets.storageTextureAndBufferOffset
                                         : libDesc.spirvBindingOffsets.textureOffset;
                for (uint32_t d = 0; d < rr.descriptorsNum; ++d) {
                    const nrd::ResourceDesc& rd = dd.resources[resCursor++];
                    VkImageView view = VK_NULL_HANDLE;
                    VkImage img = VK_NULL_HANDLE;
                    VkImageLayout* trackedLayout = nullptr;
                    if (rd.type == nrd::ResourceType::PERMANENT_POOL) {
                        PoolTex& pt = permanentPool[rd.indexInPool];
                        img = pt.image; view = pt.view; trackedLayout = &pt.layout;
                    } else if (rd.type == nrd::ResourceType::TRANSIENT_POOL) {
                        PoolTex& tt = transientPool[rd.indexInPool];
                        img = tt.image; view = tt.view; trackedLayout = &tt.layout;
                    } else {
                        NrdVkImageDesc ext = resolveExternal(rd.type);
                        img = ext.image; view = ext.view;
                    }

                    VkImageLayout targetLayout = isUav ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    if (trackedLayout && *trackedLayout != targetLayout) {
                        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                        b.oldLayout = *trackedLayout;
                        b.newLayout = targetLayout;
                        b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                        b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                        b.image = img;
                        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                        b.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
                        b.dstAccessMask = isUav ? (VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT) : VK_ACCESS_SHADER_READ_BIT;
                        barriers.push_back(b);
                        *trackedLayout = targetLayout;
                    }

                    imgInfos.push_back({ VK_NULL_HANDLE, view, trackedLayout ? targetLayout : VK_IMAGE_LAYOUT_GENERAL });
                    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                    w.dstSet = dsetRes;
                    w.dstBinding = desc.resourcesBaseRegisterIndex + d + baseOff;
                    w.descriptorCount = 1;
                    w.descriptorType = isUav ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                    w.pImageInfo = &imgInfos.back();
                    writes.push_back(w);
                }
            }

            if (!writes.empty()) {
                vk->vkUpdateDescriptorSets(device, uint32_t(writes.size()), writes.data(), 0, nullptr);
            }

            VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            vk->vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                                     1, &mb, 0, nullptr,
                                     uint32_t(barriers.size()), barriers.empty() ? nullptr : barriers.data());

            vk->vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pe.pipeline);
            if (pe.separateSets) {
                VkDescriptorSet bindSets[2] = {};
                bindSets[pe.cbSpace & 1u] = dsetCb;
                bindSets[pe.resSpace & 1u] = dsetRes;
                vk->vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pe.pipeLayout, 0, 2, bindSets, 0, nullptr);
            } else {
                vk->vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pe.pipeLayout, 0, 1, &dsetRes, 0, nullptr);
            }
            vk->vkCmdDispatch(cmd, dd.gridWidth, dd.gridHeight, 1);
        }

        VkMemoryBarrier endMb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        endMb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        endMb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        vk->vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                                 1, &endMb, 0, nullptr, 0, nullptr);
        return true;
    }

    void shutdown() {
        if (vk && device) {
            if (descPool) { vk->vkDestroyDescriptorPool(device, descPool, nullptr); descPool = VK_NULL_HANDLE; }
            for (auto& pe : pipelines) {
                if (pe.pipeline)   vk->vkDestroyPipeline(device, pe.pipeline, nullptr);
                if (pe.pipeLayout) vk->vkDestroyPipelineLayout(device, pe.pipeLayout, nullptr);
                if (pe.descLayoutCb)  vk->vkDestroyDescriptorSetLayout(device, pe.descLayoutCb, nullptr);
                if (pe.descLayoutRes) vk->vkDestroyDescriptorSetLayout(device, pe.descLayoutRes, nullptr);
            }
            pipelines.clear();
            for (auto& t : permanentPool) destroyPoolTex(t);
            permanentPool.clear();
            for (auto& t : transientPool) destroyPoolTex(t);
            transientPool.clear();
            for (auto s : samplers) { if (s) vk->vkDestroySampler(device, s, nullptr); }
            samplers.clear();
            if (constMapped) { vk->vkUnmapMemory(device, constMem); constMapped = nullptr; }
            if (constBuf)    { vk->vkDestroyBuffer(device, constBuf, nullptr); constBuf = VK_NULL_HANDLE; }
            if (constMem)    { vk->vkFreeMemory(device, constMem, nullptr); constMem = VK_NULL_HANDLE; }
        }
        if (instance) {
            nrd::DestroyInstance(*instance);
            instance = nullptr;
        }
        initialized = false;
    }
#else
    bool init(VkApi*, VkPhysicalDevice, VkDevice, uint32_t w, uint32_t h, VkPipelineCache = VK_NULL_HANDLE) {
        width = w; height = h; initialized = false;
        return false;
    }
    bool resize(uint32_t w, uint32_t h) { width = w; height = h; return false; }
    bool evaluate(VkCommandBuffer, const NrdFrameInputs&) { return false; }
    void shutdown() { initialized = false; }
#endif
};

} // namespace aether
