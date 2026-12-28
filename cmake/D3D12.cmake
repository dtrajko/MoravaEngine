# =========================================================
# DIRECTX 12 (MORAVA_D3D12; docs/rendering/RHI_Plan.html, phase D)
#   The shaders: GLSL -> SPIR-V (shaderc) -> HLSL (SPIRV-Cross) -> DXIL (Microsoft's DXC, a DLL the editor loads)
# =========================================================

if(NOT TARGET spirv-cross-hlsl)
    message(FATAL_ERROR "MORAVA_D3D12: SPIRV-Cross has no spirv-cross-hlsl (SPIRV_CROSS_ENABLE_HLSL)")
endif()
list(APPEND MORAVA_EDITOR_ONLY_LIBRARIES spirv-cross-hlsl)

# The backend (src/RHI/D3D12, in the core): Windows' own libraries, and AMD's allocator for the GPU's memory
add_library(D3D12MemoryAllocator STATIC ${VENDOR_DIR}/D3D12MemoryAllocator/D3D12MemAlloc.cpp ${VENDOR_DIR}/D3D12MemoryAllocator/D3D12MemAlloc.h)
target_include_directories(D3D12MemoryAllocator SYSTEM PUBLIC ${VENDOR_DIR}/D3D12MemoryAllocator)
target_link_libraries(D3D12MemoryAllocator PUBLIC d3d12 dxgi)
target_link_libraries(MoravaCore PUBLIC D3D12MemoryAllocator)

# The Vulkan SDK's DXC: newer than the Windows SDK's, and it signs what it compiles without dxil.dll
set(MORAVA_DXC_DLL "$ENV{VULKAN_SDK}/Bin/dxcompiler.dll")
if(NOT EXISTS "${MORAVA_DXC_DLL}")
    message(FATAL_ERROR "MORAVA_D3D12: no dxcompiler.dll in the Vulkan SDK (${MORAVA_DXC_DLL})")
endif()
