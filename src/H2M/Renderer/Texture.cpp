#include "Texture.h"

#if defined(GRAPHICS_API_OPENGL)
#include "H2M/Platform/OpenGL/OpenGLTextureH2M.h"
#include "H2M/Platform/OpenGL/OpenGLTexture2D_Hazel2D.h"
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Platform/Vulkan/VulkanTextureH2M.h"
#endif
#include "RendererAPI.h"

#include "Core/Util.h"
#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11Texture2D.h"
#include "Platform/DX11/DX11TextureCube.h"
#endif

#include "imgui.h"


namespace H2M
{

	Ref<Texture2D> Texture2D::Create(ImageFormat format, uint32_t width, uint32_t height, const void* data)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:   return Ref<Texture2D>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL: return Ref<OpenGLTexture2D_Hazel2D>::Create(width, height);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: return Ref<VulkanTexture2D_H2M>::Create(format, width, height, data);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:   return Ref<DX11Texture2D>::Create(format, width, height, data);
#endif
			default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<Texture2D>();
	}

	Ref<Texture2D> Texture2D::Create(const std::string& path, bool srgb)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:   return Ref<Texture2D>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL: return Ref<OpenGLTexture2D_H2M>::Create(path, srgb);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: return Ref<VulkanTexture2D_H2M>::Create(path, srgb);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:   return Ref<DX11Texture2D>::Create(path, srgb);
#endif
			default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<Texture2D>();
	}

	Ref<Texture2D> Texture2D::Create(const std::string& path, TextureProperties properties)
	{
		switch (RendererAPI::Current())
		{
		case RendererAPIType::None: return Ref<Texture2D>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: return Ref<OpenGLTexture2D_H2M>::Create(path, properties);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return Ref<VulkanTexture2D_H2M>::Create(path, properties);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11: return Ref<DX11Texture2D>::Create(path, properties);
#endif
		default: break;
		}
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<Texture2D>();
	}

	/**** BEGIN Method removed in Vulkan branch ****
	Ref<Texture2D> Texture2D::Create(ImageFormat format, uint32_t width, uint32_t height, TextureWrap wrap)
	{
		switch (RendererAPI::Current())
		{
		case RendererAPIType::None:   return Ref<Texture2D>();
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: return Ref<OpenGLTexture2D>::Create(format, width, height, wrap);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return Ref<VulkanTexture2D>::Create(format, width, height, wrap);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:   return Ref<DX11Texture2D>::Create(format, width, height, wrap);
#endif
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		HZ_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<Texture2D>();
	}
	 **** END Method removed in Vulkan branch ****/

	uint64_t Texture2D::GetImTextureID()
	{
		return (uint64_t)GetID(); // OpenGL's ImGui backend: the texture's name
	}

	Ref<TextureCube> TextureCube::Create(ImageFormat format, uint32_t width, uint32_t height, const void* data)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:   return Ref<TextureCube>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL: return Ref<OpenGLTextureCubeH2M>::Create(format, width, height, data);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: return Ref<VulkanTextureCubeH2M>::Create(format, width, height, data);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:   return Ref<DX11TextureCube>::Create(format, width, height, data);
#endif
			default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<TextureCube>();
	}

	Ref<TextureCube> TextureCube::Create(const std::string& path)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:   return Ref<TextureCube>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL: return Ref<OpenGLTextureCubeH2M>::Create(path);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: return Ref<VulkanTextureCubeH2M>::Create(path);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:   return Ref<DX11TextureCube>::Create(path);
#endif
			default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<TextureCube>();
	}

	// Used only by the OpenGL EnvMap scene. Scheduled for removal.
	Ref<TextureCube> TextureCube::Create(ImageFormat format, uint32_t width, uint32_t height, bool notUsed)
	{
		switch (RendererAPI::Current())
		{
			case RendererAPIType::None:   return Ref<TextureCube>();
#if defined(GRAPHICS_API_OPENGL)
			case RendererAPIType::OpenGL: return Ref<OpenGLTextureCubeH2M>::Create(format, width, height, true);
#endif
#if defined(GRAPHICS_API_VULKAN)
			case RendererAPIType::Vulkan: return Ref<VulkanTextureCubeH2M>::Create(format, width, height, nullptr);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
			case RendererAPIType::DX11:   return Ref<DX11TextureCube>::Create(format, width, height, nullptr);
#endif
			default: break;
		}
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return Ref<TextureCube>();
	}

	void Texture::SetData(void* data, uint32_t size)
	{
	}

	uint32_t Texture::GetBPP(ImageFormat format)
	{
		switch (format)
		{
			case ImageFormat::RGB:    return 3;
			case ImageFormat::RGBA:   return 4;
			default: break;
		}
		return 0;
	}

	/**** BEGIN Removed in Hazel Live 18.03.2021 #2 ****
	uint32_t Texture::CalculateMipMapCount(uint32_t width, uint32_t height)
	{
		uint32_t levels = 1;
		while ((width | height) >> levels)
			levels++;

		return levels;
	}
	 **** END Removed in Hazel Live 18.03.2021 #2 ****/

}
