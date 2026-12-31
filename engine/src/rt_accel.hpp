#pragma once
#include "math_types.hpp"
#include "vk_loader.hpp"
#include <cmath>
#include <cstring>
#include <functional>
#include <iostream>
#include <tuple>
#include <vector>

namespace aether {

struct RtGpuBuf {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    VkDeviceSize allocBytes = 0;
    void* mapped = nullptr;
    VkDeviceAddress deviceAddress = 0;
};

struct RtMeshData {
    std::vector<float> positions;   // xyz packed (3 floats per vertex)
    std::vector<uint32_t> indices;  // 3 indices per triangle
    std::vector<Vec4> triNormals;   // 3 Vec4 normals per triangle (indexed by primIdx * 3 + {0,1,2})
};

struct VehicleMeshSlotGpu {
    uint32_t vertOffset = 0;
    uint32_t vertCount = 0;
    uint32_t triOffset = 0;
    uint32_t triCount = 0;
    bool allowUpdate = false;
    bool active = false;
    VkAccelerationStructureKHR blas = VK_NULL_HANDLE;
    RtGpuBuf blasBuf{};
    RtGpuBuf scratchBuf{};
    VkDeviceAddress blasAddr = 0;
    // Dedicated tight packed float3 position buffer for BLAS build/refit
    RtGpuBuf blasVertBuf{};
};

// Hardware Ray Tracing Acceleration Structure Manager (BLAS + TLAS for VK_KHR_ray_query)
// Builds 3 unit-primitive BLASes (Box=12 tris, Sphere=960 tris, Cylinder=128 tris) once at startup,
// supports up to 8 dynamic/static triangle mesh BLASes (vehicle chassis, glass, steering wheel, 4 deformable tires),
// and builds/updates 1 unified TLAS with per-instance 3x4 affine transforms.
class RtAccelManager {
public:
    static constexpr uint32_t BOX_TRI_OFFSET = 0;
    static constexpr uint32_t SPHERE_TRI_OFFSET = 12;
    static constexpr uint32_t CYLINDER_TRI_OFFSET = 972; // 12 + 960
    static constexpr uint32_t VEH_FLAG_BIT = 0x800000u;
    static constexpr int MAX_VEH_SLOTS = 32;

    VkApi* vk = nullptr;
    VkPhysicalDevice physDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    VkCommandPool cmdPool = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memProps{};
    uint64_t rtVramAllocatedBytes = 0;

    // 3 canonical unit BLASes: 0=Box, 1=Sphere, 2=Cylinder
    VkAccelerationStructureKHR blas[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE};
    RtGpuBuf blasBuf[3]{};
    VkDeviceAddress blasAddr[3] = {0, 0, 0};

    // Per-triangle vertex normals for smooth/flat shading in GLSL (binding 35)
    RtGpuBuf normalBuf{};

    // Unified Vehicle Triangle Mesh GPU Buffers (bindings 40..43)
    RtGpuBuf vehVertBuf{};   // vec4(pos.xyz, isTire)
    RtGpuBuf vehNormalBuf{}; // vec4(nrm.xyz, matId)
    RtGpuBuf vehUvBuf{};     // vec4(u, v, radialFrac, partKind)
    RtGpuBuf vehIndexBuf{};  // uint32_t global vertex indices
    VehicleMeshSlotGpu vehSlots[MAX_VEH_SLOTS]{};
    uint32_t totalVehVerts = 0;
    uint32_t totalVehTris = 0;
    bool vehInitialized = false;
    bool vehDirtyMask[MAX_VEH_SLOTS] = {};

    // Top-Level Acceleration Structure (binding 34)
    VkAccelerationStructureKHR tlas = VK_NULL_HANDLE;
    RtGpuBuf tlasBuf{};
    RtGpuBuf tlasInstBuf{};
    RtGpuBuf tlasScratchBuf{};
    uint32_t maxInstances = 272;

    uint32_t findMemType(uint32_t bits, VkMemoryPropertyFlags props) const {
        for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
            if ((bits & (1u << i)) && (memProps.memoryTypes[i].propertyFlags & props) == props) return i;
        }
        return 0;
    }

    bool createRtBuffer(RtGpuBuf& b, VkDeviceSize sz, VkBufferUsageFlags usage,
                        VkMemoryPropertyFlags props, bool needDeviceAddr) {
        b.size = sz;
        VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        ci.size = sz;
        ci.usage = usage | (needDeviceAddr ? VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT : 0);
        ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vk->vkCreateBuffer(device, &ci, nullptr, &b.buffer) != VK_SUCCESS) return false;

        VkMemoryRequirements req{};
        vk->vkGetBufferMemoryRequirements(device, b.buffer, &req);

        VkMemoryAllocateFlagsInfo flagsInfo{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
        flagsInfo.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;

        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = findMemType(req.memoryTypeBits, props);
        if (needDeviceAddr) ai.pNext = &flagsInfo;

        if (vk->vkAllocateMemory(device, &ai, nullptr, &b.memory) != VK_SUCCESS) return false;
        vk->vkBindBufferMemory(device, b.buffer, b.memory, 0);
        b.allocBytes = req.size;
        rtVramAllocatedBytes += uint64_t(req.size);

        if (props & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) {
            vk->vkMapMemory(device, b.memory, 0, sz, 0, &b.mapped);
        }
        if (needDeviceAddr) {
            VkBufferDeviceAddressInfo bdai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
            bdai.buffer = b.buffer;
            b.deviceAddress = vk->vkGetBufferDeviceAddress(device, &bdai);
        }
        return true;
    }

    void destroyRtBuffer(RtGpuBuf& b) {
        if (b.mapped) { vk->vkUnmapMemory(device, b.memory); b.mapped = nullptr; }
        if (b.buffer) { vk->vkDestroyBuffer(device, b.buffer, nullptr); b.buffer = VK_NULL_HANDLE; }
        if (b.memory) {
            vk->vkFreeMemory(device, b.memory, nullptr);
            b.memory = VK_NULL_HANDLE;
            rtVramAllocatedBytes = (rtVramAllocatedBytes >= uint64_t(b.allocBytes)) ? (rtVramAllocatedBytes - uint64_t(b.allocBytes)) : 0;
            b.allocBytes = 0;
        }
        b.deviceAddress = 0;
    }

    static RtMeshData buildUnitBox() {
        RtMeshData m;
        struct Face { Vec3 n; Vec3 v[4]; };
        const Face faces[6] = {
            {{ 1, 0, 0}, {{ 1,-1,-1}, { 1, 1,-1}, { 1, 1, 1}, { 1,-1, 1}}},
            {{-1, 0, 0}, {{-1,-1, 1}, {-1, 1, 1}, {-1, 1,-1}, {-1,-1,-1}}},
            {{ 0, 1, 0}, {{-1, 1,-1}, {-1, 1, 1}, { 1, 1, 1}, { 1, 1,-1}}},
            {{ 0,-1, 0}, {{-1,-1, 1}, {-1,-1,-1}, { 1,-1,-1}, { 1,-1, 1}}},
            {{ 0, 0, 1}, {{-1,-1, 1}, { 1,-1, 1}, { 1, 1, 1}, {-1, 1, 1}}},
            {{ 0, 0,-1}, {{ 1,-1,-1}, {-1,-1,-1}, {-1, 1,-1}, { 1, 1,-1}}}
        };
        for (int f = 0; f < 6; ++f) {
            uint32_t base = uint32_t(m.positions.size() / 3);
            for (int k = 0; k < 4; ++k) {
                m.positions.push_back(faces[f].v[k].x);
                m.positions.push_back(faces[f].v[k].y);
                m.positions.push_back(faces[f].v[k].z);
            }
            const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < 6; ++k) m.indices.push_back(base + idx[k]);
            for (int k = 0; k < 6; ++k) m.triNormals.push_back(Vec4(faces[f].n, 0.0f));
        }
        return m; // 12 triangles
    }

    static RtMeshData buildUnitSphere(int slices = 32, int stacks = 16) {
        RtMeshData m;
        const float PI = 3.14159265359f;
        std::vector<Vec3> verts;
        for (int j = 0; j <= stacks; ++j) {
            float v = float(j) / float(stacks);
            float theta = v * PI;
            float st = std::sin(theta), ct = std::cos(theta);
            for (int i = 0; i <= slices; ++i) {
                float u = float(i) / float(slices);
                float phi = u * 2.0f * PI;
                Vec3 p(st * std::cos(phi), ct, st * std::sin(phi));
                verts.push_back(p);
                m.positions.push_back(p.x);
                m.positions.push_back(p.y);
                m.positions.push_back(p.z);
            }
        }
        int row = slices + 1;
        auto pushTri = [&](uint32_t a, uint32_t b, uint32_t c) {
            m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(c);
            m.triNormals.push_back(Vec4(verts[a], 0.0f));
            m.triNormals.push_back(Vec4(verts[b], 0.0f));
            m.triNormals.push_back(Vec4(verts[c], 0.0f));
        };
        for (int j = 0; j < stacks; ++j) {
            for (int i = 0; i < slices; ++i) {
                uint32_t a = uint32_t(j * row + i);
                uint32_t b = uint32_t((j + 1) * row + i);
                uint32_t c = uint32_t((j + 1) * row + i + 1);
                uint32_t d = uint32_t(j * row + i + 1);
                if (j > 0) pushTri(a, b, d);
                if (j < stacks - 1) pushTri(b, c, d);
            }
        }
        return m; // 32 * (2*16 - 2) = 960 triangles
    }

    static RtMeshData buildUnitCylinder(int segs = 32) {
        RtMeshData m;
        const float PI = 3.14159265359f;
        // Bottom center (0), Top center (1), ring bottom (2..2+segs-1), ring top (2+segs..2+2*segs-1)
        auto addV = [&](const Vec3& p) {
            m.positions.push_back(p.x); m.positions.push_back(p.y); m.positions.push_back(p.z);
        };
        addV(Vec3(0, -1, 0));
        addV(Vec3(0,  1, 0));
        std::vector<Vec3> radial(segs);
        for (int i = 0; i < segs; ++i) {
            float a = (float(i) / float(segs)) * 2.0f * PI;
            radial[i] = Vec3(std::cos(a), 0.0f, std::sin(a));
            addV(Vec3(radial[i].x, -1.0f, radial[i].z));
        }
        for (int i = 0; i < segs; ++i) {
            addV(Vec3(radial[i].x, 1.0f, radial[i].z));
        }
        // Sides (64 triangles)
        for (int i = 0; i < segs; ++i) {
            int ni = (i + 1) % segs;
            uint32_t b0 = 2 + i, b1 = 2 + ni;
            uint32_t t0 = 2 + segs + i, t1 = 2 + segs + ni;
            m.indices.push_back(b0); m.indices.push_back(t0); m.indices.push_back(t1);
            m.triNormals.push_back(Vec4(radial[i], 0)); m.triNormals.push_back(Vec4(radial[i], 0)); m.triNormals.push_back(Vec4(radial[ni], 0));
            m.indices.push_back(b0); m.indices.push_back(t1); m.indices.push_back(b1);
            m.triNormals.push_back(Vec4(radial[i], 0)); m.triNormals.push_back(Vec4(radial[ni], 0)); m.triNormals.push_back(Vec4(radial[ni], 0));
        }
        // Top cap (32 triangles)
        for (int i = 0; i < segs; ++i) {
            int ni = (i + 1) % segs;
            m.indices.push_back(1); m.indices.push_back(2 + segs + ni); m.indices.push_back(2 + segs + i);
            for (int k = 0; k < 3; ++k) m.triNormals.push_back(Vec4(0, 1, 0, 0));
        }
        // Bottom cap (32 triangles)
        for (int i = 0; i < segs; ++i) {
            int ni = (i + 1) % segs;
            m.indices.push_back(0); m.indices.push_back(2 + i); m.indices.push_back(2 + ni);
            for (int k = 0; k < 3; ++k) m.triNormals.push_back(Vec4(0, -1, 0, 0));
        }
        return m; // 128 triangles
    }

    void submitOneShot(const std::function<void(VkCommandBuffer)>& fn) {
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = cmdPool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        vk->vkAllocateCommandBuffers(device, &ai, &cmd);

        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk->vkBeginCommandBuffer(cmd, &bi);
        fn(cmd);
        vk->vkEndCommandBuffer(cmd);

        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        vk->vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        vk->vkQueueWaitIdle(queue);
        if (vk->vkFreeCommandBuffers) {
            vk->vkFreeCommandBuffers(device, cmdPool, 1, &cmd);
        }
    }

    bool buildSingleBlas(int slot, const RtMeshData& mesh) {
        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        RtGpuBuf vBuf{}, iBuf{}, scratchBuf{};
        createRtBuffer(vBuf, mesh.positions.size() * sizeof(float),
                       VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, hostProps, true);
        createRtBuffer(iBuf, mesh.indices.size() * sizeof(uint32_t),
                       VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, hostProps, true);
        std::memcpy(vBuf.mapped, mesh.positions.data(), mesh.positions.size() * sizeof(float));
        std::memcpy(iBuf.mapped, mesh.indices.data(), mesh.indices.size() * sizeof(uint32_t));

        uint32_t triCount = uint32_t(mesh.indices.size() / 3);
        uint32_t vertCount = uint32_t(mesh.positions.size() / 3);

        VkAccelerationStructureGeometryKHR geom{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
        geom.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
        geom.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        geom.geometry.triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
        geom.geometry.triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        geom.geometry.triangles.vertexData.deviceAddress = vBuf.deviceAddress;
        geom.geometry.triangles.vertexStride = sizeof(float) * 3;
        geom.geometry.triangles.maxVertex = vertCount - 1;
        geom.geometry.triangles.indexType = VK_INDEX_TYPE_UINT32;
        geom.geometry.triangles.indexData.deviceAddress = iBuf.deviceAddress;

        VkAccelerationStructureBuildGeometryInfoKHR bgi{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        bgi.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        bgi.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
        bgi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        bgi.geometryCount = 1;
        bgi.pGeometries = &geom;

        VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        vk->vkGetAccelerationStructureBuildSizesKHR(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                                    &bgi, &triCount, &sizes);

        createRtBuffer(blasBuf[slot], sizes.accelerationStructureSize,
                       VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR,
                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, true);
        createRtBuffer(scratchBuf, sizes.buildScratchSize + 256,
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, true);

        VkAccelerationStructureCreateInfoKHR asci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
        asci.buffer = blasBuf[slot].buffer;
        asci.size = sizes.accelerationStructureSize;
        asci.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        if (vk->vkCreateAccelerationStructureKHR(device, &asci, nullptr, &blas[slot]) != VK_SUCCESS) return false;

        bgi.dstAccelerationStructure = blas[slot];
        bgi.scratchData.deviceAddress = (scratchBuf.deviceAddress + 255) & ~VkDeviceAddress(255);

        VkAccelerationStructureBuildRangeInfoKHR range{};
        range.primitiveCount = triCount;
        const VkAccelerationStructureBuildRangeInfoKHR* pRange = &range;

        submitOneShot([&](VkCommandBuffer cmd) {
            vk->vkCmdBuildAccelerationStructuresKHR(cmd, 1, &bgi, &pRange);
        });

        VkAccelerationStructureDeviceAddressInfoKHR adai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
        adai.accelerationStructure = blas[slot];
        blasAddr[slot] = vk->vkGetAccelerationStructureDeviceAddressKHR(device, &adai);

        destroyRtBuffer(vBuf);
        destroyRtBuffer(iBuf);
        destroyRtBuffer(scratchBuf);
        return true;
    }

    bool init(VkApi* api, VkPhysicalDevice phys, VkDevice dev, VkQueue q, VkCommandPool pool, uint32_t maxInst = 272) {
        vk = api; physDevice = phys; device = dev; queue = q; cmdPool = pool;
        maxInstances = maxInst;
        vk->vkGetPhysicalDeviceMemoryProperties(physDevice, &memProps);

        RtMeshData box = buildUnitBox();
        RtMeshData sph = buildUnitSphere(32, 16);
        RtMeshData cyl = buildUnitCylinder(32);

        if (!buildSingleBlas(0, box)) return false;
        if (!buildSingleBlas(1, sph)) return false;
        if (!buildSingleBlas(2, cyl)) return false;

        // Pack all triangle vertex normals into 1 SSBO (binding 35): [box 12*3 | sphere 960*3 | cyl 128*3]
        std::vector<Vec4> allNormals;
        allNormals.reserve(box.triNormals.size() + sph.triNormals.size() + cyl.triNormals.size());
        allNormals.insert(allNormals.end(), box.triNormals.begin(), box.triNormals.end());
        allNormals.insert(allNormals.end(), sph.triNormals.begin(), sph.triNormals.end());
        allNormals.insert(allNormals.end(), cyl.triNormals.begin(), cyl.triNormals.end());

        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        createRtBuffer(normalBuf, allNormals.size() * sizeof(Vec4), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps, false);
        std::memcpy(normalBuf.mapped, allNormals.data(), allNormals.size() * sizeof(Vec4));

        // Pre-allocate TLAS buffers for up to maxInstances objects
        createRtBuffer(tlasInstBuf, sizeof(VkAccelerationStructureInstanceKHR) * maxInstances,
                       VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, hostProps, true);

        VkAccelerationStructureGeometryKHR geom{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
        geom.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
        geom.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        geom.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
        geom.geometry.instances.arrayOfPointers = VK_FALSE;
        geom.geometry.instances.data.deviceAddress = tlasInstBuf.deviceAddress;

        VkAccelerationStructureBuildGeometryInfoKHR bgi{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        bgi.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
        bgi.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
        bgi.geometryCount = 1;
        bgi.pGeometries = &geom;

        VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        vk->vkGetAccelerationStructureBuildSizesKHR(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                                    &bgi, &maxInstances, &sizes);

        createRtBuffer(tlasBuf, sizes.accelerationStructureSize,
                       VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR,
                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, true);
        createRtBuffer(tlasScratchBuf, sizes.buildScratchSize + 256,
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, true);

        VkAccelerationStructureCreateInfoKHR asci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
        asci.buffer = tlasBuf.buffer;
        asci.size = sizes.accelerationStructureSize;
        asci.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
        if (vk->vkCreateAccelerationStructureKHR(device, &asci, nullptr, &tlas) != VK_SUCCESS) return false;

        std::cout << "[Aether RT] Built 3 Hardware BLASes (Box=12, Sphere=960, Cylinder=128 tris) + TLAS ready.\n";
        return true;
    }

    bool initVehicleMeshBuffers(const std::vector<Vec4>& verts,
                                const std::vector<Vec4>& normals,
                                const std::vector<Vec4>& uvs,
                                const std::vector<uint32_t>& indices,
                                const std::vector<std::tuple<uint32_t,uint32_t,uint32_t,uint32_t,bool>>& slotDefs) {
        if (!device) return false;
        shutdownVehicleMeshes();

        VkMemoryPropertyFlags hostProps = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        totalVehVerts = std::max<uint32_t>(1u, uint32_t(verts.size()));
        totalVehTris  = std::max<uint32_t>(1u, uint32_t(indices.size() / 3));

        createRtBuffer(vehVertBuf,   VkDeviceSize(totalVehVerts) * sizeof(Vec4), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps, false);
        createRtBuffer(vehNormalBuf, VkDeviceSize(totalVehVerts) * sizeof(Vec4), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps, false);
        createRtBuffer(vehUvBuf,     VkDeviceSize(totalVehVerts) * sizeof(Vec4), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostProps, false);
        createRtBuffer(vehIndexBuf,  VkDeviceSize(std::max<size_t>(3, indices.size())) * sizeof(uint32_t),
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
                       hostProps, true);

        if (!verts.empty())   std::memcpy(vehVertBuf.mapped, verts.data(), verts.size() * sizeof(Vec4));
        if (!normals.empty()) std::memcpy(vehNormalBuf.mapped, normals.data(), normals.size() * sizeof(Vec4));
        if (!uvs.empty())     std::memcpy(vehUvBuf.mapped, uvs.data(), uvs.size() * sizeof(Vec4));
        if (!indices.empty()) std::memcpy(vehIndexBuf.mapped, indices.data(), indices.size() * sizeof(uint32_t));

        for (size_t s = 0; s < slotDefs.size() && s < MAX_VEH_SLOTS; ++s) {
            auto [vOff, vCnt, tOff, tCnt, allowUpd] = slotDefs[s];
            if (vCnt == 0 || tCnt == 0) continue;
            auto& sl = vehSlots[s];
            sl.vertOffset = vOff;
            sl.vertCount  = vCnt;
            sl.triOffset  = tOff;
            sl.triCount   = tCnt;
            sl.allowUpdate = allowUpd;

            // Tight float3 position buffer for BLAS build/refit
            createRtBuffer(sl.blasVertBuf, VkDeviceSize(vCnt) * 3 * sizeof(float),
                           VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, hostProps, true);
            float* dstP = static_cast<float*>(sl.blasVertBuf.mapped);
            for (uint32_t i = 0; i < vCnt; ++i) {
                dstP[i * 3 + 0] = verts[vOff + i].x;
                dstP[i * 3 + 1] = verts[vOff + i].y;
                dstP[i * 3 + 2] = verts[vOff + i].z;
            }

            // Build BLAS (with local 0..vCnt-1 indices: notice vehIndexBuf stores GLOBAL indices,
            // so pass firstVertex or offset indexData -> wait: simplest is pass dedicated local index buffer!
            RtGpuBuf localIdxBuf{};
            std::vector<uint32_t> locIdx(tCnt * 3);
            for (uint32_t i = 0; i < tCnt * 3; ++i) {
                locIdx[i] = indices[tOff * 3 + i] - vOff;
            }
            createRtBuffer(localIdxBuf, VkDeviceSize(locIdx.size()) * sizeof(uint32_t),
                           VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, hostProps, true);
            std::memcpy(localIdxBuf.mapped, locIdx.data(), locIdx.size() * sizeof(uint32_t));

            VkAccelerationStructureGeometryKHR geom{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
            geom.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
            geom.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
            geom.geometry.triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
            geom.geometry.triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
            geom.geometry.triangles.vertexData.deviceAddress = sl.blasVertBuf.deviceAddress;
            geom.geometry.triangles.vertexStride = sizeof(float) * 3;
            geom.geometry.triangles.maxVertex = vCnt - 1;
            geom.geometry.triangles.indexType = VK_INDEX_TYPE_UINT32;
            geom.geometry.triangles.indexData.deviceAddress = localIdxBuf.deviceAddress;

            VkAccelerationStructureBuildGeometryInfoKHR bgi{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
            bgi.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
            bgi.flags = allowUpd
                ? (VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR)
                : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
            bgi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
            bgi.geometryCount = 1;
            bgi.pGeometries = &geom;

            VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
            vk->vkGetAccelerationStructureBuildSizesKHR(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                                        &bgi, &tCnt, &sizes);

            createRtBuffer(sl.blasBuf, sizes.accelerationStructureSize,
                           VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR,
                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, true);
            VkDeviceSize scSz = std::max(sizes.buildScratchSize, sizes.updateScratchSize) + 256;
            createRtBuffer(sl.scratchBuf, scSz,
                           VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, true);

            VkAccelerationStructureCreateInfoKHR asci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
            asci.buffer = sl.blasBuf.buffer;
            asci.size = sizes.accelerationStructureSize;
            asci.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
            if (vk->vkCreateAccelerationStructureKHR(device, &asci, nullptr, &sl.blas) != VK_SUCCESS) {
                destroyRtBuffer(localIdxBuf);
                continue;
            }

            bgi.dstAccelerationStructure = sl.blas;
            bgi.scratchData.deviceAddress = (sl.scratchBuf.deviceAddress + 255) & ~VkDeviceAddress(255);

            VkAccelerationStructureBuildRangeInfoKHR range{};
            range.primitiveCount = tCnt;
            const VkAccelerationStructureBuildRangeInfoKHR* pRange = &range;
            submitOneShot([&](VkCommandBuffer cmd) {
                vk->vkCmdBuildAccelerationStructuresKHR(cmd, 1, &bgi, &pRange);
            });

            VkAccelerationStructureDeviceAddressInfoKHR adai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
            adai.accelerationStructure = sl.blas;
            sl.blasAddr = vk->vkGetAccelerationStructureDeviceAddressKHR(device, &adai);
            sl.active = true;

            // Keep localIdxBuf only if allowUpdate! Wait: store it? Better: keep a persistent index array per dynamic slot!
            if (allowUpd) {
                dynLocalIdxBuf[s] = localIdxBuf;
            } else {
                destroyRtBuffer(localIdxBuf);
                destroyRtBuffer(sl.scratchBuf);
                destroyRtBuffer(sl.blasVertBuf);
            }
        }
        vehInitialized = true;
        std::cout << "[Aether RT] Built Vehicle Mesh BLASes (" << slotDefs.size() << " slots, "
                  << totalVehTris << " tris, " << totalVehVerts << " verts).\n";
        return true;
    }

    // Update host-visible deformed vertex positions & smooth normals for a dynamic wheel BLAS slot.
    // The GPU BLAS refit is recorded inline inside recordFrameAccelUpdates() with ZERO queueWaitIdle stall!
    void updateDynamicMeshCpu(int slot, const std::vector<Vec4>& verts, const std::vector<Vec4>& normals) {
        if (slot < 0 || slot >= MAX_VEH_SLOTS) return;
        auto& sl = vehSlots[slot];
        if (!sl.active || !sl.allowUpdate || !sl.blasVertBuf.mapped) return;
        size_t n = std::min<size_t>(sl.vertCount, verts.size());
        float* dstP = static_cast<float*>(sl.blasVertBuf.mapped);
        Vec4* dstV  = static_cast<Vec4*>(vehVertBuf.mapped) + sl.vertOffset;
        Vec4* dstN  = static_cast<Vec4*>(vehNormalBuf.mapped) + sl.vertOffset;
        for (size_t i = 0; i < n; ++i) {
            dstP[i * 3 + 0] = verts[i].x;
            dstP[i * 3 + 1] = verts[i].y;
            dstP[i * 3 + 2] = verts[i].z;
            dstV[i] = verts[i];
            dstN[i] = normals[i];
        }
        vehDirtyMask[slot] = true;
    }

    // Fill TLAS instance buffer (scene primitives + vehicle mesh instances) and record in-frame BLAS refit + TLAS rebuild!
    uint32_t writeTlasInstances(const std::vector<GpuObject>& objs,
                                const std::vector<GpuMaterial>& mats,
                                const std::vector<RtMeshInstance>& vehInsts) {
        if (!tlas || !tlasInstBuf.mapped) return 0;
        auto* insts = reinterpret_cast<VkAccelerationStructureInstanceKHR*>(tlasInstBuf.mapped);
        uint32_t count = 0;
        for (uint32_t i = 0; i < objs.size() && count < maxInstances; ++i) {
            const GpuObject& o = objs[i];
            int pType = std::max(0, std::min(3, int(o.pos_type.w + 0.5f)));
            int mid = int(o.rot_matId.w + 0.5f);
            bool isGlass = (mid >= 0 && mid < int(mats.size()) && mats[mid].pbr_params.z > 0.5f);

            Vec3 pos(o.pos_type.x, o.pos_type.y, o.pos_type.z);
            Vec3 rot(o.rot_matId.x, o.rot_matId.y, o.rot_matId.z);
            Vec3 sc(o.size_param.x, o.size_param.y, o.size_param.z);
            if (pType == 1) sc = Vec3(o.size_param.x, o.size_param.x, o.size_param.x);
            else if (pType == 2) sc = Vec3(o.size_param.x, o.size_param.y, o.size_param.x);

            float cx = std::cos(rot.x), sx = std::sin(rot.x);
            float cy = std::cos(rot.y), sy = std::sin(rot.y);
            float cz = std::cos(rot.z), szr = std::sin(rot.z);
            float r00 = cz * cy, r01 = cz * sy * sx - szr * cx, r02 = cz * sy * cx + szr * sx;
            float r10 = szr * cy, r11 = szr * sy * sx + cz * cx, r12 = szr * sy * cx - cz * sx;
            float r20 = -sy,      r21 = cy * sx,                 r22 = cy * cx;

            VkAccelerationStructureInstanceKHR inst{};
            inst.transform.matrix[0][0] = r00 * sc.x; inst.transform.matrix[0][1] = r01 * sc.y; inst.transform.matrix[0][2] = r02 * sc.z; inst.transform.matrix[0][3] = pos.x;
            inst.transform.matrix[1][0] = r10 * sc.x; inst.transform.matrix[1][1] = r11 * sc.y; inst.transform.matrix[1][2] = r12 * sc.z; inst.transform.matrix[1][3] = pos.y;
            inst.transform.matrix[2][0] = r20 * sc.x; inst.transform.matrix[2][1] = r21 * sc.y; inst.transform.matrix[2][2] = r22 * sc.z; inst.transform.matrix[2][3] = pos.z;
            if (pType == 3) {
                int mSlot = (o.size_param.w < 0.0f) ? -1 : int(o.size_param.w + 0.5f);
                if (mSlot < 0 || mSlot >= MAX_VEH_SLOTS || !vehSlots[mSlot].active) continue;
                inst.instanceCustomIndex = VEH_FLAG_BIT | (i & 0x007FFFFFu);
                inst.accelerationStructureReference = vehSlots[mSlot].blasAddr;
            } else {
                inst.instanceCustomIndex = i & 0x00FFFFFFu;
                inst.accelerationStructureReference = blasAddr[pType];
            }
            inst.mask = isGlass ? 0x02u : 0x01u;
            inst.instanceShaderBindingTableRecordOffset = 0;
            inst.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
            insts[count++] = inst;
        }
        for (const auto& vi : vehInsts) {
            if (count >= maxInstances) break;
            if (vi.slot < 0 || vi.slot >= MAX_VEH_SLOTS || !vehSlots[vi.slot].active) continue;
            const auto& sl = vehSlots[vi.slot];
            float r[3][3];
            vi.rot.normalized().toMat3RowMajor(r);
            VkAccelerationStructureInstanceKHR inst{};
            inst.transform.matrix[0][0] = r[0][0] * vi.scale.x; inst.transform.matrix[0][1] = r[0][1] * vi.scale.y; inst.transform.matrix[0][2] = r[0][2] * vi.scale.z; inst.transform.matrix[0][3] = vi.pos.x;
            inst.transform.matrix[1][0] = r[1][0] * vi.scale.x; inst.transform.matrix[1][1] = r[1][1] * vi.scale.y; inst.transform.matrix[1][2] = r[1][2] * vi.scale.z; inst.transform.matrix[1][3] = vi.pos.y;
            inst.transform.matrix[2][0] = r[2][0] * vi.scale.x; inst.transform.matrix[2][1] = r[2][1] * vi.scale.y; inst.transform.matrix[2][2] = r[2][2] * vi.scale.z; inst.transform.matrix[2][3] = vi.pos.z;
            inst.instanceCustomIndex = VEH_FLAG_BIT | (sl.triOffset & 0x007FFFFFu);
            inst.mask = vi.mask;
            inst.instanceShaderBindingTableRecordOffset = 0;
            inst.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
            inst.accelerationStructureReference = sl.blasAddr;
            insts[count++] = inst;
        }
        return count;
    }

    // Record inline dynamic wheel BLAS refits + TLAS rebuild inside the active frame command buffer (zero GPU stall!)
    void recordFrameAccelUpdates(VkCommandBuffer cmd, uint32_t instanceCount) {
        if (!tlas) return;
        bool anyBlas = false;
        for (int s = 0; s < MAX_VEH_SLOTS; ++s) {
            if (!vehDirtyMask[s]) continue;
            vehDirtyMask[s] = false;
            auto& sl = vehSlots[s];
            if (!sl.active || !sl.allowUpdate || !sl.blas) continue;

            VkAccelerationStructureGeometryKHR geom{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
            geom.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
            geom.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
            geom.geometry.triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
            geom.geometry.triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
            geom.geometry.triangles.vertexData.deviceAddress = sl.blasVertBuf.deviceAddress;
            geom.geometry.triangles.vertexStride = sizeof(float) * 3;
            geom.geometry.triangles.maxVertex = sl.vertCount - 1;
            geom.geometry.triangles.indexType = VK_INDEX_TYPE_UINT32;
            geom.geometry.triangles.indexData.deviceAddress = dynLocalIdxBuf[s].deviceAddress;

            VkAccelerationStructureBuildGeometryInfoKHR bgi{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
            bgi.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
            bgi.flags = VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
            bgi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
            bgi.srcAccelerationStructure = sl.blas;
            bgi.dstAccelerationStructure = sl.blas;
            bgi.geometryCount = 1;
            bgi.pGeometries = &geom;
            bgi.scratchData.deviceAddress = (sl.scratchBuf.deviceAddress + 255) & ~VkDeviceAddress(255);

            VkAccelerationStructureBuildRangeInfoKHR range{};
            range.primitiveCount = sl.triCount;
            const VkAccelerationStructureBuildRangeInfoKHR* pRange = &range;
            vk->vkCmdBuildAccelerationStructuresKHR(cmd, 1, &bgi, &pRange);
            anyBlas = true;
        }
        if (anyBlas) {
            VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            mb.srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
            mb.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
            vk->vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                                     VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                                     0, 1, &mb, 0, nullptr, 0, nullptr);
        }

        VkAccelerationStructureGeometryKHR geom{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
        geom.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
        geom.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        geom.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
        geom.geometry.instances.arrayOfPointers = VK_FALSE;
        geom.geometry.instances.data.deviceAddress = tlasInstBuf.deviceAddress;

        VkAccelerationStructureBuildGeometryInfoKHR bgi{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        bgi.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
        bgi.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
        bgi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        bgi.dstAccelerationStructure = tlas;
        bgi.geometryCount = 1;
        bgi.pGeometries = &geom;
        bgi.scratchData.deviceAddress = (tlasScratchBuf.deviceAddress + 255) & ~VkDeviceAddress(255);

        VkAccelerationStructureBuildRangeInfoKHR range{};
        range.primitiveCount = instanceCount;
        const VkAccelerationStructureBuildRangeInfoKHR* pRange = &range;
        vk->vkCmdBuildAccelerationStructuresKHR(cmd, 1, &bgi, &pRange);

        VkMemoryBarrier mbOut{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mbOut.srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
        mbOut.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_SHADER_READ_BIT;
        vk->vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                                 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                 0, 1, &mbOut, 0, nullptr, 0, nullptr);
    }

    void buildTlas(const std::vector<GpuObject>& objs, const std::vector<GpuMaterial>& mats,
                   const std::vector<RtMeshInstance>& vehInsts = {}) {
        if (!tlas) return;
        uint32_t count = writeTlasInstances(objs, mats, vehInsts);
        submitOneShot([&](VkCommandBuffer cmd) {
            recordFrameAccelUpdates(cmd, count);
        });
    }

    void shutdownVehicleMeshes() {
        if (!vk || !device) return;
        for (int i = 0; i < MAX_VEH_SLOTS; ++i) {
            if (vehSlots[i].blas) { vk->vkDestroyAccelerationStructureKHR(device, vehSlots[i].blas, nullptr); vehSlots[i].blas = VK_NULL_HANDLE; }
            destroyRtBuffer(vehSlots[i].blasBuf);
            destroyRtBuffer(vehSlots[i].scratchBuf);
            destroyRtBuffer(vehSlots[i].blasVertBuf);
            destroyRtBuffer(dynLocalIdxBuf[i]);
            vehSlots[i] = VehicleMeshSlotGpu{};
            vehDirtyMask[i] = false;
        }
        destroyRtBuffer(vehVertBuf);
        destroyRtBuffer(vehNormalBuf);
        destroyRtBuffer(vehUvBuf);
        destroyRtBuffer(vehIndexBuf);
        vehInitialized = false;
    }

    void shutdown() {
        if (!vk || !device) return;
        shutdownVehicleMeshes();
        if (tlas) { vk->vkDestroyAccelerationStructureKHR(device, tlas, nullptr); tlas = VK_NULL_HANDLE; }
        destroyRtBuffer(tlasBuf);
        destroyRtBuffer(tlasInstBuf);
        destroyRtBuffer(tlasScratchBuf);
        destroyRtBuffer(normalBuf);
        for (int i = 0; i < 3; ++i) {
            if (blas[i]) { vk->vkDestroyAccelerationStructureKHR(device, blas[i], nullptr); blas[i] = VK_NULL_HANDLE; }
            destroyRtBuffer(blasBuf[i]);
        }
    }

private:
    RtGpuBuf dynLocalIdxBuf[MAX_VEH_SLOTS]{};
};

} // namespace aether
