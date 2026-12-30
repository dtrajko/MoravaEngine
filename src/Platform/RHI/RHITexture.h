#pragma once

#include "Renderer/Resources/Texture.h"
#include "RHI/RHIResources.h"

#include <memory>
#include <string>


namespace TextureCook { struct CookedTexture; }

/**
 * The renderer's textures on the RHI, whichever graphics API is behind it (docs/rendering/RHI_Plan.html, W1.3). Loaded from a
 * file or a mounted pack, made from pixels, or from a cooked texture's compressed blocks. Between command lists all its mip
 * levels are sampled (ResourceStates::ShaderResource).
 */
class RHITexture2D : public Texture2D
{
public:
	RHITexture2D(const std::string& path, bool srgb);
	RHITexture2D(const std::string& path, const TextureProperties& properties);
	// data: the first level's pixels (null: zeros)
	RHITexture2D(ImageFormat format, uint32_t width, uint32_t height, const void* data);
	// Compressed blocks with all their mips (Assets/TextureCook); path is its source file
	RHITexture2D(const std::string& path, const TextureCook::CookedTexture& cooked);

	// The same map with other levels, or decoded (ResourceManager::SetReducedMaterialMaps): whoever holds this texture has the new one,
	// and its binding sets are to be made again (Renderer::SetReducedTextures)
	void Replace(const TextureCook::CookedTexture& cooked);
	void Replace(ImageFormat format, uint32_t width, uint32_t height, const void* data);
	// Only the pixels stay, for the CPU (GetWriteableBuffer): the GPU doesn't need it any more
	void ReleaseTexture();

	// Whether the device can sample this cooked texture: it has the block formats, and takes the size (WebGPU: whole blocks)
	static bool IsSupported(const TextureCook::CookedTexture& cooked);

	RHI::Texture* GetRHITexture() const override { return m_Texture.Get(); }

	void Bind(uint32_t slot = 0) const override { (void)slot; }
	void Lock() override {}
	void Unlock() override {}

	ImageFormat GetFormat() const override { return m_Format; }
	uint32_t GetWidth() const override { return m_Width; }
	uint32_t GetHeight() const override { return m_Height; }
	uint32_t GetMipLevelCount() const override { return m_Texture ? m_Texture->GetDesc().MipLevels : 1; }
	std::pair<uint32_t, uint32_t> GetMipSize(uint32_t mip) const override;

	Ref<Image2D> GetImage() const override { return m_Image; }
	// The first level's pixels, kept for the CPU (the texture's: not to be released). A cooked texture has none
	ByteBuffer GetWriteableBuffer() override { return ByteBuffer(m_Pixels.get(), m_PixelsSize); }
	bool GetCookedAverageColor(glm::vec4& average) const override;

	bool Loaded() const override { return true; }
	std::string GetPath() const override { return m_Path; }
	void SetPath(const std::string& path) override { m_Path = path; }

	uint64_t GetHash() const override { return (uint64_t)m_Texture.Get(); }
	uint32_t GetID() const override { return 0; } // (OpenGL's)
	// The texture's image in the user interface (RHI::ImGuiRenderer), asked for every frame it is shown; 0 without one (the player)
	uint64_t GetImTextureID() override;

	bool operator==(const Texture& other) const override { return this == &other; }

private:
	bool LoadFile(const std::string& path, bool srgb);
	void CreateTexture();
	void CreateImage(const std::string& debugName);

	std::string m_Path;
	ImageFormat m_Format = ImageFormat::None;
	uint32_t m_Width = 0;
	uint32_t m_Height = 0;

	std::unique_ptr<void, void (*)(void*)> m_Pixels;
	uint32_t m_PixelsSize = 0;

	bool m_IsCooked = false;
	glm::vec4 m_CookedAverage = glm::vec4(1.0f);

	RHI::TextureHandle m_Texture;
	Ref<Image2D> m_Image;
};

/**
 * A cube map that compute shaders write (the environment maps) and the passes sample. Between command lists it is in
 * ResourceStates::Storage until the renderer puts it into another state.
 */
class RHITextureCube : public TextureCube
{
public:
	// data: the first level's pixels, face after face (null: undefined)
	RHITextureCube(ImageFormat format, uint32_t width, uint32_t height, const void* data = nullptr);

	RHI::Texture* GetRHITexture() const override { return m_Texture.Get(); }

	void Bind(uint32_t slot = 0) const override { (void)slot; }

	ImageFormat GetFormat() const override { return m_Format; }
	uint32_t GetWidth() const override { return m_Width; }
	uint32_t GetHeight() const override { return m_Height; }
	uint32_t GetMipLevelCount() const override { return m_Texture ? m_Texture->GetDesc().MipLevels : 1; }
	std::pair<uint32_t, uint32_t> GetMipSize(uint32_t mip) const override;

	std::string GetPath() const override { return {}; }
	uint64_t GetHash() const override { return (uint64_t)m_Texture.Get(); }
	uint32_t GetID() const override { return 0; } // (OpenGL's)

	bool operator==(const Texture& other) const override { return this == &other; }

private:
	ImageFormat m_Format = ImageFormat::None;
	uint32_t m_Width = 0;
	uint32_t m_Height = 0;
	RHI::TextureHandle m_Texture;
};
