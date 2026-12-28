#pragma once

#include "RHI/RHIDevice.h"

#include <map>
#include <memory>
#include <tuple>
#include <vector>

struct ImTextureData;


/**
 * Dear ImGui drawn through the RHI itself (Resources/Shaders/ImGui.glsl), for a backend without an ImGui backend of its own:
 * WebGPU, on the desktop and later in the browser, and DirectX 12. ImGui's platform backend is GLFW's. No windows outside the main one
 * (multi-viewport): ImGui's Vulkan backend has them (RHI/Vulkan/VulkanImGuiRenderer).
 *
 * An ImTextureID is an Image of this class: a binding set of a texture's mip and array slice, made the first time it is asked
 * for and kept as long as it is asked for every frame.
 */
class RHIImGuiRenderer final : public RHI::ImGuiRenderer
{
public:
	explicit RHIImGuiRenderer(RHI::Device& device) : m_Device(device) {}
	~RHIImGuiRenderer() override;

	bool Init(void* window) override;
	void Shutdown() override;
	bool IsInitialized() const override { return m_Initialized; }
	void NewFrame() override;
	void Render(RHI::CommandList* commandList) override;
	uint64_t GetTextureId(RHI::Texture* texture, RHI::Sampler* sampler, uint32_t mipLevel, uint32_t arraySlice, RHI::ImGuiImageChannels channels) override;

private:
	struct Image
	{
		RHI::TextureHandle Texture; // kept while it is listed
		RHI::SamplerHandle Sampler;
		RHI::BindingSetHandle Set;
		RHI::ImGuiImageChannels Channels = RHI::ImGuiImageChannels::RGBA;
		bool IsDepth = false;
		uint64_t LastFrame = 0;     // the frame it was last asked for in
	};
	// The texture, the sampler (null: the usual one), the mip, the array slice, the channels
	using Key = std::tuple<RHI::Texture*, RHI::Sampler*, uint32_t, uint32_t, RHI::ImGuiImageChannels>;
	// One a frame slot: written while no frame in flight reads it
	struct FrameBuffers
	{
		RHI::BufferHandle Vertices, Indices;
	};

	bool FillImage(Image& image, RHI::Texture* texture, RHI::Sampler* sampler, uint32_t mipLevel, uint32_t arraySlice, RHI::ImGuiImageChannels channels);
	RHI::GraphicsPipeline* GetPipeline(bool depthImage);
	// What ImGui wants done with one of its own textures (the fonts): made, a part written, released
	void UpdateTexture(ImTextureData* data);

	RHI::Device& m_Device;
	bool m_Initialized = false;
	bool m_PlatformOwned = false;   // this renderer initialized ImGui's GLFW backend (and shuts it down)
	uint64_t m_Frame = 0;
	RHI::SamplerHandle m_LinearClamp;
	RHI::BindingLayoutHandle m_Layout;
	RHI::GraphicsPipelineHandle m_Pipelines[2];   // color images, depth images
	std::map<Key, Image> m_Images;                // (a map: an ID is the address of its image)
	std::vector<std::unique_ptr<Image>> m_OwnImages;  // ImGui's own textures
	FrameBuffers m_Buffers[RHI::MaxFramesInFlight];
};
