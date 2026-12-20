#include "EnvMapVulkanUI.h"
#include "EnvMapVulkanUpload.h"

#include "EnvMapVulkanProfiler.h"
#include "UI/UILayout.h"

#include "H2M/Platform/Vulkan/VulkanTextureH2M.h"
#include "H2M/Renderer/TextureH2M.h"


static_assert(sizeof(UIVertex) == 48, "UIVertex must match the vertex inputs of Resources/Shaders/UI.glsl");

// A texture's binding set is let go this many frames after its last use (freed after the frames that read it)
static constexpr uint64_t RetireFrames = 3;

// UI.glsl's draw constants: the vertex stage's View, the fragment stage's Tone (at 16)
struct UIConstants
{
	glm::vec2 ViewSize;
	glm::vec2 Padding;
	float Exposure;
	float HuePreservation;
};

void EnvMapVulkanUI::Create()
{
	RHI::VertexAttributeDesc attributes[6];
	const char* names[6] = { "a_Position", "a_TexCoord", "a_Color", "a_Mode", "a_DistancePixels", "a_Edge" };
	const RHI::Format formats[6] = { RHI::Format::RG32_FLOAT, RHI::Format::RG32_FLOAT, RHI::Format::RGBA32_FLOAT, RHI::Format::R32_FLOAT,
		RHI::Format::R32_FLOAT, RHI::Format::RG32_FLOAT };
	const uint32_t offsets[6] = { 0, 8, 16, 32, 36, 40 };
	for (uint32_t i = 0; i < 6; i++)
	{
		attributes[i].Name = names[i];
		attributes[i].Format = formats[i];
		attributes[i].Offset = offsets[i];
		attributes[i].ElementStride = sizeof(UIVertex);
	}
	RHI::VertexInputLayoutHandle vertexInput = RHI::GetDevice()->CreateVertexInputLayout(attributes, 6, nullptr);

	RHI::BindingLayoutDesc layoutDesc;
	layoutDesc.Visibility = RHI::ShaderType::All;
	layoutDesc.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, sizeof(UIConstants)) };
	EnvMapVulkanRHI::AddSamplers(layoutDesc, { EnvMapVulkanRHI::SharedSampler::LinearRepeat, EnvMapVulkanRHI::SharedSampler::LinearClamp });

	// Blended over the picture; its alpha kept
	RHI::RenderState state = EnvMapVulkanRHI::QuadRenderState();
	RHI::BlendState::RenderTarget& blend = state.BlendState.Targets[0];
	blend.BlendEnable = true;
	blend.SrcBlend = RHI::BlendFactor::SrcAlpha;
	blend.DestBlend = RHI::BlendFactor::InvSrcAlpha;
	blend.ColorWriteMask = RHI::ColorMask::Red | RHI::ColorMask::Green | RHI::ColorMask::Blue;
	m_Pass.Create("UI", { layoutDesc }, state, vertexInput.Get());

	const uint32_t white = 0xFFFFFFFF;
	m_White = H2M::Texture2D_H2M::Create(H2M::ImageFormatH2M::RGBA, 1, 1, &white);
}

void EnvMapVulkanUI::Destroy()
{
	m_TextureSets.clear();
	m_Vertices = nullptr;
	m_Indices = nullptr;
	m_White = {};
	m_Pass.Destroy();
}

// Room for size bytes: a new, larger buffer when it has less (twice the size, so a growing UI doesn't make one per frame).
// The old one is freed after the frames in flight that read it
void EnvMapVulkanUI::Reserve(RHI::BufferHandle& buffer, uint64_t size, bool indices)
{
	if (buffer && buffer->GetDesc().ByteSize >= size)
	{
		return;
	}
	uint64_t capacity = 16 * 1024;
	while (capacity < size)
	{
		capacity *= 2;
	}
	RHI::BufferDesc desc;
	desc.ByteSize = capacity;
	desc.IsVertexBuffer = !indices;
	desc.IsIndexBuffer = indices;
	desc.CpuAccess = RHI::CpuAccess::Write;
	desc.DebugName = indices ? "UI indices" : "UI vertices";
	buffer = RHI::GetDevice()->CreateBuffer(desc);
}

RHI::BindingSet* EnvMapVulkanUI::GetTextureSet(const H2M::RefH2M<H2M::Texture2D_H2M>& texture)
{
	const H2M::RefH2M<H2M::Texture2D_H2M>& used = texture ? texture : m_White;
	auto it = m_TextureSets.find(used.Raw());
	if (it == m_TextureSets.end())
	{
		RHI::BindingSetDesc desc;
		desc.Bindings = { RHI::BindingSetItem::Texture(0, used.As<H2M::VulkanTexture2D_H2M>()->GetTexture()),
			RHI::BindingSetItem::DrawConstants(0, sizeof(UIConstants)) };
		EnvMapVulkanRHI::AddSamplers(desc, { EnvMapVulkanRHI::SharedSampler::LinearRepeat, EnvMapVulkanRHI::SharedSampler::LinearClamp });
		TextureSet set;
		set.Texture = used;
		set.Set = m_Pass.CreateBindingSet(desc);
		it = m_TextureSets.emplace(used.Raw(), set).first;
	}
	it->second.LastFrame = m_Frame;
	return it->second.Set.Get();
}

void EnvMapVulkanUI::Prepare(RHI::CommandList* commandList, const UIDrawList& list)
{
	m_Frame++;
	m_Written = false;
	// Textures no longer drawn: their sets go (and the references that kept them)
	for (auto it = m_TextureSets.begin(); it != m_TextureSets.end();)
	{
		if (it->second.Texture != m_White && m_Frame > it->second.LastFrame + RetireFrames)
		{
			it = m_TextureSets.erase(it);
		}
		else
		{
			++it;
		}
	}
	if (list.IsEmpty() || !IsValid())
	{
		return;
	}

	const uint64_t vertexBytes = list.Vertices.size() * sizeof(UIVertex);
	const uint64_t indexBytes = list.Indices.size() * sizeof(uint32_t);
	Reserve(m_Vertices, vertexBytes, false);
	Reserve(m_Indices, indexBytes, true);
	// Written when the last frame is done (frames in flight: it may still draw with the buffers)
	EnvMapVulkanUpload::WriteBuffer(m_Vertices.Get(), list.Vertices.data(), (size_t)vertexBytes);
	EnvMapVulkanUpload::WriteBuffer(m_Indices.Get(), list.Indices.data(), (size_t)indexBytes);

	for (const UIDrawBatch& batch : list.Batches)
	{
		if (RHI::BindingSet* set = GetTextureSet(batch.Texture))
		{
			commandList->SetResourceStatesForBindingSet(set);
		}
	}
	commandList->CommitBarriers();
	m_Written = true;
}

void EnvMapVulkanUI::Record(RHI::CommandList* commandList, const UIDrawList& list, RHI::Format format, uint32_t width, uint32_t height, float exposure,
	float huePreservation)
{
	RHI::GraphicsPipeline* pipeline = m_Written ? m_Pass.GetPipeline(format) : nullptr;
	if (!pipeline)
	{
		return;
	}
	UIConstants constants = { glm::vec2((float)width, (float)height), glm::vec2(0.0f), exposure, huePreservation };

	RHI::GraphicsState state;
	state.Pipeline = pipeline;
	state.VertexBuffers = { { m_Vertices.Get(), 0, 0 } };
	state.IndexBuffer = { m_Indices.Get(), RHI::Format::R32_UINT, 0 };
	RHI::Viewport viewport;
	viewport.MaxX = (float)width;
	viewport.MaxY = (float)height;
	state.Viewport.Viewports = { viewport };
	for (const UIDrawBatch& batch : list.Batches)
	{
		state.Bindings = { GetTextureSet(batch.Texture) };
		commandList->SetGraphicsState(state);
		commandList->SetDrawConstants(constants);
		RHI::DrawArguments draw;
		draw.VertexCount = batch.IndexCount;
		draw.StartIndexLocation = batch.FirstIndex;
		commandList->DrawIndexed(draw);
		EnvMapVulkanProfiler::CountDraw(batch.IndexCount / 3);
	}
	m_Written = false;
}
