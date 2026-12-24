#include "Editor/RHIImGuiRenderer.h"

#include "Core/Log.h"

#include "Renderer/Bindings.h"
#include "Renderer/PassHelpers.h"
#include "Renderer/Upload.h"

#include "imgui.h"
#include "backends/imgui_impl_glfw.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstddef>
#include <cstring>


// ImGui.glsl's draw constants
struct ImGuiConstants
{
	glm::vec2 Scale;
	glm::vec2 Translate;
	int32_t Channels;
};

RHIImGuiRenderer::~RHIImGuiRenderer()
{
	Shutdown();
}

bool RHIImGuiRenderer::Init(void* window)
{
	if (m_Initialized)
	{
		return true;
	}
	if (!ImGui::GetCurrentContext() || !window)
	{
		Log::GetLogger()->error("RHIImGuiRenderer::Init without an ImGui context or a window");
		return false;
	}
	ImGuiIO& io = ImGui::GetIO();
	if (io.BackendPlatformUserData == nullptr)
	{
		ImGui_ImplGlfw_InitForOther(static_cast<GLFWwindow*>(window), /*install_callbacks=*/true);
		m_PlatformOwned = true;
	}
	io.BackendRendererName = "MoravaEngine's RHI";
	io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;  // more than 64K vertices in a window
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;   // the fonts' textures grow while it runs

	RHI::SamplerDesc sampler;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = RHI::SamplerAddressMode::Clamp;
	sampler.DebugName = "ImGui images";
	m_LinearClamp = m_Device.CreateSampler(sampler);
	RHI::BindingLayoutDesc layout;
	layout.Visibility = RHI::ShaderType::Fragment;
	layout.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Sampler, 1) };
	m_Layout = m_Device.CreateBindingLayout(layout);
	m_Initialized = m_LinearClamp && m_Layout;
	return m_Initialized;
}

void RHIImGuiRenderer::Shutdown()
{
	if (!m_Initialized)
	{
		return;
	}
	if (ImGui::GetCurrentContext())
	{
		for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
		{
			if (texture->RefCount == 1)
			{
				texture->SetTexID(ImTextureID_Invalid);
				texture->BackendUserData = nullptr;
				texture->SetStatus(ImTextureStatus_Destroyed);
			}
		}
		ImGuiIO& io = ImGui::GetIO();
		io.BackendRendererName = nullptr;
		io.BackendFlags &= ~(ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures);
		if (m_PlatformOwned)
		{
			ImGui_ImplGlfw_Shutdown();
		}
	}
	m_PlatformOwned = false;
	// (what the GPU still draws from is freed after its frames: the RHI's garbage collection)
	m_Images.clear();
	m_OwnImages.clear();
	for (FrameBuffers& buffers : m_Buffers)
	{
		buffers = FrameBuffers();
	}
	m_Pipelines[0] = m_Pipelines[1] = nullptr;
	m_Layout = nullptr;
	m_LinearClamp = nullptr;
	m_Initialized = false;
}

void RHIImGuiRenderer::NewFrame()
{
	if (!m_Initialized)
	{
		return;
	}
	m_Frame++;
	for (auto it = m_Images.begin(); it != m_Images.end();)
	{
		it = it->second.LastFrame + RHI::MaxFramesInFlight + 1 < m_Frame ? m_Images.erase(it) : std::next(it);
	}
	ImGui_ImplGlfw_NewFrame();
}

bool RHIImGuiRenderer::FillImage(Image& image, RHI::Texture* texture, RHI::Sampler* sampler, uint32_t mipLevel, uint32_t arraySlice, RHI::ImGuiImageChannels channels)
{
	image.Texture = texture;
	image.Sampler = sampler ? sampler : m_LinearClamp.Get();
	image.Channels = channels;
	image.IsDepth = RHI::GetFormatInfo(texture->GetDesc().Format).HasDepth;
	RHI::BindingSetDesc desc;
	desc.Bindings = { RHI::BindingSetItem::Texture(0, texture, RHI::TextureSubresourceRange(mipLevel, 1, arraySlice, 1)),
		RHI::BindingSetItem::Sampler(1, image.Sampler.Get()) };
	image.Set = m_Device.CreateBindingSet(desc, m_Layout.Get());
	return image.Set != nullptr;
}

uint64_t RHIImGuiRenderer::GetTextureId(RHI::Texture* texture, RHI::Sampler* sampler, uint32_t mipLevel, uint32_t arraySlice, RHI::ImGuiImageChannels channels)
{
	if (!m_Initialized || !texture)
	{
		return 0;
	}
	Image& image = m_Images[Key(texture, sampler, mipLevel, arraySlice, channels)];
	if (!image.Set && !FillImage(image, texture, sampler, mipLevel, arraySlice, channels))
	{
		return 0;
	}
	image.LastFrame = m_Frame;
	return (uint64_t)(uintptr_t)&image;
}

void RHIImGuiRenderer::UpdateTexture(ImTextureData* data)
{
	if (data->Status == ImTextureStatus_WantCreate)
	{
		RHI::TextureDesc desc;
		desc.Width = (uint32_t)data->Width;
		desc.Height = (uint32_t)data->Height;
		desc.Format = RHI::Format::RGBA8_UNORM;
		desc.InitialState = RHI::ResourceStates::ShaderResource;
		desc.KeepInitialState = true;
		desc.DebugName = "ImGui's fonts";
		const RHI::TextureHandle texture = m_Device.CreateTexture(desc);
		std::unique_ptr<Image> image = std::make_unique<Image>();
		if (!texture || !FillImage(*image, texture.Get(), nullptr, 0, 0, RHI::ImGuiImageChannels::RGBA))
		{
			Log::GetLogger()->error("RHIImGuiRenderer: a texture of ImGui's ({0} x {1}) not made", data->Width, data->Height);
			return;
		}
		Upload::Execute([&](RHI::CommandList* list) { list->WriteTexture(texture.Get(), 0, 0, data->GetPixels(), (size_t)data->GetPitch()); });
		data->BackendUserData = image.get();
		data->SetTexID((ImTextureID)(uintptr_t)image.get());
		data->SetStatus(ImTextureStatus_OK);
		m_OwnImages.push_back(std::move(image));
	}
	else if (data->Status == ImTextureStatus_WantUpdates)
	{
		// The new glyphs' box, through a staging texture of its size
		const Image* image = static_cast<const Image*>(data->BackendUserData);
		const ImTextureRect box = data->UpdateRect;
		RHI::TextureDesc desc;
		desc.Width = box.w;
		desc.Height = box.h;
		desc.Format = RHI::Format::RGBA8_UNORM;
		desc.DebugName = "ImGui's new glyphs";
		const RHI::StagingTextureHandle staging = m_Device.CreateStagingTexture(desc, RHI::CpuAccess::Write);
		size_t rowPitch = 0;
		uint8_t* mapped = staging ? static_cast<uint8_t*>(m_Device.MapStagingTexture(staging.Get(), RHI::TextureRegion(), RHI::CpuAccess::Write, &rowPitch)) : nullptr;
		if (!image || !mapped)
		{
			return;
		}
		for (int row = 0; row < box.h; row++)
		{
			memcpy(mapped + row * rowPitch, data->GetPixelsAt(box.x, box.y + row), (size_t)box.w * data->BytesPerPixel);
		}
		m_Device.UnmapStagingTexture(staging.Get());
		RHI::TextureRegion region;
		region.X = box.x;
		region.Y = box.y;
		region.Width = box.w;
		region.Height = box.h;
		Upload::Execute([&](RHI::CommandList* list) { list->CopyTexture(image->Texture.Get(), region, staging.Get(), RHI::TextureRegion()); });
		data->SetStatus(ImTextureStatus_OK);
	}
	else if (data->Status == ImTextureStatus_WantDestroy && data->UnusedFrames > (int)RHI::MaxFramesInFlight)
	{
		m_OwnImages.erase(std::remove_if(m_OwnImages.begin(), m_OwnImages.end(),
			[data](const std::unique_ptr<Image>& image) { return image.get() == data->BackendUserData; }), m_OwnImages.end());
		data->SetTexID(ImTextureID_Invalid);
		data->BackendUserData = nullptr;
		data->SetStatus(ImTextureStatus_Destroyed);
	}
}

// Made the first time something is drawn: the shader library is there, and the back buffer's format
RHI::GraphicsPipeline* RHIImGuiRenderer::GetPipeline(bool depthImage)
{
	RHI::GraphicsPipelineHandle& pipeline = m_Pipelines[depthImage ? 1 : 0];
	if (pipeline)
	{
		return pipeline.Get();
	}
	const std::string name = depthImage ? "ImGuiDepth" : "ImGui";
	RHI::GraphicsPipelineDesc desc;
	if (!m_Device.GetSwapchain() || !PassHelpers::LoadShaders(name, desc))
	{
		return nullptr;
	}
	std::vector<RHI::VertexAttributeDesc> attributes(3);
	attributes[0].Name = "a_Position";
	attributes[0].Format = RHI::Format::RG32_FLOAT;
	attributes[0].Offset = (uint32_t)offsetof(ImDrawVert, pos);
	attributes[1].Name = "a_TexCoord";
	attributes[1].Format = RHI::Format::RG32_FLOAT;
	attributes[1].Offset = (uint32_t)offsetof(ImDrawVert, uv);
	attributes[2].Name = "a_Color";
	attributes[2].Format = RHI::Format::RGBA8_UNORM;
	attributes[2].Offset = (uint32_t)offsetof(ImDrawVert, col);
	for (RHI::VertexAttributeDesc& attribute : attributes)
	{
		attribute.ElementStride = sizeof(ImDrawVert);
	}
	desc.VertexInputLayout = m_Device.CreateVertexInputLayout(attributes.data(), (uint32_t)attributes.size(), desc.VS.Get());
	desc.BindingLayouts = { m_Layout, Bindings::GetDrawLayout() };
	desc.RenderState = PassHelpers::QuadRenderState();
	desc.RenderState.RasterState.ScissorEnable = true;
	RHI::BlendState::RenderTarget& blend = desc.RenderState.BlendState.Targets[0];
	blend.BlendEnable = true;
	blend.SrcBlend = RHI::BlendFactor::SrcAlpha;
	blend.DestBlend = RHI::BlendFactor::InvSrcAlpha;
	blend.SrcBlendAlpha = RHI::BlendFactor::One;
	blend.DestBlendAlpha = RHI::BlendFactor::InvSrcAlpha;
	RHI::FramebufferInfo target;
	target.ColorFormats = { m_Device.GetSwapchain()->GetDesc().BackBufferFormat };
	pipeline = PassHelpers::CreatePipeline(desc, target, name);
	return pipeline.Get();
}

void RHIImGuiRenderer::Render(RHI::CommandList* commandList)
{
	ImDrawData* drawData = ImGui::GetDrawData();
	if (!m_Initialized || !commandList || !drawData)
	{
		return;
	}
	// (by command lists of their own, executed before the frame's)
	if (drawData->Textures)
	{
		for (ImTextureData* texture : *drawData->Textures)
		{
			if (texture->Status != ImTextureStatus_OK)
			{
				UpdateTexture(texture);
			}
		}
	}
	const float width = drawData->DisplaySize.x * drawData->FramebufferScale.x;
	const float height = drawData->DisplaySize.y * drawData->FramebufferScale.y;
	if (width < 1.0f || height < 1.0f || drawData->TotalVtxCount == 0)
	{
		return;
	}

	// All the draw lists' vertices and indices into this frame slot's buffers
	FrameBuffers& buffers = m_Buffers[m_Device.GetFrameIndex()];
	RHI::BufferDesc bufferDesc;
	bufferDesc.CpuAccess = RHI::CpuAccess::Write;
	bufferDesc.IsVertexBuffer = true;
	bufferDesc.DebugName = "ImGui's vertices";
	Upload::Reserve(buffers.Vertices, bufferDesc, (uint64_t)drawData->TotalVtxCount * sizeof(ImDrawVert), 5000 * sizeof(ImDrawVert));
	bufferDesc.IsVertexBuffer = false;
	bufferDesc.IsIndexBuffer = true;
	bufferDesc.DebugName = "ImGui's indices";
	Upload::Reserve(buffers.Indices, bufferDesc, (uint64_t)drawData->TotalIdxCount * sizeof(ImDrawIdx), 10000 * sizeof(ImDrawIdx));
	ImDrawVert* vertices = buffers.Vertices ? static_cast<ImDrawVert*>(m_Device.MapBuffer(buffers.Vertices.Get(), RHI::CpuAccess::Write)) : nullptr;
	ImDrawIdx* indices = buffers.Indices ? static_cast<ImDrawIdx*>(m_Device.MapBuffer(buffers.Indices.Get(), RHI::CpuAccess::Write)) : nullptr;
	if (!vertices || !indices)
	{
		return;
	}
	for (const ImDrawList* list : drawData->CmdLists)
	{
		memcpy(vertices, list->VtxBuffer.Data, (size_t)list->VtxBuffer.Size * sizeof(ImDrawVert));
		memcpy(indices, list->IdxBuffer.Data, (size_t)list->IdxBuffer.Size * sizeof(ImDrawIdx));
		vertices += list->VtxBuffer.Size;
		indices += list->IdxBuffer.Size;
	}
	m_Device.UnmapBuffer(buffers.Vertices.Get());
	m_Device.UnmapBuffer(buffers.Indices.Get());

	commandList->ClearState();
	RHI::GraphicsState state;
	state.VertexBuffers = { { buffers.Vertices.Get(), 0, 0 } };
	state.IndexBuffer = { buffers.Indices.Get(), sizeof(ImDrawIdx) == 2 ? RHI::Format::R16_UINT : RHI::Format::R32_UINT, 0 };
	RHI::Viewport viewport;
	viewport.MaxX = width;
	viewport.MaxY = height;
	state.Viewport.Viewports = { viewport };
	state.Viewport.ScissorRects.resize(1);

	ImGuiConstants constants;
	constants.Scale = glm::vec2(2.0f / drawData->DisplaySize.x, 2.0f / drawData->DisplaySize.y);
	constants.Translate = glm::vec2(-1.0f) - glm::vec2(drawData->DisplayPos.x, drawData->DisplayPos.y) * constants.Scale;
	constants.Channels = -1;
	uint32_t firstVertex = 0, firstIndex = 0;
	for (const ImDrawList* list : drawData->CmdLists)
	{
		for (const ImDrawCmd& command : list->CmdBuffer)
		{
			if (command.UserCallback)
			{
				if (command.UserCallback != ImDrawCallback_ResetRenderState) // (every draw sets its whole state)
				{
					command.UserCallback(list, &command);
				}
				continue;
			}
			const Image* image = reinterpret_cast<const Image*>((uintptr_t)command.GetTexID());
			RHI::Rect& scissor = state.Viewport.ScissorRects[0];
			scissor.MinX = (int)std::max((command.ClipRect.x - drawData->DisplayPos.x) * drawData->FramebufferScale.x, 0.0f);
			scissor.MinY = (int)std::max((command.ClipRect.y - drawData->DisplayPos.y) * drawData->FramebufferScale.y, 0.0f);
			scissor.MaxX = (int)std::min((command.ClipRect.z - drawData->DisplayPos.x) * drawData->FramebufferScale.x, width);
			scissor.MaxY = (int)std::min((command.ClipRect.w - drawData->DisplayPos.y) * drawData->FramebufferScale.y, height);
			RHI::GraphicsPipeline* pipeline = image ? GetPipeline(image->IsDepth) : nullptr;
			if (!pipeline || scissor.MaxX <= scissor.MinX || scissor.MaxY <= scissor.MinY)
			{
				continue;
			}
			const bool newPipeline = state.Pipeline != pipeline;
			state.Pipeline = pipeline;
			state.Bindings = { image->Set.Get() };
			commandList->SetGraphicsState(state);
			if (newPipeline || constants.Channels != (int32_t)image->Channels)
			{
				constants.Channels = (int32_t)image->Channels;
				commandList->SetDrawConstants(&constants, sizeof(constants));
			}
			RHI::DrawArguments draw;
			draw.VertexCount = command.ElemCount;
			draw.StartIndexLocation = firstIndex + command.IdxOffset;
			draw.StartVertexLocation = firstVertex + command.VtxOffset;
			commandList->DrawIndexed(draw);
		}
		firstVertex += (uint32_t)list->VtxBuffer.Size;
		firstIndex += (uint32_t)list->IdxBuffer.Size;
	}
	commandList->ClearState();
}

namespace RHI
{
#if defined(GRAPHICS_API_VULKAN)
	namespace Vulkan
	{
		std::unique_ptr<ImGuiRenderer> CreateImGuiRenderer(Device* device); // (RHI/Vulkan/VulkanImGuiRenderer.cpp)
	}
#endif

	std::unique_ptr<ImGuiRenderer> CreateImGuiRenderer(Device* device)
	{
		if (!device)
		{
			return nullptr;
		}
#if defined(GRAPHICS_API_VULKAN)
		if (device->GetGraphicsAPI() == GraphicsAPI::VULKAN)
		{
			return Vulkan::CreateImGuiRenderer(device);
		}
#endif
		return std::make_unique<RHIImGuiRenderer>(*device);
	}
}
