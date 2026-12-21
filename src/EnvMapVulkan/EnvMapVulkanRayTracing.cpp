#include "EnvMapVulkanRayTracing.h"
#include "EnvMapVulkanUpload.h"
#include "Core/EnginePaths.h"

#include "H2M/Platform/Vulkan/VulkanIndexBufferH2M.h"
#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"
#include "H2M/Platform/Vulkan/VulkanVertexBufferH2M.h"
#include "H2M/Renderer/RendererH2M.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstring>


static_assert(sizeof(EnvMapVulkanRayTracing::GPUInstance) == 24, "std430 layout mismatch with RayTracingInstance in Include/RayTracing.glslh");
static_assert(sizeof(EnvMapVulkanRayTracing::ViewPush) == 80, "layout mismatch with the RayTracingViewPush block in RayTracingView.glsl");
static_assert(sizeof(H2M::VertexH2M) == 56, "RayTracingVertex in Include/RayTracing.glslh must match H2M::VertexH2M");
static_assert(sizeof(H2M::AnimatedVertex) == 88, "SkinningSourceVertex in RayTracingSkinning.glsl must match H2M::AnimatedVertex");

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

static RHI::Buffer* GetVertices(H2M::RefH2M<H2M::ModelH2M> model)
{
	return model->GetVertexBuffer().As<H2M::VulkanVertexBufferH2M>()->GetBuffer();
}

static RHI::Buffer* GetIndices(H2M::RefH2M<H2M::ModelH2M> model)
{
	return H2M::RefH2M<H2M::VulkanIndexBufferH2M>(model->GetIndexBuffer())->GetBuffer();
}

bool EnvMapVulkanRayTracing::IsSupported()
{
	const RHI::Device* device = RHI::GetDevice();
	return device && device->QueryFeatureSupport(RHI::Feature::RayQuery) && device->QueryFeatureSupport(RHI::Feature::BindlessResources);
}

void EnvMapVulkanRayTracing::Create()
{
	ResizeView(1, 1); // (a black texel until the viewport's size is known)
	if (!IsSupported())
	{
		return;
	}
	RHI::Device* device = RHI::GetDevice();

	// These shaders only compile for a device with ray tracing: loaded here, not with the others (RendererH2M::Init)
	H2M::RendererH2M::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/RayTracingSkinning.glsl");
	H2M::RendererH2M::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/RayTracingView.glsl");
	RHI::BindingLayoutDesc skinning;
	skinning.Visibility = RHI::ShaderType::Compute;
	skinning.Bindings = {
		RHI::BindingLayoutItem::Make(RHI::ResourceType::ConstantBuffer, 0), // the bones
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 1),         // the model's vertices
		RHI::BindingLayoutItem::Make(RHI::ResourceType::StorageBuffer, 2),  // the moved ones
	};
	m_SkinningLayout = device->CreateBindingLayout(skinning);
	m_SkinningPipeline = EnvMapVulkanRHI::CreateComputePipeline("RayTracingSkinning", { m_SkinningLayout });
	m_ViewLayout = EnvMapVulkanRHI::ComputeLayout::Create(0, 0, 1, { EnvMapVulkanRHI::SharedSampler::LinearRepeat });
	m_ViewPipeline = EnvMapVulkanRHI::CreateComputePipeline("RayTracingView", { m_ViewLayout.Layout, EnvMapVulkanBindings::GetTextureTableLayout(),
		EnvMapVulkanBindings::GetRayTracingLayout() });
	m_TextureSet = device->CreateBindlessTable(EnvMapVulkanBindings::GetTextureTableLayout());
	if (!m_SkinningPipeline || !m_ViewPipeline || !m_TextureSet)
	{
		Log::GetLogger()->error("EnvMapVulkanRayTracing: its pipelines or its texture table not made. Ray tracing stays off.");
		return;
	}
	m_Created = true;
	CreateTopLevel(InitialInstanceCapacity);
}

void EnvMapVulkanRayTracing::Destroy()
{
	*this = EnvMapVulkanRayTracing(); // (what the frames in flight use is freed after them)
}

void EnvMapVulkanRayTracing::CreateTopLevel(uint32_t instanceCapacity)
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

void EnvMapVulkanRayTracing::CreateSceneSet()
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
	m_SceneSet = RHI::GetDevice()->CreateBindingSet(desc, EnvMapVulkanBindings::GetRayTracingLayout());
	m_Sets.Scene = m_SceneSet.Get();
	m_Sets.Textures = m_TextureSet.Get();
}

void EnvMapVulkanRayTracing::SetMaterialBuffer(RHI::Buffer* materialBuffer)
{
	m_MaterialBuffer = materialBuffer;
	if (m_Created)
	{
		CreateSceneSet();
	}
}

void EnvMapVulkanRayTracing::UpdateTextures()
{
	if (!m_Created)
	{
		return;
	}
	// (Only elements no frame in flight reads: the table gives one out again after they are done)
	for (const EnvMapVulkanTextureTable::Write& write : m_Textures.TakeWrites())
	{
		RHI::GetDevice()->WriteBindlessTable(m_TextureSet.Get(), RHI::BindingSetItem::Texture(write.Slot, write.Texture.Get()));
	}
}

void EnvMapVulkanRayTracing::BeginFrame()
{
	m_FrameInstances.clear();
}

void EnvMapVulkanRayTracing::Submit(const H2M::RefH2M<H2M::ModelH2M>& modelRef, const std::vector<glm::mat4>& meshTransforms,
	const std::vector<H2M::RefH2M<EnvMapVulkanMaterial>>& materials)
{
	if (!m_Created)
	{
		return;
	}
	H2M::RefH2M<H2M::ModelH2M> model = modelRef;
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
		H2M::RefH2M<EnvMapVulkanMaterial> material = materials[s];
		if (meshes[s]->IndexCount < 3)
		{
			continue;
		}
		FrameInstance& instance = m_FrameInstances.emplace_back();
		instance.Model = model;
		instance.Mesh = meshes[s];
		instance.Transform = meshTransforms[s];
		instance.MaterialIndex = (uint32_t)material->Get<float>("u_MaterialUniforms.MaterialIndex");
		// As the passes draw them: glass on a skinned model is drawn with the opaque meshes, and glass casts a shadow
		// only when its material says so
		if (skinned)
		{
			instance.Mask = MaskOpaqueSkinned;
		}
		else if (material->IsGlass())
		{
			const EnvMapVulkanMaterial::GlassShadowMode shadow = material->GetGlassShadowMode();
			instance.Mask = MaskGlass | (shadow == EnvMapVulkanMaterial::GlassShadowMode::Full ? MaskGlassShadow : 0u) |
				(shadow == EnvMapVulkanMaterial::GlassShadowMode::Tinted ? MaskGlassTinted : 0u);
		}
		else
		{
			instance.Mask = MaskOpaqueStatic;
		}
	}
}

EnvMapVulkanRayTracing::SkinnedModel& EnvMapVulkanRayTracing::GetSkinnedModel(const H2M::RefH2M<H2M::ModelH2M>& modelRef)
{
	H2M::RefH2M<H2M::ModelH2M> model = modelRef;
	auto [found, isNew] = m_SkinnedModels.try_emplace(model.Raw());
	SkinnedModel& skinned = found->second;
	if (!isNew)
	{
		return skinned;
	}
	skinned.Model = model;
	skinned.VertexCount = model->GetVertexBuffer()->GetSize() / (uint32_t)sizeof(H2M::AnimatedVertex);
	RHI::BufferDesc vertices;
	vertices.ByteSize = (uint64_t)std::max(skinned.VertexCount, 1u) * sizeof(H2M::VertexH2M);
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
		RHI::BindingSetItem::ConstantBuffer(0, model->GetMeshShader().As<H2M::VulkanShaderH2M>()->GetUniformBuffer(0, H2M::VulkanShaderH2M::ObjectDescriptorSet).Handle.Get()),
		RHI::BindingSetItem::Buffer(1, GetVertices(model)),
		RHI::BindingSetItem::StorageBuffer(2, skinned.Vertices.Get()),
	};
	skinned.Set = RHI::GetDevice()->CreateBindingSet(desc, m_SkinningLayout.Get());
	return skinned;
}

EnvMapVulkanRayTracing::MeshEntry* EnvMapVulkanRayTracing::GetMeshEntry(const FrameInstance& instance, std::vector<MeshEntry*>& newMeshes)
{
	H2M::RefH2M<H2M::ModelH2M> model = instance.Model;
	H2M::RefH2M<H2M::MeshH2M> mesh = instance.Mesh;
	// One structure per mesh of a file for what stands still: the models using the file are instances of it. A skinned model
	// has its own, of its own moved vertices.
	const bool skinned = model->IsSkinned();
	H2M::RefH2M<H2M::MeshH2M> fileMesh = skinned || !mesh->Source ? mesh : mesh->Source;
	auto [found, isNew] = m_Meshes.try_emplace({ skinned ? model.Raw() : nullptr, fileMesh.Raw() });
	MeshEntry& entry = found->second;
	if (!isNew)
	{
		return &entry;
	}

	const uint32_t vertexSize = skinned ? (uint32_t)sizeof(H2M::AnimatedVertex) : (uint32_t)sizeof(H2M::VertexH2M);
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
	triangles.VertexOffset = (uint64_t)mesh->BaseVertex * sizeof(H2M::VertexH2M);
	triangles.VertexCount = meshVertexCount;
	triangles.VertexStride = sizeof(H2M::VertexH2M);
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

void EnvMapVulkanRayTracing::RetireUnused()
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

void EnvMapVulkanRayTracing::Record(RHI::CommandList* commandList)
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
	commandList->ClearState(); // (the frame's Vulkan commands before it bound their own)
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
		tableEntry.VertexAddress = triangles.VertexBuffer->GetGpuVirtualAddress() + triangles.VertexOffset;
		tableEntry.IndexAddress = triangles.IndexBuffer->GetGpuVirtualAddress() + triangles.IndexOffset;
		tableEntry.MaterialIndex = frameInstance.MaterialIndex;
		m_Stats.Triangles += triangles.IndexCount / 3;
	}
	const uint32_t instanceCount = (uint32_t)instances.size();
	if (instanceCount > m_InstanceCapacity)
	{
		CreateTopLevel(std::max(instanceCount, m_InstanceCapacity * 2)); // (the last frame's: freed after it)
	}
	// Written when the last frame is done (frames in flight: its rays may still read it)
	EnvMapVulkanUpload::WriteBuffer(m_InstanceTable.Get(), instanceTable.data(), instanceTable.size() * sizeof(GPUInstance));
	commandList->BuildTopLevelAccelStruct(m_TLAS.Get(), instances.data(), instances.size());
	// The compute passes that trace rays read it (said here for the probes' trace too, which records Vulkan commands until R4.3)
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

void EnvMapVulkanRayTracing::ResizeView(uint32_t width, uint32_t height)
{
	m_ViewImage = EnvMapVulkanRHI::CreateComputeTexture(ViewFormat, std::max(width, 1u), std::max(height, 1u), "Ray-traced view", 1, 0.0f);
	if (m_Created)
	{
		m_ViewSet = m_ViewLayout.CreateSet({}, { m_ViewImage });
	}
}

void EnvMapVulkanRayTracing::RecordView(RHI::CommandList* commandList, View view, const glm::mat4& viewProjection)
{
	if (!m_Created || !m_Sets.Scene || !m_ViewSet)
	{
		return;
	}
	ViewPush push;
	push.InverseViewProjection = glm::inverse(viewProjection);
	push.Params = glm::ivec4((int)view, (int)MaskOpaque, 0, 0); // the opaque meshes: what the G-buffer's views show
	commandList->ClearState(); // (the frame's Vulkan commands before it bound their own)
	EnvMapVulkanRHI::DispatchOver(commandList, m_ViewPipeline.Get(), { m_ViewSet.Get(), m_Sets.Textures, m_Sets.Scene }, &push, sizeof(push),
		m_ViewImage->GetDesc().Width, m_ViewImage->GetDesc().Height);
}
