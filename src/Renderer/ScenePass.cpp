#include "ScenePass.h"
#include "Bindings.h"
#include "Profiler.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>
#include <iterator>


bool ScenePass::Create(RHI::Format colorFormat, RHI::Format depthFormat)
{
	using PassHelpers::MeshVertex;
	m_Target = RHI::FramebufferInfo();
	m_Target.ColorFormats = { colorFormat };
	m_Target.DepthFormat = depthFormat;
	RHI::Device* device = RHI::GetDevice();

	// The opaque meshes: only the surfaces the prepass kept in front (depth EQUAL, not written)
	RHI::RenderState meshState = PassHelpers::BlendedRenderState();
	meshState.DepthStencilState.DepthFunc = RHI::ComparisonFunc::Equal;
	meshState.DepthStencilState.DepthWriteEnable = false;
	auto meshPipeline = [&](const char* shader, MeshVertex vertex, bool instanced, const RHI::RenderState& state = {}) -> RHI::GraphicsPipelineHandle
	{
		RHI::GraphicsPipelineDesc desc;
		if (!PassHelpers::LoadShaders(shader, desc))
		{
			return nullptr;
		}
		desc.VertexInputLayout = PassHelpers::CreateMeshInputLayout(vertex, {}, instanced, desc.VS.Get());
		desc.BindingLayouts = { Bindings::GetFrameLayout(), Bindings::GetMaterialLayout() };
		if (vertex == MeshVertex::Skinned)
		{
			desc.BindingLayouts.push_back(Bindings::GetObjectLayout()); // the bones
		}
		desc.BindingLayouts.push_back(Bindings::GetDrawLayout());
		desc.RenderState = state;
		return PassHelpers::CreatePipeline(desc, m_Target, shader);
	};
	m_StaticPipeline = meshPipeline("HazelPBR_Static", MeshVertex::Static, false, meshState);
	m_SkinnedPipeline = meshPipeline("HazelPBR_Anim", MeshVertex::Skinned, false, meshState);
	m_TerrainPipeline = meshPipeline("HazelPBR_Terrain", MeshVertex::Static, false, meshState);
	m_InstancedPipeline = meshPipeline("HazelPBR_Instanced", MeshVertex::Static, true, meshState); // a transform per instance in slot 1

	// Where there is no prepass: tested and written (less or equal). A cutout material's pixels are discarded by its own
	// shaders; the terrain whole is depth clamped, where the GPU can (Feature::DepthClamp)
	const RHI::RenderState testedState = PassHelpers::BlendedRenderState();
	m_TestedStaticPipeline = meshPipeline("HazelPBR_Static", MeshVertex::Static, false, testedState);
	m_TestedSkinnedPipeline = meshPipeline("HazelPBR_Anim", MeshVertex::Skinned, false, testedState);
	m_TestedStaticCutoutPipeline = meshPipeline("HazelPBR_Cutout_Static", MeshVertex::Static, false, testedState);
	m_TestedSkinnedCutoutPipeline = meshPipeline("HazelPBR_Cutout_Anim", MeshVertex::Skinned, false, testedState);
	m_TestedTerrainPipeline = meshPipeline("HazelPBR_Terrain", MeshVertex::Static, false, testedState);
	RHI::RenderState depthState = testedState;
	depthState.BlendState.Targets[0].BlendEnable = false;
	depthState.BlendState.Targets[0].ColorWriteMask = RHI::ColorMask::None;
	m_DepthPipelines[0] = meshPipeline("DepthOnly_Static", MeshVertex::Static, false, depthState);
	m_DepthPipelines[1] = meshPipeline("DepthOnly_Anim", MeshVertex::Skinned, false, depthState);
	m_DepthPipelines[2] = meshPipeline("DepthOnly_Instanced", MeshVertex::Static, true, depthState);
	m_DepthPipelines[3] = meshPipeline("DepthOnly_Cutout_Static", MeshVertex::Static, false, depthState);
	m_DepthPipelines[4] = meshPipeline("DepthOnly_Cutout_Anim", MeshVertex::Skinned, false, depthState);
	m_DepthPipelines[5] = meshPipeline("DepthOnly_Cutout_Instanced", MeshVertex::Static, true, depthState);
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
		using PassHelpers::SharedSampler;
		RHI::BindingLayoutDesc layout;
		layout.Visibility = RHI::ShaderType::All;
		layout.RegisterSpace = 0;
		layout.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::ConstantBuffer, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 1) };
		PassHelpers::AddSamplers(layout, { SharedSampler::LinearRepeat, SharedSampler::LinearClamp, SharedSampler::NearestClamp, SharedSampler::ShadowCompare });
		m_SkyboxLayout = device->CreateBindingLayout(layout);
		RHI::GraphicsPipelineDesc desc;
		if (PassHelpers::LoadShaders("Skybox", desc))
		{
			desc.VertexInputLayout = m_PositionTexCoord;
			desc.BindingLayouts = { m_SkyboxLayout, Bindings::GetDrawLayout() };
			desc.RenderState = PassHelpers::BlendedRenderState();
			m_SkyboxPipeline = PassHelpers::CreatePipeline(desc, m_Target, "Skybox");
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
		if (PassHelpers::LoadShaders("Grid", desc))
		{
			desc.VertexInputLayout = m_PositionTexCoord;
			desc.BindingLayouts = { m_GridLayout, Bindings::GetDrawLayout() };
			desc.RenderState = PassHelpers::BlendedRenderState();
			desc.RenderState.DepthStencilState.DepthWriteEnable = false;
			// A little nearer than it is: a floor at height 0 lies in the grid's own plane, where rounding would decide which
			// of the two is in front (lines with gaps, others on each graphics API)
			desc.RenderState.RasterState.DepthBias = -4.0f;
			desc.RenderState.RasterState.SlopeScaledDepthBias = -1.0f;
			m_GridPipeline = PassHelpers::CreatePipeline(desc, m_Target, "Grid");
		}
	}
	return m_StaticPipeline && m_SkinnedPipeline && m_TerrainPipeline && m_InstancedPipeline && m_TestedStaticPipeline && m_TestedSkinnedPipeline &&
		m_TestedStaticCutoutPipeline && m_TestedSkinnedCutoutPipeline && m_TestedTerrainPipeline &&
		std::all_of(std::begin(m_DepthPipelines), std::end(m_DepthPipelines), [](const RHI::GraphicsPipelineHandle& pipeline) { return pipeline != nullptr; }) && m_WholeTerrainPipeline && m_SkyboxPipeline &&
		m_GridPipeline;
}

RHI::GraphicsPipeline* ScenePass::GetDepthTestedPipeline(bool skinned, bool cutout) const
{
	if (cutout)
	{
		return (skinned ? m_TestedSkinnedCutoutPipeline : m_TestedStaticCutoutPipeline).Get();
	}
	return (skinned ? m_TestedSkinnedPipeline : m_TestedStaticPipeline).Get();
}

void ScenePass::Destroy()
{
	// (freed after the frames in flight that use them)
	for (RHI::GraphicsPipelineHandle* pipeline : { &m_StaticPipeline, &m_SkinnedPipeline, &m_TerrainPipeline, &m_InstancedPipeline, &m_TestedStaticPipeline,
		&m_TestedSkinnedPipeline, &m_TestedStaticCutoutPipeline, &m_TestedSkinnedCutoutPipeline, &m_TestedTerrainPipeline, &m_WholeTerrainPipeline,
		&m_SkyboxPipeline, &m_GridPipeline })
	{
		*pipeline = nullptr;
	}
	std::fill(std::begin(m_DepthPipelines), std::end(m_DepthPipelines), nullptr);
	m_GridSet = nullptr;
	m_SkyboxLayout = m_GridLayout = nullptr;
	m_PositionTexCoord = nullptr;
	m_GridSetCamera = nullptr;
	m_Pass = Target();
}

void ScenePass::BeginRenderPass(PassHelpers::DrawState& state, bool clear)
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
	state.CommandList->ClearState(); // (nothing kept from the pass before)
	const uint32_t width = m_Pass.Color->GetDesc().Width, height = m_Pass.Color->GetDesc().Height;
	state.Reset(width, height);
	Profiler::CountRenderPass(width, height);
}

void ScenePass::Begin(PassHelpers::DrawState& state, const Target& target)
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

void ScenePass::Pause(PassHelpers::DrawState& state)
{
	state.CommandList->EndRenderPass();
}

void ScenePass::Continue(PassHelpers::DrawState& state)
{
	BeginRenderPass(state, false);
}

void ScenePass::End(PassHelpers::DrawState& state)
{
	state.CommandList->EndRenderPass();
	state.CommandList->SetTextureState(m_Pass.Color, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	state.CommandList->CommitBarriers();
	m_Pass = Target();
}

RHI::BindingSetHandle ScenePass::CreateSkyboxSet(RHI::Buffer* camera, RHI::Texture* cube) const
{
	if (!m_SkyboxLayout || !camera || !cube)
	{
		return nullptr;
	}
	using PassHelpers::SharedSampler;
	RHI::BindingSetDesc desc;
	desc.Bindings = { RHI::BindingSetItem::ConstantBuffer(0, camera), RHI::BindingSetItem::Texture(1, cube) };
	PassHelpers::AddSamplers(desc, { SharedSampler::LinearRepeat, SharedSampler::LinearClamp, SharedSampler::NearestClamp, SharedSampler::ShadowCompare });
	return RHI::GetDevice()->CreateBindingSet(desc, m_SkyboxLayout.Get());
}

void ScenePass::DrawSkybox(PassHelpers::DrawState& state, RHI::BindingSet* set, RHI::Buffer* vertices, RHI::Buffer* indices,
	uint32_t indexCount, const SkyboxConstants& constants)
{
	static_assert(sizeof(SkyboxConstants) == 48, "layout mismatch with the Uniforms block of Skybox.glsl");
	if (!set || !state.Set(m_SkyboxPipeline.Get(), { set }, vertices, indices))
	{
		return;
	}
	state.CommandList->SetDrawConstants(&constants, sizeof(constants));
	PassHelpers::DrawMesh(state.CommandList, indexCount, 0, 0);
}

void ScenePass::DrawGrid(PassHelpers::DrawState& state, RHI::Buffer* camera, const glm::mat4& transform, float scale, float size)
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
	if (!m_GridSet || !state.Set(m_GridPipeline.Get(), { m_GridSet.Get() }, PassHelpers::GetQuadVertices(), PassHelpers::GetQuadIndices()))
	{
		return;
	}
	// Grid.glsl: the vertex stage's Transform, then the fragment stage's Settings from byte 64
	uint8_t constants[sizeof(glm::mat4) + 2 * sizeof(float)];
	std::memcpy(constants, &transform, sizeof(glm::mat4));
	std::memcpy(constants + sizeof(glm::mat4), &scale, sizeof(float));
	std::memcpy(constants + sizeof(glm::mat4) + sizeof(float), &size, sizeof(float));
	state.CommandList->SetDrawConstants(constants, sizeof(constants));
	PassHelpers::DrawMesh(state.CommandList, PassHelpers::GetQuadIndexCount(), 0, 0);
}
