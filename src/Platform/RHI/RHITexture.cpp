#include "RHITexture.h"

#include "Assets/AssetFiles.h"
#include "Assets/TextureCook.h"
#include "Core/EnginePaths.h"
#include "Core/Log.h"
#include "Platform/RHI/RHIImage2D.h"
#include "RHI/RHIDevice.h"

#include "stb_image.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <vector>


namespace
{
	RHI::Format GetRHIFormat(ImageFormat format)
	{
		switch (format)
		{
			case ImageFormat::RGBA:     return RHI::Format::RGBA8_UNORM;
			case ImageFormat::SRGB:     return RHI::Format::SRGBA8_UNORM; // 4 channels, like RGBA
			case ImageFormat::RGBA16F:  return RHI::Format::RGBA16_FLOAT;
			case ImageFormat::RGBA32F:  return RHI::Format::RGBA32_FLOAT;
			case ImageFormat::BC7:      return RHI::Format::BC7_UNORM;
			case ImageFormat::BC7_SRGB: return RHI::Format::BC7_UNORM_SRGB;
			case ImageFormat::BC5:      return RHI::Format::BC5_UNORM;
			case ImageFormat::ASTC_4x4: return RHI::Format::ASTC_4x4_UNORM;
			case ImageFormat::ASTC_6x6: return RHI::Format::ASTC_6x6_UNORM;
			case ImageFormat::ASTC_6x6_SRGB: return RHI::Format::ASTC_6x6_UNORM_SRGB;
			default: break;
		}
		Log::GetLogger()->error("RHITexture: image format {0} isn't supported", static_cast<int>(format));
		MORAVA_CORE_ASSERT(false);
		return RHI::Format::UNKNOWN;
	}

	// Commands of their own list, run at once (before the frame's)
	template<typename Record>
	void Execute(const Record& record)
	{
		RHI::CommandListHandle commandList = RHI::GetDevice()->CreateCommandList();
		commandList->Open();
		record(commandList.Get());
		commandList->Close();
		RHI::GetDevice()->ExecuteCommandList(commandList.Get());
	}

	std::pair<uint32_t, uint32_t> GetLevelSize(uint32_t width, uint32_t height, uint32_t mip)
	{
		return { std::max(width >> mip, 1u), std::max(height >> mip, 1u) };
	}

	// An image from the disk, or from a mounted pack's bytes; 4 channels
	class ImageFile
	{
	public:
		explicit ImageFile(const std::string& path)
			: m_Path(path)
		{
			m_InPack = AssetFiles::IsPackMounted() && AssetFiles::Read(path, m_Bytes);
		}

		bool IsHdr() const
		{
			return m_InPack ? stbi_is_hdr_from_memory(m_Bytes.data(), (int)m_Bytes.size()) != 0 : stbi_is_hdr(m_Path.c_str()) != 0;
		}

		float* LoadHdr(int& width, int& height) const
		{
			int channels = 0;
			return m_InPack ? stbi_loadf_from_memory(m_Bytes.data(), (int)m_Bytes.size(), &width, &height, &channels, 4) : stbi_loadf(m_Path.c_str(), &width, &height, &channels, 4);
		}

		stbi_uc* Load(int& width, int& height) const
		{
			int channels = 0;
			return m_InPack ? stbi_load_from_memory(m_Bytes.data(), (int)m_Bytes.size(), &width, &height, &channels, 4) : stbi_load(m_Path.c_str(), &width, &height, &channels, 4);
		}

	private:
		std::string m_Path;
		std::vector<uint8_t> m_Bytes;
		bool m_InPack = false;
	};
}

// ---- Texture2D

RHITexture2D::RHITexture2D(const std::string& path, bool srgb)
	: m_Path(path), m_Pixels(nullptr, &stbi_image_free)
{
	if (!LoadFile(path, srgb))
	{
		Log::GetLogger()->error("Failed to load image '{0}'!", path);
		throw std::runtime_error("Failed to load image '" + path + "'!");
	}
	CreateTexture();
	CreateImage(path);
}

RHITexture2D::RHITexture2D(const std::string& path, const TextureProperties& properties)
	: m_Path(path), m_Pixels(nullptr, &stbi_image_free)
{
	if (!LoadFile(path, properties.SRGB))
	{
		Log::GetLogger()->error("Failed to load image '{0}'!", path);
		if (!LoadFile(RESOURCES_DIR "/Textures/ErrorTexture.png", properties.SRGB))
		{
			throw std::runtime_error("Failed to load image '" + path + "'!");
		}
	}
	CreateTexture();
	CreateImage(properties.DebugName.empty() ? path : properties.DebugName);
}

RHITexture2D::RHITexture2D(ImageFormat format, uint32_t width, uint32_t height, const void* data)
	: m_Format(format), m_Width(width), m_Height(height), m_Pixels(nullptr, &std::free)
{
	m_PixelsSize = width * height * RHI::GetFormatInfo(GetRHIFormat(format)).BytesPerBlock;
	m_Pixels.reset(std::calloc(m_PixelsSize, 1));
	if (data && m_Pixels)
	{
		std::memcpy(m_Pixels.get(), data, m_PixelsSize);
	}
	CreateTexture();
	CreateImage("Texture");
}

RHITexture2D::RHITexture2D(const std::string& path, const TextureCook::CookedTexture& cooked)
	: m_Path(path), m_Pixels(nullptr, &std::free)
{
	Replace(cooked);
}

void RHITexture2D::Replace(const TextureCook::CookedTexture& cooked)
{
	m_Width = cooked.Width;
	m_Height = cooked.Height;
	m_Pixels.reset();
	m_PixelsSize = 0;
	m_IsCooked = true;
	m_CookedAverage = cooked.Average;
	switch (cooked.Format)
	{
		case TextureCook::BlockFormat::BC7:      m_Format = ImageFormat::BC7; break;
		case TextureCook::BlockFormat::BC7_SRGB: m_Format = ImageFormat::BC7_SRGB; break;
		case TextureCook::BlockFormat::BC5:      m_Format = ImageFormat::BC5; break;
		case TextureCook::BlockFormat::ASTC_4x4: m_Format = ImageFormat::ASTC_4x4; break;
		case TextureCook::BlockFormat::ASTC_6x6: m_Format = ImageFormat::ASTC_6x6; break;
		case TextureCook::BlockFormat::ASTC_6x6_SRGB: m_Format = ImageFormat::ASTC_6x6_SRGB; break;
	}

	RHI::TextureDesc desc;
	desc.Width = m_Width;
	desc.Height = m_Height;
	desc.MipLevels = (uint32_t)cooked.Levels.size();
	desc.Format = GetRHIFormat(m_Format);
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = m_Path;
	m_Texture = RHI::GetDevice()->CreateTexture(desc);
	if (m_Texture)
	{
		// Every level from the cooked blocks (rows of 4 x 4 or 6 x 6 texels, 16 bytes a block)
		const RHI::FormatInfo& info = RHI::GetFormatInfo(desc.Format);
		Execute([&](RHI::CommandList* commandList)
		{
			for (uint32_t i = 0; i < desc.MipLevels; i++)
			{
				const TextureCook::CookedLevel& level = cooked.Levels[i];
				commandList->WriteTexture(m_Texture.Get(), 0, i, cooked.Bytes.data() + level.Offset, (size_t)((level.Width + info.BlockSize - 1) / info.BlockSize) * info.BytesPerBlock, 0);
			}
		});
	}
	CreateImage(m_Path);
}

void RHITexture2D::Replace(ImageFormat format, uint32_t width, uint32_t height, const void* data)
{
	m_Format = format;
	m_Width = width;
	m_Height = height;
	m_IsCooked = false;
	m_PixelsSize = width * height * RHI::GetFormatInfo(GetRHIFormat(format)).BytesPerBlock;
	m_Pixels = std::unique_ptr<void, void (*)(void*)>(std::malloc(m_PixelsSize), &std::free);
	if (m_Pixels)
	{
		std::memcpy(m_Pixels.get(), data, m_PixelsSize);
	}
	CreateTexture();
	CreateImage(m_Path);
}

void RHITexture2D::ReleaseTexture()
{
	m_Texture = nullptr; // (freed after the frames in flight)
	m_Image = Ref<Image2D>();
}

bool RHITexture2D::IsSupported(const TextureCook::CookedTexture& cooked)
{
	const RHI::Device* device = RHI::GetDevice();
	if (TextureCook::IsASTC(cooked.Format))
	{
		return device->QueryFeatureSupport(RHI::Feature::TextureCompressionASTC);
	}
	return device->QueryFeatureSupport(RHI::Feature::TextureCompressionBC) &&
		(device->GetGraphicsAPI() == RHI::GraphicsAPI::VULKAN || (cooked.Width % 4 == 0 && cooked.Height % 4 == 0));
}

bool RHITexture2D::LoadFile(const std::string& path, bool srgb)
{
	int width = 0, height = 0;
	const ImageFile image(path);
	if (image.IsHdr())
	{
		// The full dynamic range (stbi_load would clamp to 8 bits); equirectangular maps are not flipped.
		// The flip flag is global stb state, so it is set explicitly here (the branch below turns it on)
		stbi_set_flip_vertically_on_load(0);
		m_Pixels.reset(image.LoadHdr(width, height));
		m_PixelsSize = (uint32_t)width * height * 4 * sizeof(float);
		m_Format = ImageFormat::RGBA32F;
	}
	else
	{
		stbi_set_flip_vertically_on_load(1);
		m_Pixels.reset(image.Load(width, height));
		m_PixelsSize = (uint32_t)width * height * 4;
		// Color textures (e.g. albedo) are sRGB encoded: an sRGB format makes the GPU convert them to linear when sampled
		m_Format = srgb ? ImageFormat::SRGB : ImageFormat::RGBA;
	}
	m_Width = (uint32_t)width;
	m_Height = (uint32_t)height;
	return m_Pixels != nullptr;
}

// 32-bit floats as 16-bit ones, the largest of those at most (no infinity)
static std::vector<uint16_t> ConvertToHalf(const float* pixels, size_t count)
{
	std::vector<uint16_t> halves(count);
	for (size_t i = 0; i < count; i++)
	{
		halves[i] = glm::packHalf1x16(std::clamp(pixels[i], -65504.0f, 65504.0f));
	}
	return halves;
}

// The pixels into the first level, the smaller levels made from it
void RHITexture2D::CreateTexture()
{
	RHI::Device* device = RHI::GetDevice();
	RHI::TextureDesc desc;
	desc.Width = m_Width;
	desc.Height = m_Height;
	desc.Format = GetRHIFormat(m_Format);
	// 32-bit floats aren't filtered on every device (RHI::Feature::Float32Filter): 16-bit ones there. The kept pixels stay
	const bool asHalf = desc.Format == RHI::Format::RGBA32_FLOAT &&
		(device->QueryFormatSupport(desc.Format) & RHI::FormatSupport::ShaderSample) == RHI::FormatSupport::None;
	if (asHalf)
	{
		desc.Format = RHI::Format::RGBA16_FLOAT;
	}
	desc.MipLevels = Utils::CalculateMipCount(m_Width, m_Height);
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = m_Path.empty() ? std::string("Texture") : m_Path;
	m_Texture = device->CreateTexture(desc);
	if (!m_Texture || !m_Pixels)
	{
		return;
	}
	std::vector<uint16_t> halves;
	if (asHalf)
	{
		halves = ConvertToHalf(reinterpret_cast<const float*>(m_Pixels.get()), (size_t)m_Width * m_Height * 4);
	}
	const void* pixels = asHalf ? (const void*)halves.data() : (const void*)m_Pixels.get();
	Execute([&](RHI::CommandList* commandList)
	{
		commandList->WriteTexture(m_Texture.Get(), 0, 0, pixels, (size_t)m_Width * RHI::GetFormatInfo(desc.Format).BytesPerBlock, 0);
		if (desc.MipLevels > 1)
		{
			commandList->GenerateMips(m_Texture.Get());
		}
	});
}

void RHITexture2D::CreateImage(const std::string& debugName)
{
	ImageSpecification specification;
	specification.Format = m_Format;
	specification.Width = m_Width;
	specification.Height = m_Height;
	specification.Mips = GetMipLevelCount();
	specification.DebugName = debugName;
	Ref<RHIImage2D> image = Ref<RHIImage2D>::Create(specification);
	image->SetTexture(m_Texture);
	m_Image = image;
}

std::pair<uint32_t, uint32_t> RHITexture2D::GetMipSize(uint32_t mip) const
{
	return GetLevelSize(m_Width, m_Height, mip);
}

bool RHITexture2D::GetCookedAverageColor(glm::vec4& average) const
{
	if (m_IsCooked)
	{
		average = m_CookedAverage;
	}
	return m_IsCooked;
}

uint64_t RHITexture2D::GetImTextureID()
{
	RHI::Device* device = RHI::GetDevice();
	RHI::ImGuiRenderer* ui = device ? device->GetImGuiRenderer() : nullptr;
	return ui && m_Texture ? ui->GetTextureId(m_Texture.Get()) : 0;
}

// ---- TextureCube

RHITextureCube::RHITextureCube(ImageFormat format, uint32_t width, uint32_t height, const void* data)
	: m_Format(format), m_Width(width), m_Height(height)
{
	RHI::TextureDesc desc;
	desc.Width = width;
	desc.Height = height;
	desc.ArraySize = 6;
	desc.MipLevels = Utils::CalculateMipCount(width, height);
	desc.Dimension = RHI::TextureDimension::TextureCube;
	desc.Format = GetRHIFormat(format);
	desc.IsStorage = true;
	desc.DebugName = "Cube texture";
	m_Texture = RHI::GetDevice()->CreateTexture(desc);
	if (!m_Texture)
	{
		return;
	}
	Execute([&](RHI::CommandList* commandList)
	{
		commandList->BeginTrackingTextureState(m_Texture.Get(), RHI::AllSubresources, RHI::ResourceStates::Unknown); // (new)
		if (data)
		{
			const size_t rowPitch = (size_t)width * RHI::GetFormatInfo(desc.Format).BytesPerBlock;
			for (uint32_t face = 0; face < 6; face++)
			{
				commandList->WriteTexture(m_Texture.Get(), face, 0, (const uint8_t*)data + face * rowPitch * height, rowPitch, 0);
			}
		}
		// Filled: only read from here on. Empty: for a compute shader to write (Renderer::CreateEnvironmentMap)
		const RHI::ResourceStates state = data ? RHI::ResourceStates::ShaderResource : RHI::ResourceStates::Storage;
		commandList->SetTextureState(m_Texture.Get(), RHI::AllSubresources, state);
		commandList->CommitBarriers();
		if (data)
		{
			commandList->SetPermanentTextureState(m_Texture.Get(), state);
		}
	});
}

std::pair<uint32_t, uint32_t> RHITextureCube::GetMipSize(uint32_t mip) const
{
	return GetLevelSize(m_Width, m_Height, mip);
}
