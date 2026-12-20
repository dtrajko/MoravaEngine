#pragma once

#include "EnvMapVulkanRHIPass.h"

#include <glm/glm.hpp>


/**
 * The main view's scene pass through the RHI (docs/rendering/RHI_Plan.html, R3.3b): into the scene framebuffer's HDR color
 * and the depth the G-buffer prepass wrote. Begun once with its color cleared, and again (Continue) after each copy of the
 * scene: the water and the glass read a copy of what is drawn so far (a shader can't read the image it draws into).
 *
 * Owns the pipelines of the pass's own draws: the opaque meshes (the PBR shaders, depth EQUAL against the prepass and not
 * written, so the fragment shader runs once per pixel: static, skinned, terrain, instanced), the skybox and the editor's
 * grid. The water, the glass, the trails and the probe balls own theirs, made for GetFramebufferInfo().
 */
class EnvMapVulkanScenePass
{
public:
	// The scene framebuffer's formats
	bool Create(RHI::Format colorFormat, RHI::Format depthFormat);
	void Destroy();

	const RHI::FramebufferInfo& GetFramebufferInfo() const { return m_Target; }

	// Begins the pass into color (cleared) and depth (the prepass's, kept); the draws' state reset to the target's size
	void Begin(EnvMapVulkanRHI::DrawState& state, RHI::Texture* color, RHI::Texture* depth);
	// Ends it for a copy of the scene (outside the pass); Continue begins it again, what the target holds kept
	void Pause(EnvMapVulkanRHI::DrawState& state);
	void Continue(EnvMapVulkanRHI::DrawState& state);
	// Ends it for the frame: the color readable for what samples the scene next (the decals, the particles, bloom, the
	// composite); the depth stays in DepthWrite (EnvMapVulkanGBuffer::MakeDepthReadable takes it from there)
	void End(EnvMapVulkanRHI::DrawState& state);

	RHI::GraphicsPipeline* GetMeshPipeline(bool skinned) const { return (skinned ? m_SkinnedPipeline : m_StaticPipeline).Get(); }
	RHI::GraphicsPipeline* GetTerrainPipeline() const { return m_TerrainPipeline.Get(); }
	RHI::GraphicsPipeline* GetInstancedPipeline() const { return m_InstancedPipeline.Get(); }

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
	// The skybox: the environment cube wherever the meshes left the depth cleared. camera: Skybox.glsl's Camera block
	// (view-projection, its inverse); vertices, indices: the skybox's cube
	void DrawSkybox(EnvMapVulkanRHI::DrawState& state, RHI::Buffer* camera, RHI::Texture* cube, RHI::Buffer* vertices, RHI::Buffer* indices,
		uint32_t indexCount, const SkyboxConstants& constants);
	// The editor's grid (Grid.glsl): the quad placed by transform, blended over the scene, not writing the depth. camera:
	// Grid.glsl's Camera block; scale, size: its Settings
	void DrawGrid(EnvMapVulkanRHI::DrawState& state, RHI::Buffer* camera, const glm::mat4& transform, float scale, float size);

private:
	void BeginRenderPass(EnvMapVulkanRHI::DrawState& state, bool clear);

	RHI::FramebufferInfo m_Target;
	RHI::Texture* m_Color = nullptr; // this frame's, from Begin to End
	RHI::Texture* m_Depth = nullptr;
	RHI::GraphicsPipelineHandle m_StaticPipeline, m_SkinnedPipeline, m_TerrainPipeline, m_InstancedPipeline;
	RHI::GraphicsPipelineHandle m_SkyboxPipeline, m_GridPipeline;
	RHI::VertexInputLayoutHandle m_PositionTexCoord; // the skybox's and the grid's vertices
	RHI::BindingLayoutHandle m_SkyboxLayout, m_GridLayout;
	RHI::BindingSetHandle m_SkyboxSet, m_GridSet; // made again when what they hold changed (a set keeps its resources)
	RHI::Buffer* m_SkyboxSetCamera = nullptr;
	RHI::Texture* m_SkyboxSetCube = nullptr;
	RHI::Buffer* m_GridSetCamera = nullptr;
};
