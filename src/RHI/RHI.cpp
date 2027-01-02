#include "RHI/GpuChoice.h"
#include "RHI/GpuFeatures.h"
#include "RHI/RHIDevice.h"

#include "Core/Log.h"

#if defined(GRAPHICS_API_VULKAN)
#include "RHI/Vulkan/VulkanRHI.h"
#include "RHI/Vulkan/VulkanSupport.h"
#endif
#if defined(GRAPHICS_API_WEBGPU)
#include "RHI/WebGPU/WebGPURHI.h"
#endif
#if defined(GRAPHICS_API_D3D12)
#include "RHI/D3D12/D3D12RHI.h"
#endif

#include <array>


namespace RHI
{
	// Format, name, bytes a block, block size, kind, red, green, blue, alpha, depth, stencil, signed, sRGB
	static const std::array<FormatInfo, (size_t)Format::COUNT> s_FormatInfo = { {
		{ Format::UNKNOWN,           "UNKNOWN",            0, 0, FormatKind::Integer,      false, false, false, false, false, false, false, false },
		{ Format::R8_UNORM,          "R8_UNORM",           1, 1, FormatKind::Normalized,   true,  false, false, false, false, false, false, false },
		{ Format::RG8_UNORM,         "RG8_UNORM",          2, 1, FormatKind::Normalized,   true,  true,  false, false, false, false, false, false },
		{ Format::RGBA8_UINT,        "RGBA8_UINT",         4, 1, FormatKind::Integer,      true,  true,  true,  true,  false, false, false, false },
		{ Format::RGBA8_UNORM,       "RGBA8_UNORM",        4, 1, FormatKind::Normalized,   true,  true,  true,  true,  false, false, false, false },
		{ Format::SRGBA8_UNORM,      "SRGBA8_UNORM",       4, 1, FormatKind::Normalized,   true,  true,  true,  true,  false, false, false, true  },
		{ Format::BGRA8_UNORM,       "BGRA8_UNORM",        4, 1, FormatKind::Normalized,   true,  true,  true,  true,  false, false, false, false },
		{ Format::SBGRA8_UNORM,      "SBGRA8_UNORM",       4, 1, FormatKind::Normalized,   true,  true,  true,  true,  false, false, false, true  },
		{ Format::R16_UINT,          "R16_UINT",           2, 1, FormatKind::Integer,      true,  false, false, false, false, false, false, false },
		{ Format::R16_FLOAT,         "R16_FLOAT",          2, 1, FormatKind::Float,        true,  false, false, false, false, false, true,  false },
		{ Format::RG16_FLOAT,        "RG16_FLOAT",         4, 1, FormatKind::Float,        true,  true,  false, false, false, false, true,  false },
		{ Format::RGBA16_UINT,       "RGBA16_UINT",        8, 1, FormatKind::Integer,      true,  true,  true,  true,  false, false, false, false },
		{ Format::RGBA16_FLOAT,      "RGBA16_FLOAT",       8, 1, FormatKind::Float,        true,  true,  true,  true,  false, false, true,  false },
		{ Format::R32_UINT,          "R32_UINT",           4, 1, FormatKind::Integer,      true,  false, false, false, false, false, false, false },
		{ Format::R32_SINT,          "R32_SINT",           4, 1, FormatKind::Integer,      true,  false, false, false, false, false, true,  false },
		{ Format::R32_FLOAT,         "R32_FLOAT",          4, 1, FormatKind::Float,        true,  false, false, false, false, false, true,  false },
		{ Format::RG32_SINT,         "RG32_SINT",          8, 1, FormatKind::Integer,      true,  true,  false, false, false, false, true,  false },
		{ Format::RG32_FLOAT,        "RG32_FLOAT",         8, 1, FormatKind::Float,        true,  true,  false, false, false, false, true,  false },
		{ Format::RGB32_SINT,        "RGB32_SINT",        12, 1, FormatKind::Integer,      true,  true,  true,  false, false, false, true,  false },
		{ Format::RGB32_FLOAT,       "RGB32_FLOAT",       12, 1, FormatKind::Float,        true,  true,  true,  false, false, false, true,  false },
		{ Format::RGBA32_UINT,       "RGBA32_UINT",       16, 1, FormatKind::Integer,      true,  true,  true,  true,  false, false, false, false },
		{ Format::RGBA32_SINT,       "RGBA32_SINT",       16, 1, FormatKind::Integer,      true,  true,  true,  true,  false, false, true,  false },
		{ Format::RGBA32_FLOAT,      "RGBA32_FLOAT",      16, 1, FormatKind::Float,        true,  true,  true,  true,  false, false, true,  false },
		{ Format::R10G10B10A2_UNORM, "R10G10B10A2_UNORM",  4, 1, FormatKind::Normalized,   true,  true,  true,  true,  false, false, false, false },
		{ Format::R11G11B10_FLOAT,   "R11G11B10_FLOAT",    4, 1, FormatKind::Float,        true,  true,  true,  false, false, false, false, false },
		{ Format::D16,               "D16",                2, 1, FormatKind::DepthStencil, false, false, false, false, true,  false, false, false },
		{ Format::D24S8,             "D24S8",              4, 1, FormatKind::DepthStencil, false, false, false, false, true,  true,  false, false },
		{ Format::D32,               "D32",                4, 1, FormatKind::DepthStencil, false, false, false, false, true,  false, false, false },
		{ Format::D32S8,             "D32S8",              8, 1, FormatKind::DepthStencil, false, false, false, false, true,  true,  false, false },
		{ Format::BC5_UNORM,         "BC5_UNORM",         16, 4, FormatKind::Normalized,   true,  true,  false, false, false, false, false, false },
		{ Format::BC7_UNORM,         "BC7_UNORM",         16, 4, FormatKind::Normalized,   true,  true,  true,  true,  false, false, false, false },
		{ Format::BC7_UNORM_SRGB,    "BC7_UNORM_SRGB",    16, 4, FormatKind::Normalized,   true,  true,  true,  true,  false, false, false, true  },
		{ Format::ASTC_4x4_UNORM,    "ASTC_4x4_UNORM",    16, 4, FormatKind::Normalized,   true,  true,  true,  true,  false, false, false, false },
		{ Format::ASTC_6x6_UNORM,    "ASTC_6x6_UNORM",    16, 6, FormatKind::Normalized,   true,  true,  true,  true,  false, false, false, false },
		{ Format::ASTC_6x6_UNORM_SRGB, "ASTC_6x6_UNORM_SRGB", 16, 6, FormatKind::Normalized, true, true, true,  true,  false, false, false, true  },
	} };

	const FormatInfo& GetFormatInfo(Format format)
	{
		const size_t index = (size_t)format < s_FormatInfo.size() ? (size_t)format : 0;
		return s_FormatInfo[index];
	}

	static Device* s_Device = nullptr;

	Device* CreateDevice(const DeviceDesc& desc)
	{
		// The table is in the enum's order
		for (size_t i = 0; i < s_FormatInfo.size(); i++)
		{
			if ((size_t)s_FormatInfo[i].Format != i)
			{
				Log::GetLogger()->error("RHI: the format table is out of order at {0}", s_FormatInfo[i].Name);
				return nullptr;
			}
		}
		if (s_Device)
		{
			Log::GetLogger()->error("RHI: a device exists already (one per run)");
			return nullptr;
		}
		switch (desc.GraphicsAPI)
		{
#if defined(GRAPHICS_API_VULKAN)
		case GraphicsAPI::VULKAN:
			s_Device = Vulkan::CreateDevice(desc);
			break;
#endif
#if defined(GRAPHICS_API_WEBGPU)
		case GraphicsAPI::WEBGPU:
			s_Device = WebGPU::CreateDevice(desc);
			break;
#endif
#if defined(GRAPHICS_API_D3D12)
		case GraphicsAPI::D3D12:
			s_Device = D3D12::CreateDevice(desc);
			break;
#endif
		default:
			Log::GetLogger()->error("RHI: the graphics API asked for isn't built in");
			return nullptr;
		}
		if (s_Device)
		{
			LogFeatures(*s_Device);
		}
		return s_Device;
	}

	std::vector<GpuDescription> FindGpus(GraphicsAPI api, std::string& reason)
	{
		switch (api)
		{
#if defined(GRAPHICS_API_VULKAN)
		case GraphicsAPI::VULKAN:
			return VulkanSupport::FindGpus(reason);
#endif
#if defined(GRAPHICS_API_WEBGPU)
		case GraphicsAPI::WEBGPU:
			reason = "This computer has no graphics card that WebGPU can use.";
			return WebGPU::ListGpus();
#endif
#if defined(GRAPHICS_API_D3D12)
		case GraphicsAPI::D3D12:
			reason = "This computer has no graphics card that DirectX 12 can use.";
			return D3D12::ListGpus();
#endif
		default:
			reason = "This program was built without that graphics API.";
			return {};
		}
	}

	void DestroyDevice(Device* device)
	{
		if (!device)
		{
			return;
		}
		if (device == s_Device)
		{
			s_Device = nullptr;
		}
		delete device;
	}

	Device* GetDevice()
	{
		return s_Device;
	}
}
