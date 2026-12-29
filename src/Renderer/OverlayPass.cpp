#include "OverlayPass.h"

#include "Bindings.h"
#include "Profiler.h"
#include "Scene/SceneData.h"
#include "Upload.h"

#include "Core/Log.h"
#include "Renderer/Resources/Model.h"

#include <cstring>


namespace
{
	// A vertex of the box's and the water's buffers: the static mesh vertex's layout, only the position set (the overlay
	// shaders read it as a mesh's)
	struct LineVertex
	{
		glm::vec3 Position;
		glm::vec3 Unused[3]; // normal, tangent, binormal
		glm::vec2 TexCoord;
	};
	static_assert(sizeof(LineVertex) == 56, "the static mesh vertex (PassHelpers::CreateMeshInputLayout)");

	constexpr uint32_t WaterVertexCount = 6;
}

void OverlayPass::Destroy()
{
	*this = OverlayPass(); // (the RHI's pipelines and buffers are freed after the frames in flight that use them)
}

bool OverlayPass::CreatePipelines(const RHI::FramebufferInfo& target)
{
	m_Target = target;
	using PassHelpers::MeshVertex;
	const RHI::PrimitiveType triangles = RHI::PrimitiveType::TriangleList;
	auto create = [&target](const char* shaderName, bool skinned, RHI::PrimitiveType primitive, RHI::RasterFillMode fill, bool depthTest, bool depthWrite,
		bool vectors, const char* debugName) -> RHI::GraphicsPipelineHandle
	{
		RHI::GraphicsPipelineDesc desc;
		if (!PassHelpers::LoadShaders(shaderName, desc))
		{
			return nullptr;
		}
		desc.PrimType = primitive;
		const MeshVertex vertex = skinned ? MeshVertex::Skinned : MeshVertex::Static;
		desc.VertexInputLayout = vectors ? PassHelpers::CreateMeshInstanceInputLayout(vertex, desc.VS.Get()) :
			PassHelpers::CreateMeshInputLayout(vertex, {}, false, desc.VS.Get());
		// The skinned shaders' bones: the model's object set (set 2, Bindings)
		desc.BindingLayouts = { Bindings::GetDrawLayout() };
		if (skinned)
		{
			desc.BindingLayouts.insert(desc.BindingLayouts.begin(), Bindings::GetObjectLayout());
		}
		// As the Pipeline class drew them: no culling (the whole silhouette, all edges, also of open or single-sided meshes),
		// blended by the color's alpha
		desc.RenderState = PassHelpers::BlendedRenderState();
		desc.RenderState.RasterState.FillMode = fill;
		desc.RenderState.DepthStencilState.DepthTestEnable = depthTest;
		desc.RenderState.DepthStencilState.DepthWriteEnable = depthWrite;
		return PassHelpers::CreatePipeline(desc, target, debugName);
	};
	m_EdgeLines = !RHI::GetDevice()->QueryFeatureSupport(RHI::Feature::WireframeFill);
	const RHI::RasterFillMode solid = RHI::RasterFillMode::Solid, wire = m_EdgeLines ? solid : RHI::RasterFillMode::Wireframe;
	const RHI::PrimitiveType wirePrimitive = m_EdgeLines ? RHI::PrimitiveType::LineList : triangles;
	for (int skinned = 0; skinned < 2; skinned++)
	{
		const char* overlay = skinned ? "EditorOverlay_Anim" : "EditorOverlay";
		m_Pipelines[(size_t)Kind::Depth][skinned] = create(overlay, skinned, triangles, solid, true, true, false, "Overlay depth");
		m_Pipelines[(size_t)Kind::Wireframe][skinned] = create(overlay, skinned, wirePrimitive, wire, true, false, false, "Wireframe");
		m_Pipelines[(size_t)Kind::Silhouette][skinned] = create(overlay, skinned, triangles, solid, false, false, false, "Selection mask");
		m_Pipelines[(size_t)Kind::Visible][skinned] = create(overlay, skinned, triangles, solid, true, false, false, "Selection mask (visible)");
		// Hidden behind meshes (the overlay's depth, drawn first)
		m_VectorsPipelines[skinned] = create(skinned ? "EditorVectors_Anim" : "EditorVectors", skinned, RHI::PrimitiveType::LineList, solid, true, false,
			true, "Vectors");
	}
	m_BoxPipeline = create("EditorOverlay", false, RHI::PrimitiveType::LineList, solid, false, false, false, "Bounding box");

	bool complete = m_BoxPipeline && m_VectorsPipelines[0] && m_VectorsPipelines[1];
	for (size_t kind = 0; kind < m_Pipelines.size(); kind++)
	{
		complete = complete && m_Pipelines[kind][0] && m_Pipelines[kind][1];
	}
	return complete;
}

bool OverlayPass::CreateBuffers()
{
	auto create = [](const LineVertex* vertices, uint32_t count, const char* name)
	{
		RHI::BufferDesc desc;
		desc.ByteSize = count * sizeof(LineVertex);
		desc.IsVertexBuffer = true;
		desc.DebugName = name;
		RHI::BufferHandle buffer = RHI::GetDevice()->CreateBuffer(desc);
		if (buffer)
		{
			Upload::WriteBuffer(buffer.Get(), vertices, (size_t)desc.ByteSize);
		}
		return buffer;
	};

	// The edges of the unit cube (0 to 1), scaled to each box by its matrix
	glm::vec3 corners[8];
	for (uint32_t i = 0; i < 8; i++)
	{
		corners[i] = glm::vec3((float)(i & 1), (float)((i >> 1) & 1), (float)((i >> 2) & 1));
	}
	const uint32_t edges[BoxVertexCount] = { 0,1, 2,3, 4,5, 6,7,  0,2, 1,3, 4,6, 5,7,  0,4, 1,5, 2,6, 3,7 };
	LineVertex lines[BoxVertexCount] = {};
	for (uint32_t i = 0; i < BoxVertexCount; i++)
	{
		lines[i].Position = corners[edges[i]];
	}
	m_BoxVertices = create(lines, BoxVertexCount, "Overlay box");

	// The water's unit square (see WaterSettings::GetTransform), as two triangles
	const glm::vec3 square[WaterVertexCount] = { { -0.5f, 0.0f, -0.5f }, { 0.5f, 0.0f, -0.5f }, { 0.5f, 0.0f, 0.5f }, { -0.5f, 0.0f, -0.5f },
		{ 0.5f, 0.0f, 0.5f }, { -0.5f, 0.0f, 0.5f } };
	LineVertex water[WaterVertexCount] = {};
	for (uint32_t i = 0; i < WaterVertexCount; i++)
	{
		water[i].Position = square[i];
	}
	m_WaterVertices = create(water, WaterVertexCount, "Overlay water square");
	return m_BoxVertices && m_WaterVertices;
}

bool OverlayPass::Begin(RHI::CommandList* commandList, RHI::Texture* color, RHI::Texture* depth, const char* name)
{
	m_CommandList = nullptr;
	if (!commandList || !color || !depth || m_Failed)
	{
		return false;
	}
	RHI::FramebufferInfo target;
	target.ColorFormats = { color->GetDesc().Format };
	target.DepthFormat = depth->GetDesc().Format;
	if (!m_Created || target.ColorFormats != m_Target.ColorFormats || target.DepthFormat != m_Target.DepthFormat)
	{
		m_Created = CreatePipelines(target) && (m_BoxVertices || CreateBuffers());
		if (!m_Created)
		{
			Log::GetLogger()->error("Editor overlay: no RHI pipelines (the overlays aren't drawn)");
			m_Failed = true; // (logged once)
			return false;
		}
	}

	// The previous frame left the color sampled (the composite) and the depth as its pass did; both are cleared
	commandList->BeginTrackingTextureState(color, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->BeginTrackingTextureState(depth, RHI::AllSubresources, RHI::ResourceStates::DepthWrite);
	PassHelpers::BeginRenderPass(commandList, color, RHI::LoadOp::Clear, RHI::Color(0.0f, 0.0f, 0.0f, 0.0f), depth, name);
	const uint32_t width = color->GetDesc().Width, height = color->GetDesc().Height;
	Profiler::CountRenderPass(width, height);
	m_CommandList = commandList;
	m_Color = color;
	m_State = PassHelpers::DrawState();
	m_State.CommandList = commandList;
	m_State.Reset(width, height);
	return true;
}

void OverlayPass::End()
{
	if (!m_CommandList)
	{
		return;
	}
	m_CommandList->EndRenderPass();
	m_CommandList->SetTextureState(m_Color, RHI::AllSubresources, RHI::ResourceStates::ShaderResource); // the composite samples it
	m_CommandList->CommitBarriers();
	m_CommandList = nullptr;
	m_Color = nullptr;
}

void OverlayPass::SetColorConstants(const glm::mat4& mvp, const glm::vec4& color)
{
	// EditorOverlay.glsl: the vertex stage's mvp, the fragment stage's color from byte 64
	struct
	{
		glm::mat4 MVP;
		glm::vec4 Color;
	} constants = { mvp, color };
	static_assert(sizeof(constants) == 80, "layout mismatch with the draw constants of EditorOverlay.glsl");
	m_CommandList->SetDrawConstants(&constants, sizeof(constants));
}

void OverlayPass::DrawModel(Ref<::Model> model, const glm::mat4& world, int onlyMesh, Kind kind, const glm::vec4& color,
	const glm::mat4& viewProjection)
{
	if (!m_CommandList || !model)
	{
		return;
	}
	m_Drawn = true;
	const bool skinned = model->IsSkinned();
	RHI::BindingSet* bones = skinned ? model->GetObjectBindingSet() : nullptr;
	if (skinned && !bones)
	{
		return; // no bone buffer (the model isn't drawn by the mesh passes either: CollectModelDraws)
	}
	RHI::Buffer* vertices = model->GetVertexBuffer()->GetRHIBuffer();
	const bool edges = kind == Kind::Wireframe && m_EdgeLines;
	const Ref<IndexBuffer> indexBuffer = edges ? model->GetEdgeIndexBuffer() : model->GetIndexBuffer();
	if (!indexBuffer)
	{
		return;
	}
	RHI::Buffer* indices = indexBuffer->GetRHIBuffer();
	m_State.State.LineWidth = m_LineWidth;
	RHI::GraphicsPipeline* pipeline = m_Pipelines[(size_t)kind][skinned ? 1 : 0].Get();
	const bool set = skinned ? m_State.Set(pipeline, { bones }, vertices, indices) : m_State.Set(pipeline, {}, vertices, indices);
	if (!set)
	{
		return;
	}
	const auto& meshes = model->GetMeshes();
	for (int s = 0; s < (int)meshes.size(); s++)
	{
		if (onlyMesh >= 0 && s != onlyMesh)
		{
			continue;
		}
		SetColorConstants(viewProjection * SceneData::GetMeshTransform(model, meshes[s], world), color);
		(edges ? PassHelpers::DrawMeshEdges(m_CommandList, meshes[s]->IndexCount, meshes[s]->BaseIndex, meshes[s]->BaseVertex) :
			PassHelpers::DrawMesh(m_CommandList, meshes[s]->IndexCount, meshes[s]->BaseIndex, meshes[s]->BaseVertex));
	}
}

void OverlayPass::DrawVectors(Ref<::Model> model, const glm::mat4& world, int onlyMesh, uint32_t vectorIndex,
	float lineLength, int colorMode, const glm::mat4& viewProjection)
{
	if (!m_CommandList || !model)
	{
		return;
	}
	m_Drawn = true;
	const bool skinned = model->IsSkinned();
	RHI::BindingSet* bones = skinned ? model->GetObjectBindingSet() : nullptr;
	if (skinned && !bones)
	{
		return;
	}
	// The model's vertex buffer as the per-instance input (slot 1); slot 0 has no attributes, the same buffer is bound there
	RHI::Buffer* vertices = model->GetVertexBuffer()->GetRHIBuffer();
	m_State.State.LineWidth = m_LineWidth;
	RHI::GraphicsPipeline* pipeline = m_VectorsPipelines[skinned ? 1 : 0].Get();
	const bool set = skinned ? m_State.Set(pipeline, { bones }, vertices, nullptr, vertices) : m_State.Set(pipeline, {}, vertices, nullptr, vertices);
	if (!set)
	{
		return;
	}

	struct
	{
		glm::mat4 ViewProjection;
		glm::vec4 Model[4]; // model matrix columns; w: length, vector, color mode, unused (see EditorVectors.glsl)
	} constants;
	static_assert(sizeof(constants) == RHI::MaxDrawConstantsSize, "layout mismatch with the draw constants of EditorVectors.glsl");
	constants.ViewProjection = viewProjection;
	const auto& meshes = model->GetMeshes();
	for (int s = 0; s < (int)meshes.size(); s++)
	{
		if ((onlyMesh >= 0 && s != onlyMesh) || meshes[s]->VertexCount == 0)
		{
			continue;
		}
		const glm::mat4 meshMatrix = SceneData::GetMeshTransform(model, meshes[s], world);
		for (int c = 0; c < 4; c++)
		{
			constants.Model[c] = glm::vec4(glm::vec3(meshMatrix[c]), 0.0f);
		}
		constants.Model[0].w = lineLength;
		constants.Model[1].w = (float)vectorIndex;
		constants.Model[2].w = (float)colorMode;
		m_CommandList->SetDrawConstants(&constants, sizeof(constants));

		// Two vertices per line, one instance per mesh vertex: the first instance picks the mesh's vertices in the buffer
		RHI::DrawArguments args;
		args.VertexCount = 2;
		args.InstanceCount = meshes[s]->VertexCount;
		args.StartInstanceLocation = meshes[s]->BaseVertex;
		m_CommandList->Draw(args);
		Profiler::CountDraw(0);
	}
}

void OverlayPass::DrawBox(const glm::mat4& mvp, const glm::vec4& color)
{
	if (!m_CommandList)
	{
		return;
	}
	m_Drawn = true;
	m_State.State.LineWidth = m_LineWidth;
	if (!m_State.Set(m_BoxPipeline.Get(), {}, m_BoxVertices.Get(), nullptr))
	{
		return;
	}
	SetColorConstants(mvp, color);
	RHI::DrawArguments args;
	args.VertexCount = BoxVertexCount;
	m_CommandList->Draw(args);
	Profiler::CountDraw(0);
}

void OverlayPass::DrawWaterSquare(const glm::mat4& mvp, Kind kind, const glm::vec4& color)
{
	if (!m_CommandList || !m_State.Set(m_Pipelines[(size_t)kind][0].Get(), {}, m_WaterVertices.Get(), nullptr))
	{
		return;
	}
	SetColorConstants(mvp, color);
	RHI::DrawArguments args;
	args.VertexCount = WaterVertexCount;
	m_CommandList->Draw(args);
	Profiler::CountDraw(2);
}
