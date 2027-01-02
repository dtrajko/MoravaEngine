#pragma once

#include "PassHelpers.h"

#include <glm/glm.hpp>


/**
 * The scene passes through the RHI (docs/rendering/RHI_Plan.html, R3.3b, R3.3c): the main view's, the water's planar
 * reflection and the views of the cameras that draw into a render texture. Each draws into an HDR color and a depth target
 * of the same formats (GetFramebufferInfo). A pass is begun with its color cleared (and its depth: the main view's keeps
 * the prepass's), paused for a copy of the scene (the water's, the glass's: a shader can't read the image it draws into)
 * or for the decals (they sample the depth), and continued with what it holds kept, then ended with its color sampled (ShaderResource). One pass at a time.
 *
 * Owns the pipelines of the passes' own draws: the opaque meshes (the PBR shaders: in the main view depth EQUAL against
 * the prepass and not written, so the fragment shader runs once per pixel; where there is no prepass, depth tested and
 * written, the cutout materials' pixels discarded), the skybox and the editor's grid. The water, the glass, the trails and
 * the probe balls own theirs, made for GetFramebufferInfo().
 */
class ScenePass
{
public:
	// The scene framebuffer's formats (the other passes' targets have the same)
	bool Create(RHI::Format colorFormat, RHI::Format depthFormat);
	void Destroy();

	const RHI::FramebufferInfo& GetFramebufferInfo() const { return m_Target; }

	// A pass's targets: its color is cleared to clearColor (the previous frame left it sampled); its depth cleared, or the
	// prepass's kept (keepDepth: the main view)
	struct Target
	{
		RHI::Texture* Color = nullptr;
		RHI::Texture* Depth = nullptr;
		RHI::Color ClearColor = RHI::Color(0.0f, 0.0f, 0.0f, 1.0f);
		bool KeepDepth = false;
		const char* Name = "Scene";
	};
	// Begins the pass; the draws' state reset to the target's size
	void Begin(PassHelpers::DrawState& state, const Target& target);
	// Ends it for a copy of the scene or the decals (outside the pass: GetColor, GetDepth); Continue begins it again, what it holds kept
	void Pause(PassHelpers::DrawState& state);
	void Continue(PassHelpers::DrawState& state);
	// Ends it: the color readable for what samples it next (the particles, bloom and the composite; the water;
	// a view's composite). The depth stays in DepthWrite (the renderer makes the main view's read-only after it)
	void End(PassHelpers::DrawState& state);
	RHI::Texture* GetColor() const { return m_Pass.Color; }
	RHI::Texture* GetDepth() const { return m_Pass.Depth; }

	// The main view's (depth EQUAL against the prepass; in a frame that skips it, RenderSettings::SkipPrepass, against what the depth pipelines drew first)
	RHI::GraphicsPipeline* GetMeshPipeline(bool skinned) const { return (skinned ? m_SkinnedPipeline : m_StaticPipeline).Get(); }
	RHI::GraphicsPipeline* GetTerrainPipeline() const { return m_TerrainPipeline.Get(); }
	RHI::GraphicsPipeline* GetInstancedPipeline() const { return m_InstancedPipeline.Get(); }
	// Without a prepass, first in the pass: their depth alone. cutout: pixels are left out (the
	// foliage's copies too)
	RHI::GraphicsPipeline* GetDepthPipeline(bool skinned, bool cutout) const { return m_DepthPipelines[(skinned ? 1 : 0) + (cutout ? 3 : 0)].Get(); }
	RHI::GraphicsPipeline* GetInstancedDepthPipeline(bool cutout) const { return m_DepthPipelines[cutout ? 5 : 2].Get(); }
	// Where there is no prepass (the water's reflection, a render texture's view): depth tested and written. whole: the
	// terrain depth clamped, not cut by the near plane (CameraComponent::CutTerrain off)
	RHI::GraphicsPipeline* GetDepthTestedPipeline(bool skinned, bool cutout) const;
	RHI::GraphicsPipeline* GetDepthTestedTerrainPipeline(bool whole) const { return (whole ? m_WholeTerrainPipeline : m_TestedTerrainPipeline).Get(); }

	// Skybox.glsl's draw constants
	struct SkyboxConstants
	{
		float TextureLod = 0.0f;
		float Rotation = 0.0f;      // degrees around Y: the same rotation as the PBR environment lookups
		float SunGlow = 1.0f;       // the extracted sun's glow shown (1: the photo as it is, nothing drawn)
		float SunDiscRadius = 0.0f; // radians
		glm::vec4 SunDirection = glm::vec4(0.0f); // in the map's own space (xyz)
		glm::vec4 SunDisc = glm::vec4(0.0f);      // the disc's radiance (rgb)
	};
	// The skybox's set 0: camera, Skybox.glsl's Camera block (view-projection, its inverse); cube, the environment
	RHI::BindingSetHandle CreateSkyboxSet(RHI::Buffer* camera, RHI::Texture* cube) const;
	// The skybox: the environment cube wherever the meshes left the depth cleared. vertices, indices: the skybox's cube
	void DrawSkybox(PassHelpers::DrawState& state, RHI::BindingSet* set, RHI::Buffer* vertices, RHI::Buffer* indices, uint32_t indexCount,
		const SkyboxConstants& constants);
	// The editor's grid (Grid.glsl): the quad placed by transform, blended over the scene, not writing the depth. camera:
	// Grid.glsl's Camera block; scale, size: its Settings
	void DrawGrid(PassHelpers::DrawState& state, RHI::Buffer* camera, const glm::mat4& transform, float scale, float size);

private:
	void BeginRenderPass(PassHelpers::DrawState& state, bool clear);

	RHI::FramebufferInfo m_Target;
	Target m_Pass; // the pass begun, from Begin to End
	RHI::GraphicsPipelineHandle m_StaticPipeline, m_SkinnedPipeline, m_TerrainPipeline, m_InstancedPipeline;
	RHI::GraphicsPipelineHandle m_TestedStaticPipeline, m_TestedSkinnedPipeline, m_TestedStaticCutoutPipeline, m_TestedSkinnedCutoutPipeline;
	RHI::GraphicsPipelineHandle m_TestedTerrainPipeline, m_WholeTerrainPipeline;
	RHI::GraphicsPipelineHandle m_DepthPipelines[6]; // static, skinned, instanced, and the same cut out
	RHI::GraphicsPipelineHandle m_SkyboxPipeline, m_GridPipeline;
	RHI::VertexInputLayoutHandle m_PositionTexCoord; // the skybox's and the grid's vertices
	RHI::BindingLayoutHandle m_SkyboxLayout, m_GridLayout;
	RHI::BindingSetHandle m_GridSet; // made again when its camera buffer changed (a set keeps its resources)
	RHI::Buffer* m_GridSetCamera = nullptr;
};
