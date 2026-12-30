#pragma once

#include "Bindings.h"
#include "MaterialLibrary.h"
#include "PassHelpers.h"
#include "TextureTable.h"

#include "Core/Ref.h"
#include "Renderer/Resources/Model.h"

#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>


/**
 * The scene as rays see it (EditorAppScene, Phase G of docs/rendering/SSAO_GI_RayTracing_Guide.html): acceleration
 * structures over the meshes, and everything a compute shader needs to trace a ray (a ray query) and read the surface
 * and the material it hit. The ray-traced effects (Phase H) are built on this; so far it shows the ray-traced debug
 * views.
 *
 * Needs a GPU with ray tracing (IsSupported). Without one, Create only makes the debug view's image (black), and
 * everything else does nothing.
 *
 * Acceleration structures:
 *   - One bottom-level structure (BLAS) per mesh: the triangles of one part of a model, in the model's own space. Built
 *     once, in the frame the mesh is first submitted, and made smaller (compacted) a few frames later, when the GPU has
 *     built it: nothing waits for the GPU. Models that share a mesh share its structure.
 *   - A skinned model's vertices are moved by its bones in a compute pass every frame (RayTracingSkinning.glsl), into a
 *     buffer of its own; its meshes' structures are refitted to the new positions (an update: much cheaper than a build).
 *   - One top-level structure (TLAS), built every frame the rays are used: an instance per submitted mesh, with the
 *     transform the mesh is drawn with, a group (the ray mask: opaque or glass) and its number in the instance table.
 *
 * The ray tracing sets (of a shader that includes Include/RayTracing.glslh; GetSets): set 2, the array of all textures
 * (GetTextureTable, filled by the material buffer), a bindless table; set 3, the TLAS, the instance table (each mesh's
 * vertices, indices and material) and the material buffer.
 *
 * A frame: BeginFrame, Submit for every model that is drawn, then Record in the frame's command list, before any pass
 * that traces rays. RecordView draws a debug view into the view image. All through the RHI (docs/rendering/RHI_Plan.html,
 * R4.2: Feature::RayQuery, RayTracingAccelStruct, BindlessResources).
 *
 * Owns: the structures, the skinned vertex buffers, the instance table, the texture table, the two compute pipelines,
 * their binding sets and the view image.
 */
class RayTracing
{
public:
	static constexpr RHI::Format ViewFormat = RHI::Format::RGBA8_UNORM;
	// The groups an instance can be in (a ray chooses which it can hit): RayMask... in Include/RayTracing.glslh
	static constexpr uint32_t MaskOpaqueStatic = 0x01;  // opaque meshes of the models that stand still
	static constexpr uint32_t MaskGlass = 0x02;         // glass meshes
	static constexpr uint32_t MaskOpaqueSkinned = 0x04; // the meshes of skinned models (all drawn as opaque)
	static constexpr uint32_t MaskGlassShadow = 0x08;   // glass whose material casts a full shadow (with MaskGlass)
	static constexpr uint32_t MaskGlassTinted = 0x10;   // glass whose shadow has its color (with MaskGlass)
	// Opaque meshes, still or skinned, of models hidden in the main view (ModelComponent::HiddenInMainView: the first-person
	// player's own body). In this group only, so a ray that stands for what the main view shows can leave them out
	static constexpr uint32_t MaskHiddenInMainView = 0x20;
	// Opaque meshes of models that cast no shadow (ModelComponent::CastShadows off): seen by all rays but those towards a light
	static constexpr uint32_t MaskOpaqueNoShadow = 0x40;
	static constexpr uint32_t MaskOpaqueInMainView = MaskOpaqueStatic | MaskOpaqueSkinned | MaskOpaqueNoShadow;
	static constexpr uint32_t MaskOpaque = MaskOpaqueInMainView | MaskHiddenInMainView;
	// GPUInstance::Flags
	static constexpr uint32_t InstanceHiddenInMainView = 0x01; // of a model hidden in the main view (glass too)

	// What the view image shows (RayTracingView.glsl)
	enum class View { Normals = 0, Albedo, Instances };

	// An entry of the instance table. std430, 24 bytes: must match RayTracingInstance in Include/RayTracing.glslh
	struct GPUInstance
	{
		uint64_t VertexAddress = 0; // the mesh's first vertex (56 bytes each: Vertex), by RHI::Buffer::GetShaderAddress
		uint64_t IndexAddress = 0;  // the mesh's first index
		uint32_t MaterialIndex = 0; // the mesh's entry in the material buffer
		uint32_t Flags = 0;
	};

	// The push constants of RayTracingView.glsl
	struct ViewPush
	{
		glm::mat4 InverseViewProjection;
		glm::ivec4 Params;
	};

	struct Stats
	{
		uint32_t Instances = 0;       // meshes in the TLAS this frame
		uint32_t Meshes = 0;          // bottom-level structures alive
		uint32_t SkinnedModels = 0;   // skinned and refitted this frame
		uint64_t Triangles = 0;       // in the instances
		uint64_t StructureBytes = 0; // the bottom-level structures and the TLAS
		uint32_t Textures = 0;        // in the array of all textures
	};

	// The device traces rays (RHI::Feature::RayQuery)
	static bool IsSupported();

	void Create();
	void Destroy();

	// The array of all textures, for the material buffer's map indices. Null without ray tracing.
	TextureTable* GetTextureTable() { return m_Created ? &m_Textures : nullptr; }
	// Writes the textures that were given an element since the last call into the table (after the material buffer's Update)
	void UpdateTextures();
	// The material buffer for the set: at startup, and when a bigger buffer replaced it
	void SetMaterialBuffer(RHI::Buffer* materialBuffer);

	void BeginFrame();
	// A model that is drawn this frame, at the level of detail it is drawn at (Model::GetDrawMeshes). meshTransforms: the
	// world transform each of its meshes is drawn with; materials:
	// each mesh's material (a mesh without one is left out, as in the mesh passes). hiddenInMainView: the model is
	// ModelComponent::HiddenInMainView (see MaskHiddenInMainView).
	void Submit(const Ref<::Model>& model, const std::vector<glm::mat4>& meshTransforms,
		const std::vector<Ref<Material>>& materials, bool hiddenInMainView = false, bool castShadows = true);
	// New meshes get their structures, the skinned models are skinned and refitted, the TLAS is built
	// from the submitted meshes. Afterwards compute shaders can trace rays against this frame's scene.
	void Record(RHI::CommandList* commandList);

	// Sets 2 and 3 of the shaders that trace rays (after Record: this frame's scene). Null without ray tracing
	const Bindings::RayTracingSets* GetSets() const { return m_Sets.Scene ? &m_Sets : nullptr; }

	// The view image follows the viewport's size. It is made by RecordView, and goes with ReleaseView while no ray-traced debug view
	// is shown: the set that shows it is made again (GetViewTexture)
	void ResizeView(uint32_t width, uint32_t height);
	void ReleaseView();
	// After Record: a ray per pixel from the camera into the view image
	void RecordView(RHI::CommandList* commandList, View view, const glm::mat4& viewProjection);
	RHI::Texture* GetViewTexture() const { return m_ViewImage.Get(); } // null: no view recorded

	const Stats& GetStats() const { return m_Stats; }

private:
	// A skinned model: its vertices in this frame's pose
	struct SkinnedModel
	{
		Ref<::Model> Model;
		RHI::BufferHandle Vertices; // Vertex, one per vertex of the model
		uint32_t VertexCount = 0;
		uint32_t FirstVertex = 0, EndVertex = 0; // the vertices of the meshes submitted this frame (one level of detail's)
		RHI::BindingSetHandle Set; // the skinning pass's: bones, source, destination
		uint64_t LastUsedFrame = 0;
	};

	// A mesh's bottom-level structure
	struct MeshEntry
	{
		Ref<MeshPart> Mesh; // keeps the key (its address) from being reused while the entry lives
		RHI::rt::AccelStructHandle BLAS;
		RHI::BufferHandle Vertices, Indices; // the model's (a skinned one's: the moved vertices): the hits read them by address
		RHI::rt::GeometryDesc Geometry;      // the mesh in them
		SkinnedModel* Skinned = nullptr;     // the model whose bones move it (null: a static mesh)
		bool Built = false;                  // skinned: built once, from then on updated
		uint64_t LastUsedFrame = 0;
	};

	struct FrameInstance
	{
		Ref<::Model> Model;
		Ref<MeshPart> Mesh;
		glm::mat4 Transform;
		uint32_t MaterialIndex = 0;
		uint32_t Mask = MaskOpaqueStatic;
		bool HiddenInMainView = false;
	};

	// newMeshes: gets the entry when it is a new static one (built by Record)
	MeshEntry* GetMeshEntry(const FrameInstance& instance, std::vector<MeshEntry*>& newMeshes);
	SkinnedModel& GetSkinnedModel(const Ref<::Model>& model);
	void RetireUnused();
	void CreateTopLevel(uint32_t instanceCapacity);
	void CreateSceneSet();

	bool m_Created = false; // with ray tracing
	uint64_t m_Frame = 0;   // counts the calls of Record

	// By mesh; a skinned model's by the model too (its levels of detail above 0 are the file's, shared by its entities)
	std::map<std::pair<const ::Model*, const MeshPart*>, MeshEntry> m_Meshes;
	std::unordered_map<const ::Model*, SkinnedModel> m_SkinnedModels;
	std::vector<FrameInstance> m_FrameInstances;

	RHI::rt::AccelStructHandle m_TLAS;
	uint32_t m_InstanceCapacity = 0;
	RHI::BufferHandle m_InstanceTable; // GPUInstance per instance: what a hit reads
	RHI::BufferHandle m_MaterialBuffer;

	TextureTable m_Textures;
	RHI::BindlessTableHandle m_TextureSet; // set 2: the array of all textures
	RHI::BindingSetHandle m_SceneSet;      // set 3: TLAS, instance table, material buffer
	Bindings::RayTracingSets m_Sets;

	RHI::BindingLayoutHandle m_SkinningLayout;
	RHI::ComputePipelineHandle m_SkinningPipeline;
	PassHelpers::ComputeLayout m_ViewLayout;
	RHI::ComputePipelineHandle m_ViewPipeline;
	RHI::BindingSetHandle m_ViewSet; // the view pass's set 0: the view image
	RHI::TextureHandle m_ViewImage;  // made by RecordView, only while a ray-traced debug view is shown
	uint32_t m_ViewWidth = 0, m_ViewHeight = 0;
	Stats m_Stats;
};
