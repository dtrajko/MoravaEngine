#include "EnvMapVulkanScenePass.h"
#include "EnvMapVulkanBindings.h"
#include "EnvMapVulkanProfiler.h"

#include "Core/Log.h"

#include <cstring>


bool EnvMapVulkanScenePass::Create(RHI::Format colorFormat, RHI::Format depthFormat)
{
	using EnvMapVulkanRHI::MeshVertex;
	m_Target = RHI::FramebufferInfo();
	m_Target.ColorFormats = { colorFormat };
	m_Target.DepthFormat = depthFormat;
	RHI::Device* device = RHI::GetDevice();

	// The opaque meshes: only the surfaces the prepass kept in front (depth EQUAL, not written)
	RHI::RenderState meshState = EnvMapVulkanRHI::BlendedRenderState();
	meshState.DepthStencilState.DepthFunc = RHI::ComparisonFunc::Equal;
	meshState.DepthStencilState.DepthWriteEnable = false;
	auto meshPipeline = [&](const char* shader, MeshVertex vertex, bool instanced, const RHI::RenderState& state = {}) -> RHI::GraphicsPipelineHandle
	{
		RHI::GraphicsPipelineDesc desc;
		if (!EnvMapVulkanRHI::LoadShaders(shader, desc))
		{
			return nullptr;
		}
		desc.VertexInputLayout = EnvMapVulkanRHI::CreateMeshInputLayout(vertex, {}, instanced, desc.VS.Get());
		desc.BindingLayouts = { EnvMapVulkanBindings::GetFrameLayout(), EnvMapVulkanBindings::GetMaterialLayout() };
		if (vertex == MeshVertex::Skinned)
		{
			desc.BindingLayouts.push_back(EnvMapVulkanBindings::GetObjectLayout()); // the bones
		}
		desc.BindingLayouts.push_back(EnvMapVulkanBindings::GetDrawLayout());
		desc.RenderState = state;
		return EnvMapVulkanRHI::CreatePipeline(desc, m_Target, shader);
	};
	m_StaticPipeline = meshPipeline("HazelPBR_Static", MeshVertex::Static, false, meshState);
	m_SkinnedPipeline = meshPipeline("HazelPBR_Anim", MeshVertex::Skinned, false, meshState);
	m_TerrainPipeline = meshPipeline("HazelPBR_Terrain", MeshVertex::Static, false, meshState);
	m_InstancedPipeline = meshPipeline("HazelPBR_Instanced", MeshVertex::Static, true, meshState); // a transform per instance in slot 1

	// Where there is no prepass: tested and written (less or equal). A cutout material's pixels are discarded by its own
	// shaders; the terrain whole is depth clamped, where the GPU can (Feature::DepthClamp)
	const RHI::RenderState testedState = EnvMapVulkanRHI::BlendedRenderState();
	m_TestedStaticPipeline = meshPipeline("HazelPBR_Static", MeshVertex::Static, false, testedState);
	m_TestedSkinnedPipeline = meshPipeline("HazelPBR_Anim", MeshVertex::Skinned, false, testedState);
	m_TestedStaticCutoutPipeline = meshPipeline("HazelPBR_Cutout_Static", MeshVertex::Static, false, testedState);
	m_TestedSkinnedCutoutPipeline = meshPipeline("HazelPBR_Cutout_Anim", MeshVertex::Skinned, false, testedState);
	m_TestedTerrainPipeline = meshPipeline("HazelPBR_Terrain", MeshVertex::Static, false, testedState);
	RHI::RenderState wholeState = testedState;
	wholeState.RasterState.DepthClipEnable = !device->QueryFeatureSupport(RHI::Feature::DepthClamp);
	m_WholeTerrainPipeline = meshPipeline("HazelPBR_Terrain", MeshVertex::Static, false, wholeState);

	// The skybox's cube and the grid's quad: a position and a texture coordinate a vertex
	RHI::VertexAttributeDesc attributes[2];
	attributes[0].Name = "a_Position";
	attributes[0].Format = RHI::Format::RGB32_FLOAT;
	attributes[0].ElementStride = 5 * sizeof(float);
	attributes[0].Location = 0;
	attributes[1].Name = "a_TexCoord";
	attributes[1].Format = RHI::Format::RG32_FLOAT;
	attributes[1].Offset = 3 * sizeof(float);
	attributes[1].ElementStride = 5 * sizeof(float);
	attributes[1].Location = 1;
	m_PositionTexCoord = device->CreateVertexInputLayout(attributes, 2, nullptr);

	// The skybox: its own set 0 (the camera, the cube, the shared samplers), at depth 1: where the depth was left cleared
	{
		using EnvMapVulkanRHI::SharedSampler;
		RHI::BindingLayoutDesc layout;
		layout.Visibility = RHI::ShaderType::All;
		layout.RegisterSpace = 0;
		layout.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::ConstantBuffer, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 1) };
		EnvMapVulkanRHI::AddSamplers(layout, { SharedSampler::LinearRepeat, SharedSampler::LinearClamp, SharedSampler::NearestClamp, SharedSampler::ShadowCompare });
		m_SkyboxLayout = device->CreateBindingLayout(layout);
		RHI::GraphicsPipelineDesc desc;
		if (EnvMapVulkanRHI::LoadShaders("Skybox", desc))
		{
			desc.VertexInputLayout = m_PositionTexCoord;
			desc.BindingLayouts = { m_SkyboxLayout, EnvMapVulkanBindings::GetDrawLayout() };
			desc.RenderState = EnvMapVulkanRHI::BlendedRenderState();
			m_SkyboxPipeline = EnvMapVulkanRHI::CreatePipeline(desc, m_Target, "Skybox");
		}
	}

	// The grid: its own set 0 (the camera); transparent, so tested against the meshes but hiding nothing behind it
	{
		RHI::BindingLayoutDesc layout;
		layout.Visibility = RHI::ShaderType::All;
		layout.RegisterSpace = 0;
		layout.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::ConstantBuffer, 0) };
		m_GridLayout = device->CreateBindingLayout(layout);
		RHI::GraphicsPipelineDesc desc;
		if (EnvMapVulkanRHI::LoadShaders("Grid", desc))
		{
			desc.VertexInputLayout = m_PositionTexCoord;
			desc.BindingLayouts = { m_GridLayout, EnvMapVulkanBindings::GetDrawLayout() };
			desc.RenderState = EnvMapVulkanRHI::BlendedRenderState();
			desc.RenderState.DepthStencilState.DepthWriteEnable = false;
			m_GridPipeline = EnvMapVulkanRHI::CreatePipeline(desc, m_Target, "Grid");
		}
	}
	return m_StaticPipeline && m_SkinnedPipeline && m_TerrainPipeline && m_InstancedPipeline && m_TestedStaticPipeline && m_TestedSkinnedPipeline &&
		m_TestedStaticCutoutPipeline && m_TestedSkinnedCutoutPipeline && m_TestedTerrainPipeline && m_WholeTerrainPipeline && m_SkyboxPipeline &&
		m_GridPipeline;
}

RHI::GraphicsPipeline* EnvMapVulkanScenePass::GetDepthTestedPipeline(bool skinned, bool cutout) const
{
	if (cutout)
	{
		return (skinned ? m_TestedSkinnedCutoutPipeline : m_TestedStaticCutoutPipeline).Get();
	}
	return (skinned ? m_TestedSkinnedPipeline : m_TestedStaticPipeline).Get();
}

void EnvMapVulkanScenePass::Destroy()
{
	// (freed after the frames in flight that use them)
	for (RHI::GraphicsPipelineHandle* pipeline : { &m_StaticPipeline, &m_SkinnedPipeline, &m_TerrainPipeline, &m_InstancedPipeline, &m_TestedStaticPipeline,
		&m_TestedSkinnedPipeline, &m_TestedStaticCutoutPipeline, &m_TestedSkinnedCutoutPipeline, &m_TestedTerrainPipeline, &m_WholeTerrainPipeline,
		&m_SkyboxPipeline, &m_GridPipeline })
	{
		*pipeline = nullptr;
	}
	m_GridSet = nullptr;
	m_SkyboxLayout = m_GridLayout = nullptr;
	m_PositionTexCoord = nullptr;
	m_GridSetCamera = nullptr;
	m_Pass = Target();
}

void EnvMapVulkanScenePass::BeginRenderPass(EnvMapVulkanRHI::DrawState& state, bool clear)
{
	RHI::RenderPassDesc pass;
	RHI::RenderPassDesc::ColorTarget target;
	target.Attachment.Texture = m_Pass.Color;
	target.Load = clear ? RHI::LoadOp::Clear : RHI::LoadOp::Load;
	target.ClearColor = m_Pass.ClearColor;
	pass.ColorTargets.push_back(target);
	pass.Depth.Attachment.Texture = m_Pass.Depth;
	pass.Depth.DepthLoad = clear && !m_Pass.KeepDepth ? RHI::LoadOp::Clear : RHI::LoadOp::Load;
	pass.DebugName = m_Pass.Name;
	state.CommandList->BeginRenderPass(pass);
	state.CommandList->ClearState(); // (the frame's Vulkan commands before it bound their own)
	const uint32_t width = m_Pass.Color->GetDesc().Width, height = m_Pass.Color->GetDesc().Height;
	state.Reset(width, height);
	EnvMapVulkanProfiler::CountRenderPass(width, height);
}

void EnvMapVulkanScenePass::Begin(EnvMapVulkanRHI::DrawState& state, const Target& target)
{
	m_Pass = target;
	// The previous frame left the color sampled (End); said so, the clear waits for those reads (an unknown state waits for
	// nothing). A depth cleared here: as the last pass into it left it (its old contents aren't kept). The main view's is
	// tracked from the prepass on
	state.CommandList->BeginTrackingTextureState(target.Color, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	if (!target.KeepDepth)
	{
		state.CommandList->BeginTrackingTextureState(target.Depth, RHI::AllSubresources, RHI::ResourceStates::DepthWrite);
	}
	BeginRenderPass(state, true);
}

void EnvMapVulkanScenePass::Pause(EnvMapVulkanRHI::DrawState& state)
{
	state.CommandList->EndRenderPass();
}

void EnvMapVulkanScenePass::Continue(EnvMapVulkanRHI::DrawState& state)
{
	BeginRenderPass(state, false);
}

void EnvMapVulkanScenePass::End(EnvMapVulkanRHI::DrawState& state)
{
	state.CommandList->EndRenderPass();
	state.CommandList->SetTextureState(m_Pass.Color, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	state.CommandList->CommitBarriers();
	m_Pass = Target();
}

RHI::BindingSetHandle EnvMapVulkanScenePass::CreateSkyboxSet(RHI::Buffer* camera, RHI::Texture* cube) const
{
	if (!m_SkyboxLayout || !camera || !cube)
	{
		return nullptr;
	}
	using EnvMapVulkanRHI::SharedSampler;
	RHI::BindingSetDesc desc;
	desc.Bindings = { RHI::BindingSetItem::ConstantBuffer(0, camera), RHI::BindingSetItem::Texture(1, cube) };
	EnvMapVulkanRHI::AddSamplers(desc, { SharedSampler::LinearRepeat, SharedSampler::LinearClamp, SharedSampler::NearestClamp, SharedSampler::ShadowCompare });
	return RHI::GetDevice()->CreateBindingSet(desc, m_SkyboxLayout.Get());
}

void EnvMapVulkanScenePass::DrawSkybox(EnvMapVulkanRHI::DrawState& state, RHI::BindingSet* set, RHI::Buffer* vertices, RHI::Buffer* indices,
	uint32_t indexCount, const SkyboxConstants& constants)
{
	static_assert(sizeof(SkyboxConstants) == 48, "layout mismatch with the Uniforms block of Skybox.glsl");
	if (!set || !state.Set(m_SkyboxPipeline.Get(), { set }, vertices, indices))
	{
		return;
	}
	state.CommandList->SetDrawConstants(&constants, sizeof(constants));
	EnvMapVulkanRHI::DrawMesh(state.CommandList, indexCount, 0, 0);
}

void EnvMapVulkanScenePass::DrawGrid(EnvMapVulkanRHI::DrawState& state, RHI::Buffer* camera, const glm::mat4& transform, float scale, float size)
{
	if (!m_GridPipeline || !camera)
	{
		return;
	}
	if (!m_GridSet || m_GridSetCamera != camera)
	{
		RHI::BindingSetDesc desc;
		desc.Bindings = { RHI::BindingSetItem::ConstantBuffer(0, camera) };
		m_GridSet = RHI::GetDevice()->CreateBindingSet(desc, m_GridLayout.Get());
		m_GridSetCamera = camera;
	}
	if (!m_GridSet || !state.Set(m_GridPipeline.Get(), { m_GridSet.Get() }, EnvMapVulkanRHI::GetQuadVertices(), EnvMapVulkanRHI::GetQuadIndices()))
	{
		return;
	}
	// Grid.glsl: the vertex stage's Transform, then the fragment stage's Settings from byte 64
	uint8_t constants[sizeof(glm::mat4) + 2 * sizeof(float)];
	std::memcpy(constants, &transform, sizeof(glm::mat4));
	std::memcpy(constants + sizeof(glm::mat4), &scale, sizeof(float));
	std::memcpy(constants + sizeof(glm::mat4) + sizeof(float), &size, sizeof(float));
	state.CommandList->SetDrawConstants(constants, sizeof(constants));
	EnvMapVulkanRHI::DrawMesh(state.CommandList, EnvMapVulkanRHI::GetQuadIndexCount(), 0, 0);
}
