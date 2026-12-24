#pragma once

#include "RHI/Vulkan/VulkanBackend.h"

#include <unordered_map>


namespace RHI::Vulkan
{
	class VulkanDevice;

	std::unique_ptr<ImGuiRenderer> CreateImGuiRenderer(Device* device);

	/**
	 * Dear ImGui on the Vulkan backend: ImGui's GLFW platform backend (made for Vulkan: its extra windows have no OpenGL
	 * context) and its Vulkan renderer backend, which draws into the back buffer's render pass (a render pass compatible
	 * with the swapchain's format) and the extra windows' own swapchains (multi-viewport).
	 *
	 * The images shown with ImGui::Image are ImGui's descriptor sets of a view of a texture (one mip, one array slice), made
	 * the first time a texture is asked for and kept as long as it is asked for every frame: one not asked for in more frames
	 * than are in flight is freed (no frame on the GPU draws it then). The textures are referenced while they are listed.
	 */
	class VulkanImGuiRenderer final : public ImGuiRenderer
	{
	public:
		explicit VulkanImGuiRenderer(VulkanDevice& device) : m_Device(device) {}
		~VulkanImGuiRenderer() override;

		bool Init(void* window) override;
		void Shutdown() override;
		bool IsInitialized() const override { return m_Initialized; }
		void NewFrame() override;
		void Render(CommandList* commandList) override;
		uint64_t GetTextureId(Texture* texture, Sampler* sampler, uint32_t mipLevel, uint32_t arraySlice, ImGuiImageChannels channels) override;

	private:
		struct Key
		{
			Texture* TexturePtr = nullptr;
			Sampler* SamplerPtr = nullptr;
			uint32_t MipLevel = 0, ArraySlice = 0;
			ImGuiImageChannels Channels = ImGuiImageChannels::RGBA;
			bool operator==(const Key& other) const
			{
				return TexturePtr == other.TexturePtr && SamplerPtr == other.SamplerPtr && MipLevel == other.MipLevel && ArraySlice == other.ArraySlice &&
					Channels == other.Channels;
			}
		};
		struct KeyHash
		{
			size_t operator()(const Key& key) const
			{
				size_t hash = std::hash<const void*>()(key.TexturePtr) ^ (std::hash<const void*>()(key.SamplerPtr) << 1);
				return hash ^ ((size_t)key.MipLevel << 8) ^ ((size_t)key.ArraySlice << 20) ^ ((size_t)key.Channels << 30);
			}
		};
		struct Image
		{
			TextureHandle TextureRef;  // kept while it is listed
			SamplerHandle SamplerRef;
			VkDescriptorSet Set = VK_NULL_HANDLE;
			uint64_t LastFrame = 0;    // the frame it was last asked for in
		};
		void ForgetImages(bool all);

		VulkanDevice& m_Device;
		bool m_Initialized = false;
		bool m_PlatformOwned = false;  // this renderer initialized ImGui's GLFW backend (and shuts it down)
		VkDescriptorPool m_DescriptorPool = VK_NULL_HANDLE;
		SamplerHandle m_LinearClamp;   // the images' sampler when none is given
		std::unordered_map<Key, Image, KeyHash> m_Images;
		uint64_t m_Frame = 0;
	};
}
