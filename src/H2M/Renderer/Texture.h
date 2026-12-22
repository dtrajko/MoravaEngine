/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Asset/AssetH2M.h"
#include "H2M/Core/Base.h"
#include "H2M/Core/ByteBuffer.h"
#include "H2M/Core/Ref.h"
#include "H2M/Renderer/Image.h"
#include "H2M/Renderer/RendererTypes.h"

#include <glm/glm.hpp>

namespace RHI
{
	class Buffer;
	class Texture;
}



namespace H2M
{

	enum class TextureFormat
	{
		None    = 0,
		RGB     = 1,
		RGBA    = 2,
		Float16 = 3
	};

	enum class TextureType
	{
		None = 0,
		Texture2D,
		TextureCube
	};

	class Texture : public AssetH2M
	{
	public:
		virtual ~Texture() {}

		// The RHI's object behind it (the Vulkan build's; null on the old graphics APIs): what the RHI's passes bind
		virtual RHI::Texture* GetRHITexture() const { return nullptr; }

		virtual void Bind(uint32_t slot = 0) const = 0;

		virtual ImageFormat GetFormat() const = 0;
		virtual uint32_t GetWidth() const = 0;
		virtual uint32_t GetHeight() const = 0;
		virtual uint32_t GetMipLevelCount() const = 0;
		virtual std::pair<uint32_t, uint32_t> GetMipSize(uint32_t mip) const = 0;

		virtual uint64_t GetHash() const = 0;

		virtual TextureType GetType() const = 0;

		virtual bool operator==(const Texture& other) const = 0;

		virtual uint32_t GetID() const = 0;

		// virtual uint32_t GetRendererID() const = 0; // Removed in Hazel Live 18.03.2021 #2
		// static uint32_t CalculateMipMapCount(uint32_t width, uint32_t height); // Removed in Hazel Live 18.03.2021 #2

		virtual void SetData(void* data, uint32_t size);

		static uint32_t GetBPP(ImageFormat format);
	};

	class Texture2D : public Texture
	{
	public:
		static Ref<Texture2D> Create(ImageFormat format, uint32_t width, uint32_t height, const void* data = nullptr);
		static Ref<Texture2D> Create(const std::string& path, bool srgb = false);
		static Ref<Texture2D> Create(const std::string& path, TextureProperties properties = TextureProperties());
		// static Ref<Texture2D> Create(ImageFormat format, uint32_t width, uint32_t height, TextureWrap wrap = TextureWrap::Clamp);

		virtual Ref<Image2D> GetImage() const = 0;

		virtual void Lock() = 0;
		virtual void Unlock() = 0;

		virtual ByteBuffer GetWriteableBuffer() = 0;

		// virtual void Resize(uint32_t width, uint32_t height) = 0; // method removed in Hazel Live 18.03.2021 #2

		virtual bool Loaded() const = 0;

		virtual std::string GetPath() const = 0;
		// The file a texture made from pixels stands for (a render texture's .mrtex): what materials save and look it up by
		virtual void SetPath(const std::string& /*path*/) {}

		// A cooked texture keeps no pixels: the average of its source's, made when it was cooked. False: read the pixels
		virtual bool GetCookedAverageColor(glm::vec4& /*average*/) const { return false; }

		virtual TextureType GetType() const override { return TextureType::Texture2D; }

		// The texture's ID in the user interface (an ImTextureID for ImGui::Image; 0: none)
		virtual uint64_t GetImTextureID();
	};

	class TextureCube : public Texture
	{
	public:
		static Ref<TextureCube> Create(ImageFormat format, uint32_t width, uint32_t height, const void* data = nullptr);
		static Ref<TextureCube> Create(const std::string& path);

		// Used only by the OpenGL EnvMap scene. Scheduled for removal.
		static Ref<TextureCube> Create(ImageFormat format, uint32_t width, uint32_t height, bool notUsed);

		virtual std::string GetPath() const = 0;

		virtual TextureType GetType() const override { return TextureType::TextureCube; }

		// temp debug variable
		bool m_MipsGenerated = false;

	};

}
