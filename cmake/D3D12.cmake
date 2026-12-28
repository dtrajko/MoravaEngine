# =========================================================
# DIRECTX 12 (MORAVA_D3D12; docs/rendering/RHI_Plan.html, phase D)
#   The shaders: GLSL -> SPIR-V (shaderc) -> HLSL (SPIRV-Cross) -> DXIL (Microsoft's DXC, a DLL the editor loads)
# =========================================================

if(NOT TARGET spirv-cross-hlsl)
    message(FATAL_ERROR "MORAVA_D3D12: SPIRV-Cross has no spirv-cross-hlsl (SPIRV_CROSS_ENABLE_HLSL)")
endif()
list(APPEND MORAVA_EDITOR_ONLY_LIBRARIES spirv-cross-hlsl)

# The Vulkan SDK's DXC: newer than the Windows SDK's, and it signs what it compiles without dxil.dll
set(MORAVA_DXC_DLL "$ENV{VULKAN_SDK}/Bin/dxcompiler.dll")
if(NOT EXISTS "${MORAVA_DXC_DLL}")
    message(FATAL_ERROR "MORAVA_D3D12: no dxcompiler.dll in the Vulkan SDK (${MORAVA_DXC_DLL})")
endif()
