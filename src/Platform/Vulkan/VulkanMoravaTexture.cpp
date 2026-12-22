#include "VulkanMoravaTexture.h"

#include "H2M/Core/Base.h"
#include "H2M/Platform/Vulkan/VulkanH2M.h"
#include "H2M/Platform/Vulkan/VulkanContextH2M.h"
#include "H2M/Platform/Vulkan/VulkanImageH2M.h"
#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"
#include "H2M/Renderer/ImageH2M.h"

#include "Core/Log.h"
#include "RHI/RHIDevice.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include <fstream>
#include <exception>
#include <string>

namespace Utils
{
	// H2M::VulkanImage
	VkFormat VulkanImageFormat(H2M::ImageFormatH2M format)
	{
		switch (format)
		{
		case H2M::ImageFormatH2M::RG32F:    return VK_FORMAT_R32G32_SFLOAT;
		case H2M::ImageFormatH2M::RGBA:     return VK_FORMAT_R8G8B8A8_UNORM;
		case H2M::ImageFormatH2M::RGBA16F:  return VK_FORMAT_R16G16B16A16_SFLOAT;
		case H2M::ImageFormatH2M::RGBA32F:  return VK_FORMAT_R32G32B32A32_SFLOAT;
		case H2M::ImageFormatH2M::DEPTH32F: return VK_FORMAT_D32_SFLOAT;
		case H2M::ImageFormatH2M::DEPTH24STENCIL8: return H2M::VulkanContextH2M::GetCurrentDevice()->GetPhysicalDevice()->GetDepthFormat();
		default: break;
		}

		Log::GetLogger()->error("VulkanImageFormat: ImageFormatH2M not supported: '{0}'!", static_cast<int>(format));
		// MORAVA_CORE_ASSERT(false);
		return VK_FORMAT_UNDEFINED;
	}

	static VkSamplerAddressMode VulkanSamplerWrap(H2M::TextureWrapH2M wrap)
	{
		switch (wrap)
		{
		case H2M::TextureWrapH2M::Clamp:   return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		case H2M::TextureWrapH2M::Repeat:  return VK_SAMPLER_ADDRESS_MODE_REPEAT;
		default: break;
		}
		MORAVA_CORE_ASSERT(false, "Unknown wrap mode");
		return (VkSamplerAddressMode)0;
	}

	static VkFilter VulkanSamplerFilter(H2M::TextureFilterH2M filter)
	{
		switch (filter)
		{
		case H2M::TextureFilterH2M::Linear:   return VK_FILTER_LINEAR;
		case H2M::TextureFilterH2M::Nearest:  return VK_FILTER_NEAREST;
		default: break;
		}
		MORAVA_CORE_ASSERT(false, "Unknown filter");
		return (VkFilter)0;
	}

}

VulkanMoravaTexture::VulkanMoravaTexture()
{
	m_Spec.Width = 0;
	m_Spec.Height = 0;
	m_Spec.BitDepth = 0;
	m_Spec.InternalFormat = 0;
	m_Spec.Border = 0;
	m_Spec.Format = 0;
	// m_Spec.Type = GL_UNSIGNED_BYTE;
	m_Spec.FlipVertically = false;
	m_Spec.IsSampler = false;
	// m_Spec.Texture_Wrap_S = GL_REPEAT;
	// m_Spec.Texture_Wrap_T = GL_REPEAT;
	// m_Spec.Texture_Wrap_R = GL_REPEAT;
	// m_Spec.Texture_Min_Filter = GL_LINEAR;
	// m_Spec.Texture_Mag_Filter = GL_LINEAR;
	m_Spec.MipLevel = 0;

	m_Level = 0;
	m_ID = 0;
	m_FileLocation = "";
	m_Buffer = nullptr;
	m_Format = H2M::ImageFormatH2M::RGBA;
}

/**
 * Implementation from Hazel/Platform/Vulkan/VulkanTexture class
 * VulkanTexture2D(const std::string& path, bool srgb = false, TextureWrap wrap = TextureWrap::Clamp);
 **/
VulkanMoravaTexture::VulkanMoravaTexture(const char* fileLoc, bool flipVert, bool isSampler, int filter)
	: VulkanMoravaTexture()
{
	m_FileLocation = fileLoc;

	int width, height, channels;
	stbi_set_flip_vertically_on_load(1);
	m_ImageData.Data = stbi_load(fileLoc, &width, &height, &channels, 4);
	m_ImageData.Size = width * height * 4;
	if (!m_ImageData.Data)
	{
		Log::GetLogger()->error("VulkanMoravaTexture: Failed to load image!");
	}
	m_Width = width;
	m_Height = height;
	m_Channels = channels;

	if (channels != 4 && channels != 3) {
		return;
	}

	MORAVA_CORE_ASSERT(channels == 4 || channels == 3);
	// MORAVA_CORE_ASSERT(channels == 4);

	//	Ref<VulkanTexture2D> instance = this;
	//	HazelRenderer::Submit([instance]() mutable
	//	{
	//		instance->Invalidate();
	//	});

	Invalidate();
}

VulkanMoravaTexture::VulkanMoravaTexture(const char* fileLoc, uint32_t width, uint32_t height, bool isSampler, int filter)
	: VulkanMoravaTexture()
{
	m_FileLocation = fileLoc;
	m_Spec.Width = width;
	m_Spec.Height = height;
	m_Spec.IsSampler = isSampler;
	m_Spec.BitDepth = 4;
	m_Spec.Texture_Min_Filter = filter;
	m_Spec.Texture_Mag_Filter = filter;

	m_Buffer = new unsigned char[m_Spec.Width * m_Spec.Height * m_Spec.BitDepth];

	if (!m_Spec.IsSampler)
	{
		stbi_image_free(m_Buffer);
	}
}

/**
* Constructor for a fully customizable 2D texture
*/
VulkanMoravaTexture::VulkanMoravaTexture(const char* fileLoc, Specification spec)
	: VulkanMoravaTexture()
{
	m_FileLocation = fileLoc;

	m_Spec.InternalFormat     = spec.InternalFormat;
	m_Spec.Width              = spec.Width;
	m_Spec.Height             = spec.Height;
	m_Spec.Border             = spec.Border;
	m_Spec.Format             = spec.Format;
	m_Spec.Type               = spec.Type;
	m_Spec.Texture_Wrap_S     = spec.Texture_Wrap_S;
	m_Spec.Texture_Wrap_T     = spec.Texture_Wrap_T;
	m_Spec.Texture_Wrap_R     = spec.Texture_Wrap_R;
	m_Spec.Texture_Min_Filter = spec.Texture_Min_Filter;
	m_Spec.Texture_Mag_Filter = spec.Texture_Mag_Filter;
	m_Spec.MipLevel           = spec.MipLevel;
	m_Spec.FlipVertically     = spec.FlipVertically;
	m_Spec.BitDepth           = spec.BitDepth;
	m_Spec.IsSampler          = spec.IsSampler;
	m_Spec.Samples            = spec.Samples;
	m_Spec.IsMultisample      = spec.IsMultisample;
	m_Spec.IsSRGB             = spec.IsSRGB;

	Load(m_Spec.FlipVertically);
}

/**
 * Invalidate method is copied from the Hazel/Platform/Vulkan/VulkanTexture class
 */
void VulkanMoravaTexture::Invalidate()
{
	// One level of 8-bit RGBA pixels, sampled between command lists (its resting state)
	RHI::TextureDesc desc;
	desc.Width = m_Width;
	desc.Height = m_Height;
	desc.Format = RHI::Format::RGBA8_UNORM;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = m_FileLocation ? m_FileLocation : "Morava texture";
	m_Texture = RHI::GetDevice()->CreateTexture(desc);
	if (!m_Texture || (size_t)m_ImageData.Size < (size_t)m_Width * m_Height * 4)
	{
		return;
	}
	RHI::CommandListHandle commandList = RHI::GetDevice()->CreateCommandList();
	commandList->Open();
	commandList->WriteTexture(m_Texture.Get(), 0, 0, m_ImageData.Data, (size_t)m_Width * 4, 0);
	commandList->Close();
	RHI::GetDevice()->ExecuteCommandList(commandList.Get());

	// Store current layout for later reuse
	m_DescriptorImageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
	// CREATE TEXTURE SAMPLER
	////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
	// Create a texture sampler
	// In Vulkan textures are accessed by samplers
	// This separates all the sampling information from the texture data. This means you could have multiple sampler objects for the same texture with different settings
	// Note: Similar to the samplers available with OpenGL 3.3
	RHI::SamplerDesc samplerDesc;
	samplerDesc.MagFilter = false;
	samplerDesc.AddressU = samplerDesc.AddressV = samplerDesc.AddressW = RHI::SamplerAddressMode::Wrap;
	samplerDesc.MaxLod = 1.0f;
	samplerDesc.BorderColor = RHI::Color(1.0f, 1.0f, 1.0f, 1.0f);
	samplerDesc.DebugName = "Morava texture";
	m_DescriptorImageInfo.sampler = H2M::VulkanShaderH2M::GetSampler(samplerDesc); // shared: not destroyed here

	// The view of its level
	m_DescriptorImageInfo.imageView = RHI::Vulkan::GetVkImageView(m_Texture.Get());
}

bool VulkanMoravaTexture::Load(bool flipVert)
{
	if (m_Buffer)
	{
		Log::GetLogger()->info("Texture '{0}' already loaded. Skipping...", m_FileLocation);
		return true;
	}

	stbi_set_flip_vertically_on_load(flipVert ? 1 : 0);

	if (stbi_is_hdr(m_FileLocation))
	{
		Log::GetLogger()->info("Loading an HDR texture '{0}'", m_FileLocation);
		m_Buffer = (byte*)stbi_loadf(m_FileLocation, (int*)&m_Spec.Width, (int*)&m_Spec.Height, &m_Spec.BitDepth, 0);
		m_Format = H2M::ImageFormatH2M::RGBA16F;
	}
	else
	{
		m_Buffer = stbi_load(m_FileLocation, (int*)&m_Spec.Width, (int*)&m_Spec.Height, &m_Spec.BitDepth, 0);
		m_Format = H2M::ImageFormatH2M::RGBA;
	}

	if (!m_Buffer)
	{
		std::string message = "ERROR: Texture failed to load '" + std::string(m_FileLocation) + "'";
		throw std::runtime_error(message.c_str());
	}

	CreateAPISpecific();

	float fileSize = GetFileSize(m_FileLocation) / (1024.0f * 1024.0f);
	Log::GetLogger()->info("Loading texture '{0}' [ID={1}, size={2} MB]", m_FileLocation, m_ID, fileSize);

	if (!m_Spec.IsSampler)
		stbi_image_free(m_Buffer);

	return true;
}

void VulkanMoravaTexture::CreateAPISpecific()
{
	Log::GetLogger()->error("VulkanMoravaTexture::CreateAPISpecific method not yet implemented!");
}

void VulkanMoravaTexture::Save()
{
	CreateAPISpecific();
	stbi_write_png(m_FileLocation, m_Spec.Width, m_Spec.Height, m_Spec.BitDepth, m_Buffer, m_Spec.Width * m_Spec.BitDepth);
}

int VulkanMoravaTexture::GetRed(int x, int z)
{
	return (int)m_Buffer[((z * m_Spec.Width + x) * m_Spec.BitDepth) + 0];
}

int VulkanMoravaTexture::GetGreen(int x, int z)
{
	return (int)m_Buffer[((z * m_Spec.Width + x) * m_Spec.BitDepth) + 1];
}

int VulkanMoravaTexture::GetBlue(int x, int z)
{
	return (int)m_Buffer[((z * m_Spec.Width + x) * m_Spec.BitDepth) + 2];

}

int VulkanMoravaTexture::GetAlpha(int x, int z)
{
	return (int)m_Buffer[((z * m_Spec.Width + x) * m_Spec.BitDepth) + 3];
}

void VulkanMoravaTexture::SetPixel(int x, int z, glm::ivec4 pixel)
{
	SetRed(  x, z, pixel.x);
	SetGreen(x, z, pixel.y);
	SetBlue( x, z, pixel.z);
	SetAlpha(x, z, pixel.w);
}

void VulkanMoravaTexture::SetRed(int x, int z, int value)
{
	m_Buffer[((z * m_Spec.Width + x) * m_Spec.BitDepth) + 0] = value;
}

void VulkanMoravaTexture::SetGreen(int x, int z, int value)
{
	m_Buffer[((z * m_Spec.Width + x) * m_Spec.BitDepth) + 1] = value;
}

void VulkanMoravaTexture::SetBlue(int x, int z, int value)
{
	m_Buffer[((z * m_Spec.Width + x) * m_Spec.BitDepth) + 2] = value;
}

void VulkanMoravaTexture::SetAlpha(int x, int z, int value)
{
	m_Buffer[((z * m_Spec.Width + x) * m_Spec.BitDepth) + 3] = value;
}

void VulkanMoravaTexture::GenerateMips(bool readonly)
{
	// (one level: nothing to make; the texture rests sampled)
	if (!m_Texture)
	{
		return;
	}
	RHI::CommandListHandle commandList = RHI::GetDevice()->CreateCommandList();
	commandList->Open();
	commandList->GenerateMips(m_Texture.Get());
	commandList->Close();
	RHI::GetDevice()->ExecuteCommandList(commandList.Get());
}

void VulkanMoravaTexture::Bind(uint32_t textureSlot) const
{
	Log::GetLogger()->error("VulkanMoravaTexture::Bind - method not yet implemented!");
}

void VulkanMoravaTexture::Unbind()
{
	Log::GetLogger()->error("VulkanMoravaTexture::Unbind - method not yet implemented!");
}

float VulkanMoravaTexture::GetFileSize(const char* filename)
{
	struct stat stat_buf;
	int rc = stat(filename, &stat_buf);
	return rc == 0 ? (float) stat_buf.st_size : -1.0f;
}

void VulkanMoravaTexture::Clear()
{
	if (m_Spec.IsSampler)
	{
		stbi_image_free(m_Buffer);
	}

	m_ID = 0;
	m_Spec.Width = 0;
	m_Spec.Height = 0;
	m_Spec.BitDepth = 0;
	m_FileLocation = "";
}

uint32_t VulkanMoravaTexture::CalculateMipMapCount(uint32_t width, uint32_t height)
{
	uint32_t levels = 1;
	while ((width | height) >> levels)
	{
		levels++;
	}

	return levels;
}

uint32_t VulkanMoravaTexture::GetMipLevelCount()
{
	return CalculateMipMapCount(m_Spec.Width, m_Spec.Height);
}

std::pair<uint32_t, uint32_t> VulkanMoravaTexture::GetMipSize(uint32_t mip) const
{
	Log::GetLogger()->error("VulkanMoravaTexture::GetMipSize({0}) - method not implemented!", mip);
	return std::pair<uint32_t, uint32_t>();
}

VulkanMoravaTexture::~VulkanMoravaTexture()
{
	Clear();
}
