#include "RayTracing.h"
#include "Upload.h"
#include "Core/EnginePaths.h"

#include "Renderer/Resources/RenderServices.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>


static_assert(sizeof(RayTracing::GPUInstance) == 24, "std430 layout mismatch with RayTracingInstance in Include/RayTracing.glslh");
static_assert(sizeof(RayTracing::ViewPush) == 80, "layout mismatch with the RayTracingViewPush block in RayTracingView.glsl");
static_assert(sizeof(Vertex) == 56, "RayTracingVertex in Include/RayTracing.glslh must match Vertex");
static_assert(sizeof(AnimatedVertex) == 88, "SkinningSourceVertex in RayTracingSkinning.glsl must match AnimatedVertex");

static constexpr uint32_t InitialInstanceCapacity = 256;
// Frames (calls of Record) a mesh may go unsubmitted before its structure is let go
static constexpr uint64_t RetireAfterFrames = 3;

// A mesh that never changes: built once, so the build may take longer for rays that are traced faster, and it can be
// made smaller afterwards
static constexpr RHI::rt::AccelStructBuildFlags StaticMeshFlags = RHI::rt::AccelStructBuildFlags::PreferFastTrace | RHI::rt::AccelStructBuildFlags::AllowCompaction;
// A skinned mesh: refitted to its new vertex positions every frame
static constexpr RHI::rt::AccelStructBuildFlags SkinnedMeshFlags = RHI::rt::AccelStructBuildFlags::PreferFastBuild | RHI::rt::AccelStructBuildFlags::AllowUpdate;
// The TLAS: built from scratch every frame
static constexpr RHI::rt::AccelStructBuildFlags TopLevelFlags = RHI::rt::AccelStructBuildFlags::PreferFastBuild;

// A skinned model's moved vertices between the skinning passes: the structures' updates and the rays' hits read them
static constexpr RHI::ResourceStates SkinnedVertexState = RHI::ResourceStates::ShaderResource | RHI::ResourceStates::AccelStructBuildInput;

static RHI::Buffer* GetVertices(Ref<::Model> model)
{
	return model->GetVertexBuffer()->GetRHIBuffer();
}

static RHI::Buffer* GetIndices(Ref<::Model> model)
{
	return model->GetIndexBuffer()->GetRHIBuffer();
}

bool RayTracing::IsSupported()
{
	const RHI::Device* device = RHI::GetDevice();
	return device && device->QueryFeatureSupport(RHI::Feature::RayQuery) && device->QueryFeatureSupport(RHI::Feature::BindlessResources);
}

void RayTracing::Create()
{
	ResizeView(1, 1);
	if (!IsSupported())
	{
		return;
	}
	RHI::Device* device = RHI::GetDevice();

	// These shaders only compile for a device with ray tracing: loaded here, not with the others (RenderServices::Init)
	RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/RayTracingSkinning.glsl");
	RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/RayTracingView.glsl");
	RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/GpuSpeedTestRays.glsl"); // (as GpuSpeedTest.glsl: for the cache)
	RHI::BindingLayoutDesc skinning;
	skinning.Visibility = RHI::ShaderType::Compute;
	skinning.Bindings = {
		RHI::BindingLayoutItem::Make(RHI::ResourceType::ConstantBuffer, 0), // the bones
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 1),         // the model's vertices
		RHI::BindingLayoutItem::Make(RHI::ResourceType::StorageBuffer, 2),  // the moved ones
	};
	m_SkinningLayout = device->CreateBindingLayout(skinning);
	m_SkinningPipeline = PassHelpers::CreateComputePipeline("RayTracingSkinning", { m_SkinningLayout });
	m_ViewLayout = PassHelpers::ComputeLayout::Create(0, 0, 1, { PassHelpers::SharedSampler::LinearRepeat });
	m_ViewPipeline = PassHelpers::CreateComputePipeline("RayTracingView", { m_ViewLayout.Layout, Bindings::GetTextureTableLayout(),
		Bindings::GetRayTracingLayout() });
	m_TextureSet = device->CreateBindlessTable(Bindings::GetTextureTableLayout());
	if (!m_SkinningPipeline || !m_ViewPipeline || !m_TextureSet)
	{
		Log::GetLogger()->error("RayTracing: its pipelines or its texture table not made. Ray tracing stays off.");
		return;
	}
	m_Created = true;
	CreateTopLevel(InitialInstanceCapacity);
}

void RayTracing::Destroy()
{
	*this = RayTracing(); // (what the frames in flight use is freed after them)
}

void RayTracing::CreateTopLevel(uint32_t instanceCapacity)
{
	RHI::Device* device = RHI::GetDevice();
	m_InstanceCapacity = instanceCapacity;
	RHI::rt::AccelStructDesc desc;
	desc.IsTopLevel = true;
	desc.TopLevelMaxInstances = instanceCapacity;
	desc.BuildFlags = TopLevelFlags;
	desc.DebugName = "Scene (TLAS)";
	m_TLAS = device->CreateAccelStruct(desc);

	RHI::BufferDesc table;
	table.ByteSize = (uint64_t)instanceCapacity * sizeof(GPUInstance);
	table.IsStorageBuffer = true;
	table.CpuAccess = RHI::CpuAccess::Write;
	table.DebugName = "Ray tracing instances";
	m_InstanceTable = device->CreateBuffer(table);
	memset(device->MapBuffer(m_InstanceTable.Get(), RHI::CpuAccess::Write), 0, (size_t)table.ByteSize); // (new: no frame reads it yet)
	CreateSceneSet();
}

void RayTracing::CreateSceneSet()
{
	if (!m_TLAS || !m_InstanceTable || !m_MaterialBuffer)
	{
		return; // (again when the material buffer is there)
	}
	RHI::BindingSetDesc desc;
	desc.Bindings = {
		RHI::BindingSetItem::AccelStruct(0, m_TLAS.Get()),
		RHI::BindingSetItem::Buffer(1, m_InstanceTable.Get()),
		RHI::BindingSetItem::Buffer(2, m_MaterialBuffer.Get()),
	};
	m_SceneSet = RHI::GetDevice()->CreateBindingSet(desc, Bindings::GetRayTracingLayout());
	m_Sets.Scene = m_SceneSet.Get();
	m_Sets.Textures = m_TextureSet.Get();
}

void RayTracing::SetMaterialBuffer(RHI::Buffer* materialBuffer)
{
	m_MaterialBuffer = materialBuffer;
	if (m_Created)
	{
		CreateSceneSet();
	}
}

void RayTracing::UpdateTextures()
{
	if (!m_Created)
	{
		return;
	}
	// (Only elements no frame in flight reads: the table gives one out again after they are done)
	for (const TextureTable::Write& write : m_Textures.TakeWrites())
	{
		RHI::GetDevice()->WriteBindlessTable(m_TextureSet.Get(), RHI::BindingSetItem::Texture(write.Slot, write.Texture.Get()));
	}
}

void RayTracing::BeginFrame()
{
	m_FrameInstances.clear();
}

void RayTracing::Submit(const Ref<::Model>& modelRef, const std::vector<glm::mat4>& meshTransforms,
	const std::vector<Ref<Material>>& materials, bool hiddenInMainView, bool castShadows)
{
	if (!m_Created)
	{
		return;
	}
	Ref<::Model> model = modelRef;
	const bool skinned = model->IsSkinned();
	// What the mesh passes can't draw has no instance either (see the renderer's CollectModelDraws)
	if (skinned && !model->GetObjectBindingSet())
	{
		return;
	}
	if (!model->GetVertexBuffer() || !model->GetIndexBuffer() || !GetVertices(model))
	{
		return;
	}
	const auto& meshes = model->GetDrawMeshes();
	for (size_t s = 0; s < meshes.size() && s < materials.size() && s < meshTransforms.size(); s++)
	{
		Ref<Material> material = materials[s];
		if (meshes[s]->IndexCount < 3)
		{
			continue;
		}
		FrameInstance& instance = m_FrameInstances.emplace_back();
		instance.Model = model;
		instance.Mesh = meshes[s];
		instance.Transform = meshTransforms[s];
		instance.MaterialIndex = (uint32_t)material->Get<float>("u_MaterialUniforms.MaterialIndex");
		instance.HiddenInMainView = hiddenInMainView;
		// As the passes draw them: glass on a skinned model is drawn with the opaque meshes, and glass casts a shadow
		// only when its material says so
		if (skinned)
		{
			instance.Mask = hiddenInMainView ? MaskHiddenInMainView : castShadows ? MaskOpaqueSkinned : MaskOpaqueNoShadow;
		}
		else if (material->IsGlass())
		{
			const Material::GlassShadowMode shadow = material->GetGlassShadowMode();
			instance.Mask = MaskGlass | (castShadows && shadow == Material::GlassShadowMode::Full ? MaskGlassShadow : 0u) |
				(castShadows && shadow == Material::GlassShadowMode::Tinted ? MaskGlassTinted : 0u);
		}
		else
		{
			instance.Mask = hiddenInMainView ? MaskHiddenInMainView : castShadows ? MaskOpaqueStatic : MaskOpaqueNoShadow;
		}
	}
}

RayTracing::SkinnedModel& RayTracing::GetSkinnedModel(const Ref<::Model>& modelRef)
{
	Ref<::Model> model = modelRef;
	auto [found, isNew] = m_SkinnedModels.try_emplace(model.Raw());
	SkinnedModel& skinned = found->second;
	if (!isNew)
	{
		return skinned;
	}
	skinned.Model = model;
	skinned.VertexCount = model->GetVertexBuffer()->GetSize() / (uint32_t)sizeof(AnimatedVertex);
	RHI::BufferDesc vertices;
	vertices.ByteSize = (uint64_t)std::max(skinned.VertexCount, 1u) * sizeof(Vertex);
	vertices.IsStorageBuffer = true;
	vertices.IsAccelStructBuildInput = true;
	vertices.InitialState = SkinnedVertexState;
	vertices.KeepInitialState = true;
	vertices.DebugName = "Skinned vertices";
	skinned.Vertices = RHI::GetDevice()->CreateBuffer(vertices);

	// The skinning pass's set: the model's own bone buffer (written every frame by the renderer), its vertex buffer, and
	// the buffer of moved vertices
	RHI::BindingSetDesc desc;
	desc.Bindings = {
		RHI::BindingSetItem::ConstantBuffer(0, model->GetBoneBuffer()),
		RHI::BindingSetItem::Buffer(1, GetVertices(model)),
		RHI::BindingSetItem::StorageBuffer(2, skinned.Vertices.Get()),
	};
	skinned.Set = RHI::GetDevice()->CreateBindingSet(desc, m_SkinningLayout.Get());
	return skinned;
}

RayTracing::MeshEntry* RayTracing::GetMeshEntry(const FrameInstance& instance, std::vector<MeshEntry*>& newMeshes)
{
	Ref<::Model> model = instance.Model;
	Ref<MeshPart> mesh = instance.Mesh;
	// One structure per mesh of a file for what stands still: the models using the file are instances of it. A skinned model
	// has its own, of its own moved vertices.
	const bool skinned = model->IsSkinned();
	Ref<MeshPart> fileMesh = skinned || !mesh->Source ? mesh : mesh->Source;
	auto [found, isNew] = m_Meshes.try_emplace({ skinned ? model.Raw() : nullptr, fileMesh.Raw() });
	MeshEntry& entry = found->second;
	if (!isNew)
	{
		return &entry;
	}

	const uint32_t vertexSize = skinned ? (uint32_t)sizeof(AnimatedVertex) : (uint32_t)sizeof(Vertex);
	const uint32_t modelVertexCount = model->GetVertexBuffer()->GetSize() / vertexSize;
	const uint32_t meshVertexCount = mesh->VertexCount > 0 ? mesh->VertexCount : (modelVertexCount > mesh->BaseVertex ? modelVertexCount - mesh->BaseVertex : 0);
	if (meshVertexCount == 0)
	{
		m_Meshes.erase(found);
		return nullptr;
	}
	entry.Mesh = fileMesh;
	// A skinned mesh is made of the model's moved vertices (in the static vertex's form, at the same places)
	entry.Skinned = skinned ? &GetSkinnedModel(model) : nullptr;
	entry.Vertices = skinned ? entry.Skinned->Vertices.Get() : GetVertices(model);
	entry.Indices = GetIndices(model);
	RHI::rt::GeometryTriangles& triangles = entry.Geometry.Triangles; // (positions first in the vertex; opaque: a hit is final)
	triangles.VertexBuffer = entry.Vertices.Get();
	triangles.VertexOffset = (uint64_t)mesh->BaseVertex * sizeof(Vertex);
	triangles.VertexCount = meshVertexCount;
	triangles.VertexStride = sizeof(Vertex);
	triangles.IndexBuffer = entry.Indices.Get();
	triangles.IndexOffset = (uint64_t)mesh->BaseIndex * sizeof(uint32_t);
	triangles.IndexCount = mesh->IndexCount / 3 * 3;

	RHI::rt::AccelStructDesc desc;
	desc.BottomLevelGeometries = { entry.Geometry };
	desc.BuildFlags = skinned ? SkinnedMeshFlags : StaticMeshFlags;
	desc.DebugName = skinned ? "Skinned mesh (BLAS)" : "Mesh (BLAS)";
	entry.BLAS = RHI::GetDevice()->CreateAccelStruct(desc);
	if (!entry.BLAS)
	{
		m_Meshes.erase(found);
		return nullptr;
	}
	if (!skinned)
	{
		newMeshes.push_back(&entry);
	}
	return &entry;
}

void RayTracing::RetireUnused()
{
	// The meshes first: a skinned mesh was last used no later than its model. (The frames in flight keep what they use)
	for (auto it = m_Meshes.begin(); it != m_Meshes.end();)
	{
		it = it->second.LastUsedFrame + RetireAfterFrames < m_Frame ? m_Meshes.erase(it) : std::next(it);
	}
	for (auto it = m_SkinnedModels.begin(); it != m_SkinnedModels.end();)
	{
		it = it->second.LastUsedFrame + RetireAfterFrames < m_Frame ? m_SkinnedModels.erase(it) : std::next(it);
	}
}

void RayTracing::Record(RHI::CommandList* commandList)
{
	if (!m_Created)
	{
		return;
	}
	m_Frame++;

	// Every submitted mesh's structure
	std::vector<MeshEntry*> entries(m_FrameInstances.size());
	std::vector<MeshEntry*> newMeshes, skinnedMeshes;
	std::vector<SkinnedModel*> skinnedModels;
	for (size_t i = 0; i < m_FrameInstances.size(); i++)
	{
		MeshEntry* entry = GetMeshEntry(m_FrameInstances[i], newMeshes);
		entries[i] = entry;
		if (!entry || entry->LastUsedFrame == m_Frame)
		{
			continue; // no structure, or another instance of a mesh already seen this frame
		}
		entry->LastUsedFrame = m_Frame;
		if (entry->Skinned)
		{
			skinnedMeshes.push_back(entry);
			SkinnedModel& skinned = *entry->Skinned;
			const uint32_t firstVertex = m_FrameInstances[i].Mesh->BaseVertex;
			const uint32_t endVertex = std::min(firstVertex + entry->Geometry.Triangles.VertexCount, skinned.VertexCount);
			if (skinned.LastUsedFrame != m_Frame)
			{
				skinned.LastUsedFrame = m_Frame;
				skinned.FirstVertex = firstVertex;
				skinned.EndVertex = endVertex;
				skinnedModels.push_back(&skinned);
			}
			skinned.FirstVertex = std::min(skinned.FirstVertex, firstVertex);
			skinned.EndVertex = std::max(skinned.EndVertex, endVertex);
		}
	}
	RetireUnused();

	// The static meshes' structures: the ones the GPU has built made smaller, the new ones built
	commandList->ClearState(); // (nothing kept from the pass before)
	commandList->CompactBottomLevelAccelStructs();
	std::vector<RHI::rt::BottomLevelBuildDesc> builds;
	for (const MeshEntry* entry : newMeshes)
	{
		builds.push_back({ entry->BLAS.Get(), entry->Geometry, RHI::rt::AccelStructBuildFlags::None });
	}

	if (!skinnedModels.empty())
	{
		// 1. The skinned models' vertices into this frame's pose. One barrier before all the dispatches and one after them, not
		// one per model: they write buffers of their own
		for (const SkinnedModel* skinned : skinnedModels)
		{
			commandList->SetBufferState(skinned->Vertices.Get(), RHI::ResourceStates::Storage);
		}
		commandList->CommitBarriers();
		commandList->SetEnableAutomaticBarriers(false);
		RHI::ComputeState state;
		state.Pipeline = m_SkinningPipeline.Get();
		for (const SkinnedModel* skinned : skinnedModels)
		{
			const uint32_t vertices = skinned->EndVertex - std::min(skinned->FirstVertex, skinned->EndVertex);
			state.Bindings = { skinned->Set.Get() };
			commandList->SetComputeState(state);
			commandList->SetDrawConstants(glm::ivec4((int)vertices, (int)skinned->FirstVertex, 0, 0));
			commandList->Dispatch((vertices + 63) / 64);
		}
		commandList->SetEnableAutomaticBarriers(true); // (as the renderer's lists have it)
		for (const SkinnedModel* skinned : skinnedModels)
		{
			commandList->SetBufferState(skinned->Vertices.Get(), SkinnedVertexState);
		}
		commandList->CommitBarriers();

		// 2. Their meshes' structures: built the first time, from then on refitted to the new positions
		for (MeshEntry* entry : skinnedMeshes)
		{
			builds.push_back({ entry->BLAS.Get(), entry->Geometry, entry->Built ? RHI::rt::AccelStructBuildFlags::PerformUpdate : RHI::rt::AccelStructBuildFlags::None });
			entry->Built = true;
		}
	}
	commandList->BuildBottomLevelAccelStructs(builds.data(), builds.size());
	if (!newMeshes.empty())
	{
		uint64_t bytes = 0;
		for (const MeshEntry* entry : newMeshes)
		{
			bytes += entry->BLAS->GetByteSize();
		}
		Log::GetLogger()->info("Ray tracing: {0} mesh acceleration structure(s) built, {1} KB", newMeshes.size(), bytes / 1024);
	}

	// 3. The TLAS from this frame's instances, and what a hit reads by the instance's number
	std::vector<RHI::rt::InstanceDesc> instances;
	std::vector<GPUInstance> instanceTable;
	instances.reserve(entries.size());
	instanceTable.reserve(entries.size());
	m_Stats = Stats();
	for (size_t i = 0; i < m_FrameInstances.size(); i++)
	{
		const MeshEntry* entry = entries[i];
		if (!entry)
		{
			continue;
		}
		const FrameInstance& frameInstance = m_FrameInstances[i];
		RHI::rt::InstanceDesc& instance = instances.emplace_back();
		for (int row = 0; row < 3; row++)
		{
			for (int column = 0; column < 4; column++)
			{
				instance.Transform[row * 4 + column] = frameInstance.Transform[column][row]; // glm is column-major, this is 3 rows of 4
			}
		}
		instance.InstanceID = (uint32_t)instanceTable.size();
		instance.InstanceMask = (uint8_t)frameInstance.Mask;
		instance.Flags = RHI::rt::InstanceFlags::TriangleCullDisable; // both sides, as the mesh passes draw
		instance.BottomLevelAS = entry->BLAS.Get();

		const RHI::rt::GeometryTriangles& triangles = entry->Geometry.Triangles;
		GPUInstance& tableEntry = instanceTable.emplace_back();
		tableEntry.VertexAddress = triangles.VertexBuffer->GetShaderAddress() + triangles.VertexOffset;
		tableEntry.IndexAddress = triangles.IndexBuffer->GetShaderAddress() + triangles.IndexOffset;
		tableEntry.MaterialIndex = frameInstance.MaterialIndex;
		tableEntry.Flags = frameInstance.HiddenInMainView ? InstanceHiddenInMainView : 0u;
		m_Stats.Triangles += triangles.IndexCount / 3;
	}
	const uint32_t instanceCount = (uint32_t)instances.size();
	if (instanceCount > m_InstanceCapacity)
	{
		CreateTopLevel(std::max(instanceCount, m_InstanceCapacity * 2)); // (the last frame's: freed after it)
	}
	// Written when the last frame is done (frames in flight: its rays may still read it)
	Upload::WriteBuffer(m_InstanceTable.Get(), instanceTable.data(), instanceTable.size() * sizeof(GPUInstance));
	commandList->BuildTopLevelAccelStruct(m_TLAS.Get(), instances.data(), instances.size());
	// The compute passes that trace rays read it (said here for the probes' trace too)
	commandList->SetAccelStructState(m_TLAS.Get(), RHI::ResourceStates::AccelStructRead);
	commandList->CommitBarriers();

	m_Stats.Instances = instanceCount;
	m_Stats.Meshes = (uint32_t)m_Meshes.size();
	m_Stats.SkinnedModels = (uint32_t)skinnedModels.size();
	m_Stats.Textures = m_Textures.GetCount();
	m_Stats.StructureBytes = m_TLAS->GetByteSize();
	for (const auto& [mesh, entry] : m_Meshes)
	{
		m_Stats.StructureBytes += entry.BLAS->GetByteSize();
	}
}

void RayTracing::ResizeView(uint32_t width, uint32_t height)
{
	m_ViewWidth = std::max(width, 1u);
	m_ViewHeight = std::max(height, 1u);
	ReleaseView();
}

void RayTracing::ReleaseView()
{
	m_ViewSet = nullptr;
	m_ViewImage = nullptr; // (freed after the frames in flight)
}

void RayTracing::RecordView(RHI::CommandList* commandList, View view, const glm::mat4& viewProjection)
{
	if (!m_Created || !m_Sets.Scene || m_ViewWidth == 0)
	{
		return;
	}
	if (!m_ViewImage)
	{
		m_ViewImage = PassHelpers::CreateComputeTexture(ViewFormat, m_ViewWidth, m_ViewHeight, "Ray-traced view", 1, 0.0f);
		m_ViewSet = m_ViewLayout.CreateSet({}, { m_ViewImage });
	}
	ViewPush push;
	push.InverseViewProjection = glm::inverse(viewProjection);
	push.Params = glm::ivec4((int)view, (int)MaskOpaqueInMainView, 0, 0); // the opaque meshes: what the G-buffer's views show
	commandList->ClearState(); // (nothing kept from the pass before)
	PassHelpers::DispatchOver(commandList, m_ViewPipeline.Get(), { m_ViewSet.Get(), m_Sets.Textures, m_Sets.Scene }, &push, sizeof(push),
		m_ViewImage->GetDesc().Width, m_ViewImage->GetDesc().Height);
}
