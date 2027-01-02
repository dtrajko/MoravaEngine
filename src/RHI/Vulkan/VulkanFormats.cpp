#include "RHI/Vulkan/VulkanBackend.h"

#include <array>


namespace RHI::Vulkan
{
	struct FormatMapping
	{
		Format Rhi;
		VkFormat Vk;
	};

	static const std::array<FormatMapping, (size_t)Format::COUNT> s_FormatMap = { {
		{ Format::UNKNOWN,           VK_FORMAT_UNDEFINED },
		{ Format::R8_UNORM,          VK_FORMAT_R8_UNORM },
		{ Format::RG8_UNORM,         VK_FORMAT_R8G8_UNORM },
		{ Format::RGBA8_UINT,        VK_FORMAT_R8G8B8A8_UINT },
		{ Format::RGBA8_UNORM,       VK_FORMAT_R8G8B8A8_UNORM },
		{ Format::SRGBA8_UNORM,      VK_FORMAT_R8G8B8A8_SRGB },
		{ Format::BGRA8_UNORM,       VK_FORMAT_B8G8R8A8_UNORM },
		{ Format::SBGRA8_UNORM,      VK_FORMAT_B8G8R8A8_SRGB },
		{ Format::R16_UINT,          VK_FORMAT_R16_UINT },
		{ Format::R16_FLOAT,         VK_FORMAT_R16_SFLOAT },
		{ Format::RG16_FLOAT,        VK_FORMAT_R16G16_SFLOAT },
		{ Format::RGBA16_UINT,       VK_FORMAT_R16G16B16A16_UINT },
		{ Format::RGBA16_FLOAT,      VK_FORMAT_R16G16B16A16_SFLOAT },
		{ Format::R32_UINT,          VK_FORMAT_R32_UINT },
		{ Format::R32_SINT,          VK_FORMAT_R32_SINT },
		{ Format::R32_FLOAT,         VK_FORMAT_R32_SFLOAT },
		{ Format::RG32_SINT,         VK_FORMAT_R32G32_SINT },
		{ Format::RG32_FLOAT,        VK_FORMAT_R32G32_SFLOAT },
		{ Format::RGB32_SINT,        VK_FORMAT_R32G32B32_SINT },
		{ Format::RGB32_FLOAT,       VK_FORMAT_R32G32B32_SFLOAT },
		{ Format::RGBA32_UINT,       VK_FORMAT_R32G32B32A32_UINT },
		{ Format::RGBA32_SINT,       VK_FORMAT_R32G32B32A32_SINT },
		{ Format::RGBA32_FLOAT,      VK_FORMAT_R32G32B32A32_SFLOAT },
		{ Format::R10G10B10A2_UNORM, VK_FORMAT_A2B10G10R10_UNORM_PACK32 },
		{ Format::R11G11B10_FLOAT,   VK_FORMAT_B10G11R11_UFLOAT_PACK32 },
		{ Format::D16,               VK_FORMAT_D16_UNORM },
		{ Format::D24S8,             VK_FORMAT_D24_UNORM_S8_UINT },
		{ Format::D32,               VK_FORMAT_D32_SFLOAT },
		{ Format::D32S8,             VK_FORMAT_D32_SFLOAT_S8_UINT },
		{ Format::BC5_UNORM,         VK_FORMAT_BC5_UNORM_BLOCK },
		{ Format::BC7_UNORM,         VK_FORMAT_BC7_UNORM_BLOCK },
		{ Format::BC7_UNORM_SRGB,    VK_FORMAT_BC7_SRGB_BLOCK },
		{ Format::ASTC_4x4_UNORM,    VK_FORMAT_ASTC_4x4_UNORM_BLOCK },
		{ Format::ASTC_6x6_UNORM,    VK_FORMAT_ASTC_6x6_UNORM_BLOCK },
		{ Format::ASTC_6x6_UNORM_SRGB, VK_FORMAT_ASTC_6x6_SRGB_BLOCK },
	} };

	VkFormat ConvertFormat(Format format)
	{
		const size_t index = (size_t)format;
		return index < s_FormatMap.size() ? s_FormatMap[index].Vk : VK_FORMAT_UNDEFINED;
	}

	Format ConvertFormat(VkFormat format)
	{
		for (const FormatMapping& mapping : s_FormatMap)
		{
			if (mapping.Vk == format)
			{
				return mapping.Rhi;
			}
		}
		return Format::UNKNOWN;
	}

	VkImageAspectFlags GetAspects(Format format)
	{
		const FormatInfo& info = GetFormatInfo(format);
		if (info.HasDepth || info.HasStencil)
		{
			return (info.HasDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (info.HasStencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
		}
		return VK_IMAGE_ASPECT_COLOR_BIT;
	}
}
