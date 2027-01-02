#pragma once

#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>


/**
 * What the renderer's passes drawn through the RHI share (docs/rendering/RHI_Plan.html, R2.1 on):
 * - their shaders, from the shader library's binaries (compiled, cached and packed: Platform/RHI/RHIShader);
 * - the shared samplers of Include/Samplers.glslh (set 0, bindings 18 to 21), as RHI samplers made once;
 * - the fullscreen quad (the renderer's buffers) and its vertex input layout;
 * - render passes into a Framebuffer's RHI textures (a color target, and a depth target when asked for).
 */
namespace PassHelpers
{
	// Include/Samplers.glslh's samplers, by their bindings
	enum class SharedSampler : uint32_t
	{
		LinearRepeat = 18,
		LinearClamp = 19,
		NearestClamp = 20,
		ShadowCompare = 21,
	};

	// A constant buffer the CPU writes (CpuAccess::Write, mapped as long as it lives; zero when made). Written through a
	// command list (WriteBuffer: when no frame in flight reads it any more), or through Mapped when no frame in flight can
	// read it (one of a buffer per frame slot, or a new one)
	struct MappedConstantBuffer
	{
		RHI::BufferHandle Handle;
		void* Mapped = nullptr;
		uint32_t Size = 0;

		static MappedConstantBuffer Create(uint32_t size, const char* name);
		// Into Mapped at once (at most Size bytes)
		void WriteMapped(const void* data, uint32_t size) const;
	};

	// The quad the fullscreen passes draw (Renderer's: a position and a texture coordinate a vertex)
	void Init(RHI::Buffer* quadVertices, RHI::Buffer* quadIndices, uint32_t quadIndexCount);
	void Shutdown();

	RHI::Sampler* GetSampler(SharedSampler sampler);
	// The samplers' items, in a binding layout and in a binding set
	void AddSamplers(RHI::BindingLayoutDesc& desc, std::initializer_list<SharedSampler> samplers);
	void AddSamplers(RHI::BindingSetDesc& desc, std::initializer_list<SharedSampler> samplers);

	// A stage of a shader of the library (by its name, as RenderServices's library has it). Null: no such stage (logged)
	RHI::ShaderHandle LoadShader(const std::string& name, RHI::ShaderType stage);

	RHI::VertexInputLayout* GetQuadInputLayout();
	// The quad's buffers (a pass that draws it with its own state: the scene pass's grid)
	RHI::Buffer* GetQuadVertices();
	RHI::Buffer* GetQuadIndices();
	uint32_t GetQuadIndexCount();
	// A render state for a quad over the target: no culling, no depth test (blending as given)
	RHI::RenderState QuadRenderState();

	// What a pass draws into, when it isn't the picture itself but the window's back buffer: that is as the screen's own rows go (a
	// phone held sideways: turned by Turns quarters clockwise, Swapchain::GetQuarterTurns), with Y down
	struct PictureTarget
	{
		RHI::Format Format = RHI::Format::UNKNOWN;
		glm::uvec2 Size = glm::uvec2(0); // its own width and height
		uint32_t Turns = 0;
		bool Flipped = false;

		glm::vec2 GetTurn() const; // the cosine and the sine
	};

	// The quad drawn with the pipeline and the bindings over width x height (flipped: Y down, as the window's image is)
	void DrawQuad(RHI::CommandList* commandList, RHI::GraphicsPipeline* pipeline, const std::vector<RHI::BindingSet*>& bindings,
		uint32_t width, uint32_t height, const void* constants = nullptr, size_t constantsSize = 0, bool flipped = false);

	// A render pass into a color texture (and a depth texture when given): cleared, or what it holds kept (LoadOp::Load)
	void BeginRenderPass(RHI::CommandList* commandList, RHI::Texture* color, RHI::LoadOp load, const RHI::Color& clearColor = RHI::Color(),
		RHI::Texture* depth = nullptr, const char* name = "");

	// A render pass after the scene pass (the particles) or while it is paused (the decals): into the scene's color, what it holds kept, with its depth
	// tested read-only and sampled (DepthRead | ShaderResource: set before, by the renderer). At its end (EndAfterScenePass)
	// the color is left in ShaderResource, as the scene pass leaves it
	void BeginAfterScenePass(RHI::CommandList* commandList, RHI::Texture* color, RHI::Texture* depth, const char* name);
	void EndAfterScenePass(RHI::CommandList* commandList, RHI::Texture* color);

	// The vertex and fragment stages of a library shader into desc (VS, FS). False: one is missing (logged)
	bool LoadShaders(const std::string& name, RHI::GraphicsPipelineDesc& desc);
	// A pipeline for the target's formats. Null: not made (logged, with the name)
	RHI::GraphicsPipelineHandle CreatePipeline(const RHI::GraphicsPipelineDesc& desc, const RHI::FramebufferInfo& target, const std::string& name);

	// A library shader's compute pipeline (R4) with the binding layouts of the sets it binds; the draw constants' layout
	// (Bindings::GetDrawLayout) is added, unless one of them is in its register space (the ray tracing set's,
	// which has the draw constants too). Null: not made (logged)
	RHI::ComputePipelineHandle CreateComputePipeline(const std::string& shaderName, std::vector<RHI::BindingLayoutHandle> layouts);

	// A texture compute passes write and later passes sample (the ambient occlusion's, the reflections', the temporal
	// filter's history): in ShaderResource between command lists (KeepInitialState), cleared to clearValue in all channels
	// and mips
	RHI::TextureHandle CreateComputeTexture(RHI::Format format, uint32_t width, uint32_t height, const char* name, uint32_t mipLevels = 1, float clearValue = 1.0f);

	// A texture in a compute pass's set: all its mips, or one
	struct ComputeTexture
	{
		static constexpr uint32_t AllMips = ~0u;
		RHI::Texture* Texture = nullptr;
		uint32_t Mip = AllMips;
		ComputeTexture(RHI::Texture* texture, uint32_t mip = AllMips) : Texture(texture), Mip(mip) {}
		ComputeTexture(const RHI::TextureHandle& texture, uint32_t mip = AllMips) : Texture(texture.Get()), Mip(mip) {}
	};

	// The binding layout most compute passes' own set has: the textures it reads (bindings 0, 1, ...), then the storage
	// textures it writes, and the shared samplers it reads with (in register space 0: Include/Samplers.glslh)
	struct ComputeLayout
	{
		RHI::BindingLayoutHandle Layout;
		uint32_t TextureCount = 0;
		std::vector<SharedSampler> Samplers;

		static ComputeLayout Create(uint32_t registerSpace, uint32_t textures, uint32_t storageTextures, std::initializer_list<SharedSampler> samplers = {});
		// (A storage texture without a mip: its first)
		RHI::BindingSetHandle CreateSet(const std::vector<ComputeTexture>& textures, const std::vector<ComputeTexture>& storageTextures) const;
	};

	// A dispatch of 8 x 8 thread groups over width x height texels. Automatic barriers (the renderer's command lists ask for
	// them) put the sets' textures into the states they need; what a pass writes last, for shaders outside the compute
	// passes, it puts into ShaderResource itself. After commands recorded around the RHI: CommandList::ClearState first
	void DispatchOver(RHI::CommandList* commandList, RHI::ComputePipeline* pipeline, const std::vector<RHI::BindingSet*>& bindings,
		const void* constants, size_t constantsSize, uint32_t width, uint32_t height);

	// The state the scene pass's draws had as Pipeline objects (kept by their RHI pipelines, R3.3b): no culling (front faces
	// counter-clockwise, for gl_FrontFacing), the depth tested and written (less or equal), the color blended by its alpha
	// (source alpha, one minus source alpha) and the alpha written as it comes
	RHI::RenderState BlendedRenderState();

	// ---- Meshes (the shadow passes, the G-buffer prepass, the scene pass)

	// The mesh vertices: Model's Vertex (locations 0 to 4: position, normal, tangent, binormal, texture coordinate) and
	// AnimatedVertex (and 5, 6: the bone indices and weights)
	enum class MeshVertex
	{
		Static,
		Skinned,
	};
	constexpr uint32_t MeshInstanceLocation = 7; // Include/MeshInstance.glslh, Include/MeshVertexMotion.glslh: a mat4 at 7 to 10

	// The vertex input of a mesh pipeline: the model's whole vertex (its stride), of it the attributes at usedLocations
	// (empty: all of them), each at its location; instanceTransform: a mat4 per instance from vertex buffer slot 1 at
	// MeshInstanceLocation (an instanced copy's transform, or the G-buffer prepass's previous transform of the draw)
	RHI::VertexInputLayoutHandle CreateMeshInputLayout(MeshVertex vertex, const std::vector<uint32_t>& usedLocations, bool instanceTransform,
		RHI::Shader* vertexShader = nullptr);

	// The whole mesh vertex as a per-instance input from vertex buffer slot 1, each attribute at its location (the editor's
	// vectors: one instance a mesh vertex, its line's two vertices made in the vertex stage)
	RHI::VertexInputLayoutHandle CreateMeshInstanceInputLayout(MeshVertex vertex, RHI::Shader* vertexShader = nullptr);

	// The state of a pass's draws (a pass of many meshes): the viewport over its target; the pipeline, the sets and the
	// vertex and index buffers set for each draw, and sent only when they differ from the draw before's (the meshes of a
	// model mostly share them)
	struct DrawState
	{
		RHI::CommandList* CommandList = nullptr;
		RHI::GraphicsState State;

		// After the render pass began: no state yet, the viewport over width x height
		void Reset(uint32_t width, uint32_t height);
		// The state for the next draws (slot1: a second vertex buffer, per instance; vertices null: none, the vertex stage
		// makes its vertices; indices null: Draw, not DrawIndexed). False without a pipeline (skip the draw). State.LineWidth
		// is the caller's to set, for a pipeline that draws lines (it isn't compared: set it with the pipeline)
		bool Set(RHI::GraphicsPipeline* pipeline, std::initializer_list<RHI::BindingSet*> sets, RHI::Buffer* vertices, RHI::Buffer* indices,
			RHI::Buffer* slot1 = nullptr);
	};

	// The mesh shaders' draw constants (128 bytes, Include/DrawConstants.glslh): a matrix for the vertex stage, then from byte
	// 64 on the fragment stage's values (a material's, a terrain's, a glass's), at most 64 bytes
	void SetMeshDrawConstants(RHI::CommandList* commandList, const glm::mat4& transform, const void* values, size_t valuesSize);

	// A mesh of the bound buffers (counted by the profiler)
	void DrawMesh(RHI::CommandList* commandList, uint32_t indexCount, uint32_t baseIndex, uint32_t baseVertex, uint32_t instanceCount = 1,
		uint32_t firstInstance = 0);
	// The same mesh's edges, from the model's edge index buffer bound (IndexBuffer::CreateEdges); the numbers are its triangles'
	void DrawMeshEdges(RHI::CommandList* commandList, uint32_t indexCount, uint32_t baseIndex, uint32_t baseVertex);
}

// A pass's shaders, binding layouts (by register space) and graphics pipelines (one per target's formats, made the first
// time they are asked for)
class RHIPass
{
public:
	// shaderName: the library's; stages: its vertex and fragment stages
	bool Create(const std::string& shaderName, const std::vector<RHI::BindingLayoutDesc>& layouts, const RHI::RenderState& state,
		RHI::VertexInputLayout* vertexInput = nullptr);
	void Destroy();
	bool IsValid() const { return m_VertexShader && m_FragmentShader && !m_Layouts.empty(); }

	RHI::GraphicsPipeline* GetPipeline(RHI::Format colorFormat, RHI::Format depthFormat = RHI::Format::UNKNOWN);
	RHI::BindingLayout* GetLayout(size_t index = 0) const { return index < m_Layouts.size() ? m_Layouts[index].Get() : nullptr; }
	RHI::BindingSetHandle CreateBindingSet(const RHI::BindingSetDesc& desc, size_t layout = 0) const;

private:
	std::string m_Name;
	RHI::ShaderHandle m_VertexShader, m_FragmentShader;
	std::vector<RHI::BindingLayoutHandle> m_Layouts;
	RHI::RenderState m_State;
	RHI::VertexInputLayoutHandle m_VertexInput;
	std::vector<std::pair<std::pair<RHI::Format, RHI::Format>, RHI::GraphicsPipelineHandle>> m_Pipelines;
};
