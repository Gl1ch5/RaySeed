cmake_minimum_required(VERSION 3.30)

project(RaySeedDonut LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# ---------------------------------------------------------------------------
# Fast incremental builds: auto-enable sccache / ccache when available
# ---------------------------------------------------------------------------
find_program(SCCACHE_PROGRAM sccache)
find_program(CCACHE_PROGRAM ccache)
if(SCCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER "${SCCACHE_PROGRAM}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${SCCACHE_PROGRAM}")
    message(STATUS "[RaySeed] Compiler cache enabled: sccache (${SCCACHE_PROGRAM})")
elseif(CCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    message(STATUS "[RaySeed] Compiler cache enabled: ccache (${CCACHE_PROGRAM})")
endif()

# ---------------------------------------------------------------------------
# Cached external SDK root (shared across branches & rebuilds)
# ---------------------------------------------------------------------------
if(WIN32)
    set(_DEFAULT_SDK_CACHE "$ENV{LOCALAPPDATA}/RaySeed/sdks")
else()
    set(_DEFAULT_SDK_CACHE "$ENV{HOME}/.cache/rayseed-sdks")
endif()

set(RAYSEED_SDK_CACHE_DIR "${_DEFAULT_SDK_CACHE}" CACHE PATH "Persistent cache directory for Donut, NVRHI, RTXGI-DDGI, NRD, NRI, Streamline, DXC")
option(RAYSEED_WITH_STREAMLINE "Enable NVIDIA Streamline (DLAA / DLSS SR / DLSS-G / Reflex)" ON)
option(RAYSEED_ENABLE_IMGUI "Enable Obsidian Mono ImGui overlay" ON)

set(DONUT_DIR      "${RAYSEED_SDK_CACHE_DIR}/Donut"      CACHE PATH "Path to NVIDIA-RTX/Donut")
set(RTXGI_DIR      "${RAYSEED_SDK_CACHE_DIR}/RTXGI-DDGI" CACHE PATH "Path to NVIDIAGameWorks/RTXGI-DDGI")
set(NRD_SDK_DIR    "${RAYSEED_SDK_CACHE_DIR}/_NRD_SDK"   CACHE PATH "Path to packaged NRD SDK (NRD_NRI=ON)")
set(NRI_SDK_DIR    "${RAYSEED_SDK_CACHE_DIR}/_NRI_SDK"   CACHE PATH "Path to packaged NRI SDK")
set(STREAMLINE_DIR "${RAYSEED_SDK_CACHE_DIR}/Streamline" CACHE PATH "Path to NVIDIA-RTX/Streamline")
set(DXC_PATH       ""                                    CACHE FILEPATH "Path to SPIR-V enabled dxc executable")

if(NOT DXC_PATH)
    find_program(DXC_PATH NAMES dxc HINTS "${RAYSEED_SDK_CACHE_DIR}/dxc/bin" "${RAYSEED_SDK_CACHE_DIR}/dxc/bin/x64" "${RAYSEED_SDK_CACHE_DIR}/dxc")
endif()

find_package(Vulkan REQUIRED)

# ---------------------------------------------------------------------------
# 1. NVIDIA Donut + NVRHI (Vulkan 1.3 backend, glTF 2.0, G-Buffer, Sky, Bloom)
# ---------------------------------------------------------------------------
if(NOT EXISTS "${DONUT_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Donut not found at ${DONUT_DIR}. Run scripts/linux/setup_donut_sdks.sh or scripts/windows/Setup_Donut_SDKs.ps1 first.")
endif()

set(DONUT_WITH_DX11 OFF CACHE BOOL "" FORCE)
set(DONUT_WITH_DX12 OFF CACHE BOOL "" FORCE)
set(DONUT_WITH_VULKAN ON CACHE BOOL "" FORCE)
set(DONUT_WITH_STATIC_SHADERS OFF CACHE BOOL "" FORCE)
set(DONUT_WITH_IMGUI ${RAYSEED_ENABLE_IMGUI} CACHE BOOL "" FORCE)
set(DONUT_WITH_STREAMLINE ${RAYSEED_WITH_STREAMLINE} CACHE BOOL "" FORCE)
if(RAYSEED_WITH_STREAMLINE AND EXISTS "${STREAMLINE_DIR}/include/sl.h")
    set(DONUT_STREAMLINE_SEARCH_PATHS "${STREAMLINE_DIR}" CACHE STRING "" FORCE)
endif()
add_subdirectory("${DONUT_DIR}" "${CMAKE_BINARY_DIR}/_deps/donut")

# ---------------------------------------------------------------------------
# 2. NVIDIA RTXGI-DDGI (official Vulkan compute library: rtxgi-vulkan)
# ---------------------------------------------------------------------------
if(NOT EXISTS "${RTXGI_DIR}/rtxgi-sdk/CMakeLists.txt")
    message(FATAL_ERROR "RTXGI-DDGI not found at ${RTXGI_DIR}. Run setup_donut_sdks first.")
endif()

set(RTXGI_STATIC_LIB OFF CACHE BOOL "" FORCE)
set(RTXGI_API_D3D12_ENABLE OFF CACHE BOOL "" FORCE)
set(RTXGI_API_VULKAN_ENABLE ON CACHE BOOL "" FORCE)
set(RTXGI_DDGI_RESOURCE_MANAGEMENT ON CACHE BOOL "" FORCE)
set(RTXGI_GFX_NAME_OBJECTS OFF CACHE BOOL "" FORCE)
set(RTXGI_COORDINATE_SYSTEM "Right Hand, Y-Up" CACHE STRING "" FORCE)
set(RTXGI_API_VULKAN_HEADERS_INCLUDE "${Vulkan_INCLUDE_DIRS}" CACHE STRING "" FORCE)
add_subdirectory("${RTXGI_DIR}/rtxgi-sdk" "${CMAKE_BINARY_DIR}/_deps/rtxgi")

# ---------------------------------------------------------------------------
# 3. NVIDIA NRD + NRI (prebuilt/cached SDK with embedded SPIR-V shaders)
# ---------------------------------------------------------------------------
if(NOT EXISTS "${NRD_SDK_DIR}/Include/NRD.h")
    message(FATAL_ERROR "NRD SDK not found at ${NRD_SDK_DIR}. Run setup_donut_sdks first (builds NRD with -DNRD_NRI=ON -DNRD_EMBEDS_SPIRV_SHADERS=ON).")
endif()

add_library(nrd_imported SHARED IMPORTED GLOBAL)
set_target_properties(nrd_imported PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${NRD_SDK_DIR}/Include"
)
set(_NRD_BIN_HINTS
    "${NRD_SDK_DIR}/Lib/Release"
    "${NRD_SDK_DIR}/Lib"
    "${NRD_SDK_DIR}/Bin/Release"
    "${NRD_SDK_DIR}/Bin"
    "${RAYSEED_SDK_CACHE_DIR}/NRD/_Bin"
    "${RAYSEED_SDK_CACHE_DIR}/NRD/_Bin/Release"
    "${RAYSEED_SDK_CACHE_DIR}/NRD/build"
    "${RAYSEED_SDK_CACHE_DIR}/NRD/build/Release"
)
if(WIN32)
    find_file(NRD_IMPLIB_FILE NAMES NRD.lib HINTS ${_NRD_BIN_HINTS} REQUIRED)
    find_file(NRD_DLL_FILE    NAMES NRD.dll HINTS ${_NRD_BIN_HINTS} REQUIRED)
    set_target_properties(nrd_imported PROPERTIES
        IMPORTED_IMPLIB "${NRD_IMPLIB_FILE}"
        IMPORTED_LOCATION "${NRD_DLL_FILE}"
    )
else()
    find_file(NRD_SO_FILE NAMES libNRD.so HINTS ${_NRD_BIN_HINTS} REQUIRED)
    set_target_properties(nrd_imported PROPERTIES
        IMPORTED_LOCATION "${NRD_SO_FILE}"
    )
endif()

set(_NRI_INC_DIR "${_NRI_INC_DIR}")
if(NOT EXISTS "${_NRI_INC_DIR}/NRI.h" AND EXISTS "${RAYSEED_SDK_CACHE_DIR}/NRD/build/_deps/nri-src/Include/NRI.h")
    set(_NRI_INC_DIR "${RAYSEED_SDK_CACHE_DIR}/NRD/build/_deps/nri-src/Include")
endif()
set(_NRI_BIN_HINTS
    "${NRI_SDK_DIR}/Lib/Release"
    "${NRI_SDK_DIR}/Lib"
    "${NRI_SDK_DIR}/Bin/Release"
    "${RAYSEED_SDK_CACHE_DIR}/NRD/_Bin"
    "${RAYSEED_SDK_CACHE_DIR}/NRD/_Bin/Release"
    "${RAYSEED_SDK_CACHE_DIR}/NRD/build/_deps/nri-build"
)

set(RAYSEED_HAS_NRD_INTEGRATION OFF)
if(EXISTS "${NRD_SDK_DIR}/Integration/NRDIntegration.hpp" AND EXISTS "${_NRI_INC_DIR}/NRI.h")
    if(WIN32)
        find_file(NRI_LIB_FILE NAMES NRI.lib HINTS ${_NRI_BIN_HINTS})
        find_file(NRI_DLL_FILE NAMES NRI.dll HINTS ${_NRI_BIN_HINTS})
    else()
        find_file(NRI_LIB_FILE NAMES libNRI.so libNRI.a HINTS ${_NRI_BIN_HINTS})
    endif()
    if(NRI_LIB_FILE)
        set(RAYSEED_HAS_NRD_INTEGRATION ON)
        message(STATUS "[RaySeed] NRDIntegration + NRI enabled (${NRI_LIB_FILE})")
    endif()
endif()

# ---------------------------------------------------------------------------
# 4. Cached DXC -> SPIR-V shader compilation
# ---------------------------------------------------------------------------
set(SHADER_OUT_DIR "${CMAKE_BINARY_DIR}/shaders/spirv")
file(MAKE_DIRECTORY "${SHADER_OUT_DIR}")

function(rayseed_compile_hlsl TARGET_LIST SRC ENTRY PROFILE OUT_NAME)
    cmake_parse_arguments(ARG "" "" "DEFINES;INCLUDES" ${ARGN})
    set(OUT_SPV "${SHADER_OUT_DIR}/${OUT_NAME}.spv")
    set(DXC_ARGS -spirv -fspv-target-env=vulkan1.3 -HV 2021 -T ${PROFILE} -E ${ENTRY} -O3)
    foreach(inc IN LISTS ARG_INCLUDES)
        list(APPEND DXC_ARGS -I "${inc}")
    endforeach()
    foreach(def IN LISTS ARG_DEFINES)
        list(APPEND DXC_ARGS -D "${def}")
    endforeach()
    add_custom_command(
        OUTPUT "${OUT_SPV}"
        COMMAND "${DXC_PATH}" ${DXC_ARGS} -Fo "${OUT_SPV}" "${SRC}"
        DEPENDS "${SRC}"
        COMMENT "[DXC] ${OUT_NAME}.spv (${ENTRY} / ${PROFILE})"
        VERBATIM
    )
    list(APPEND ${TARGET_LIST} "${OUT_SPV}")
    set(${TARGET_LIST} "${${TARGET_LIST}}" PARENT_SCOPE)
endfunction()

set(RAYSEED_SPIRV_OUTPUTS "")
if(DXC_PATH)
    set(RTXGI_SHADER_INC
        "${RTXGI_DIR}/rtxgi-sdk/shaders"
        "${RTXGI_DIR}/rtxgi-sdk/shaders/ddgi"
        "${RTXGI_DIR}/rtxgi-sdk/shaders/ddgi/include"
    )
    set(NRD_SHADER_INC "${RAYSEED_SDK_CACHE_DIR}/NRD/Shaders" "${NRD_SDK_DIR}/Shaders" "${NRD_SDK_DIR}/Include" "${RAYSEED_SDK_CACHE_DIR}/NRD/Include")
    set(RS_RTXGI_DEFS
        "HLSL=1"
        "__spirv__=1"
        "RTXGI_DDGI_RESOURCE_MANAGEMENT=1"
        "RTXGI_COORDINATE_SYSTEM=2"
        "RTXGI_DDGI_SHADER_REFLECTION=0"
        "RTXGI_DDGI_BINDLESS_RESOURCES=0"
        "RTXGI_BINDLESS_TYPE=0"
        "RTXGI_DDGI_DEBUG_PROBE_INDEXING=0"
        "RTXGI_DDGI_DEBUG_OCTAHEDRAL_INDEXING=0"
        "RTXGI_DDGI_DEBUG_BORDER_COPY_INDEXING=0"
    )

    # Official RTXGI-DDGI compute shaders (8 SPIR-V modules, cs_6_6 per NVIDIA DDGI.cpp)
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RTXGI_DIR}/rtxgi-sdk/shaders/ddgi/ProbeBlendingCS.hlsl"
        "DDGIProbeBlendingCS" "cs_6_6" "rtxgi_probe_blend_irr"
        INCLUDES ${RTXGI_SHADER_INC} DEFINES ${RS_RTXGI_DEFS}
        "RTXGI_DDGI_BLEND_RADIANCE=1" "RTXGI_DDGI_PROBE_NUM_TEXELS=8" "RTXGI_DDGI_PROBE_NUM_INTERIOR_TEXELS=6"
        "RTXGI_DDGI_BLEND_SHARED_MEMORY=1" "RTXGI_DDGI_BLEND_RAYS_PER_PROBE=128" "RTXGI_DDGI_BLEND_SCROLL_SHARED_MEMORY=0")
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RTXGI_DIR}/rtxgi-sdk/shaders/ddgi/ProbeBlendingCS.hlsl"
        "DDGIProbeBlendingCS" "cs_6_6" "rtxgi_probe_blend_dist"
        INCLUDES ${RTXGI_SHADER_INC} DEFINES ${RS_RTXGI_DEFS}
        "RTXGI_DDGI_BLEND_RADIANCE=0" "RTXGI_DDGI_PROBE_NUM_TEXELS=16" "RTXGI_DDGI_PROBE_NUM_INTERIOR_TEXELS=14"
        "RTXGI_DDGI_BLEND_SHARED_MEMORY=1" "RTXGI_DDGI_BLEND_RAYS_PER_PROBE=128" "RTXGI_DDGI_BLEND_SCROLL_SHARED_MEMORY=0")
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RTXGI_DIR}/rtxgi-sdk/shaders/ddgi/ProbeRelocationCS.hlsl"
        "DDGIProbeRelocationCS" "cs_6_6" "rtxgi_probe_relocate"
        INCLUDES ${RTXGI_SHADER_INC} DEFINES ${RS_RTXGI_DEFS})
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RTXGI_DIR}/rtxgi-sdk/shaders/ddgi/ProbeRelocationCS.hlsl"
        "DDGIProbeRelocationResetCS" "cs_6_6" "rtxgi_probe_relocate_reset"
        INCLUDES ${RTXGI_SHADER_INC} DEFINES ${RS_RTXGI_DEFS})
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RTXGI_DIR}/rtxgi-sdk/shaders/ddgi/ProbeClassificationCS.hlsl"
        "DDGIProbeClassificationCS" "cs_6_6" "rtxgi_probe_classify"
        INCLUDES ${RTXGI_SHADER_INC} DEFINES ${RS_RTXGI_DEFS})
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RTXGI_DIR}/rtxgi-sdk/shaders/ddgi/ProbeClassificationCS.hlsl"
        "DDGIProbeClassificationResetCS" "cs_6_6" "rtxgi_probe_classify_reset"
        INCLUDES ${RTXGI_SHADER_INC} DEFINES ${RS_RTXGI_DEFS})
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RTXGI_DIR}/rtxgi-sdk/shaders/ddgi/ReductionCS.hlsl"
        "DDGIReductionCS" "cs_6_6" "rtxgi_variability_reduce"
        INCLUDES ${RTXGI_SHADER_INC} DEFINES ${RS_RTXGI_DEFS}
        "RTXGI_DDGI_PROBE_NUM_INTERIOR_TEXELS=6" "RTXGI_DDGI_WAVE_LANE_COUNT=32")
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RTXGI_DIR}/rtxgi-sdk/shaders/ddgi/ReductionCS.hlsl"
        "DDGIExtraReductionCS" "cs_6_6" "rtxgi_variability_extra"
        INCLUDES ${RTXGI_SHADER_INC} DEFINES ${RS_RTXGI_DEFS}
        "RTXGI_DDGI_PROBE_NUM_INTERIOR_TEXELS=6" "RTXGI_DDGI_WAVE_LANE_COUNT=32")

    # Thin RaySeed Hybrid RT + Composite shaders (0% Path Tracing, 0% custom denoiser)
    set(RS_SHADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RS_SHADERS_DIR}/ddgi_probe_trace.hlsl"
        "CS_ProbeTrace" "cs_6_5" "ddgi_probe_trace"
        INCLUDES ${RTXGI_SHADER_INC} "${RS_SHADERS_DIR}" DEFINES ${RS_RTXGI_DEFS})
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RS_SHADERS_DIR}/rt_hybrid_lighting.hlsl"
        "CS_RTShadows" "cs_6_5" "rt_shadows"
        INCLUDES ${NRD_SHADER_INC} ${RTXGI_SHADER_INC} "${RS_SHADERS_DIR}" DEFINES ${RS_RTXGI_DEFS})
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RS_SHADERS_DIR}/rt_hybrid_lighting.hlsl"
        "CS_RTAO" "cs_6_5" "rt_ao"
        INCLUDES ${NRD_SHADER_INC} ${RTXGI_SHADER_INC} "${RS_SHADERS_DIR}" DEFINES ${RS_RTXGI_DEFS})
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RS_SHADERS_DIR}/rt_hybrid_lighting.hlsl"
        "CS_RTReflections" "cs_6_5" "rt_reflections"
        INCLUDES ${NRD_SHADER_INC} ${RTXGI_SHADER_INC} "${RS_SHADERS_DIR}" DEFINES ${RS_RTXGI_DEFS})
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RS_SHADERS_DIR}/deferred_composite.hlsl"
        "CS_DeferredComposite" "cs_6_5" "deferred_composite"
        INCLUDES ${NRD_SHADER_INC} ${RTXGI_SHADER_INC} "${RS_SHADERS_DIR}" DEFINES ${RS_RTXGI_DEFS})
    rayseed_compile_hlsl(RAYSEED_SPIRV_OUTPUTS "${RS_SHADERS_DIR}/tonemap_pbr_neutral.hlsl"
        "CS_ToneMap" "cs_6_5" "tonemap_pbr_neutral"
        INCLUDES "${RS_SHADERS_DIR}")

    add_custom_target(rayseed_donut_shaders ALL DEPENDS ${RAYSEED_SPIRV_OUTPUTS})
else()
    message(WARNING "[RaySeed] DXC not found — shader targets skipped. Pass -DDXC_PATH=/path/to/dxc.")
endif()

# ---------------------------------------------------------------------------
# 5. RaySeedDonut executable (Donut + NVRHI + RTXGI-DDGI + NRD + Agent layer)
# ---------------------------------------------------------------------------
add_executable(RaySeedDonut
    src/main_donut.cpp
    src/rtxgi_ddgi_pass.cpp
    src/nrd_passes.cpp
    src/rayseed_donut_app.cpp
)

if(TARGET rayseed_donut_shaders)
    add_dependencies(RaySeedDonut rayseed_donut_shaders)
endif()

target_include_directories(RaySeedDonut PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src"
    "${NRD_SDK_DIR}/Include"
    "${NRD_SDK_DIR}/Integration"
    "${_NRI_INC_DIR}"
    "${RTXGI_DIR}/rtxgi-sdk/include"
    "${Vulkan_INCLUDE_DIRS}"
)

target_compile_definitions(RaySeedDonut PRIVATE
    RAYSEED_DONUT_CORE=1
    RAYSEED_NO_PT=1
    RAYSEED_SHADER_DIR="shaders/spirv"
    $<$<BOOL:${RAYSEED_HAS_NRD_INTEGRATION}>:RAYSEED_HAS_NRD_INTEGRATION=1>
    $<$<BOOL:${RAYSEED_WITH_STREAMLINE}>:RAYSEED_WITH_STREAMLINE=1>
    $<$<BOOL:${RAYSEED_ENABLE_IMGUI}>:AETHER_ENABLE_IMGUI=1>
)

target_link_libraries(RaySeedDonut PRIVATE
    donut_app
    donut_render
    donut_engine
    donut_core
    nvrhi_vk
    RTXGI-VK
    nrd_imported
    Vulkan::Vulkan
)

if(RAYSEED_HAS_NRD_INTEGRATION)
    target_link_libraries(RaySeedDonut PRIVATE "${NRI_LIB_FILE}")
endif()

# Copy runtime DLLs/SOs next to RaySeedDonut for zero-friction launch
add_custom_command(TARGET RaySeedDonut POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:RTXGI-VK>" "$<TARGET_FILE_DIR:RaySeedDonut>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:nrd_imported>" "$<TARGET_FILE_DIR:RaySeedDonut>"
)
if(WIN32 AND NRI_DLL_FILE)
    add_custom_command(TARGET RaySeedDonut POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${NRI_DLL_FILE}" "$<TARGET_FILE_DIR:RaySeedDonut>"
    )
endif()
