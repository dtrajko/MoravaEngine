#pragma once

#include "PassHelpers.h"

#include "Core/Ref.h"

#include <glm/glm.hpp>

#include <array>


class Model;

/**
 * The editor overlays' passes through the RHI (docs/rendering/RHI_Plan.html, R3.4): the overlay (wireframes, normal, tangent
 * and bitangent lines, bounding boxes, the probes' and the culling's boxes) and the selection mask (the selection's
 * silhouette: the composite turns it into the outline). Each pass draws into a Framebuffer's color and depth (both
 * framebuffers have the same formats: the pipelines serve both), cleared, and leaves its color sampled (ShaderResource).
 * What is drawn and where is the renderer's (RecordEditorOverlayPasses); this owns the pipelines, the unit cube's edges and
 * the water's square.
 *
 * The draw state the Pipeline class had is kept: no culling, the color blended by its alpha (a color of alpha 0 writes only
 * the depth), the depth tested less or equal. Lines as wide as the GPU draws them (SetLineWidth).
 */
class OverlayPass
{
public:
	// How a mesh is drawn
	enum class Kind
	{
		Depth,      // tested and written (what hides the lines, or the selection)
		Wireframe,  // its edges, tested, not written
		Silhouette, // not tested: all of it, also where something is in front
		Visible,    // tested, not written: the part not hidden
		Count
	};

	// The unit square's vertex count of the water's (two triangles) and the cube's edges (12 lines)
	static constexpr uint32_t BoxVertexCount = 24;

	void Destroy();

	// A pass into the framebuffer's color and depth, both cleared. False: nothing can be drawn (no pipelines; the pass isn't
	// begun, End does nothing)
	bool Begin(RHI::CommandList* commandList, RHI::Texture* color, RHI::Texture* depth, const char* name);
	void End();

	void SetLineWidth(float width) { m_LineWidth = width; }

	// Something was drawn since ResetDrawn (false: both images are empty)
	bool HasDrawn() const { return m_Drawn; }
	void ResetDrawn() { m_Drawn = false; }

	// A loaded model (all meshes, or only mesh onlyMesh), in one color (draw constants: mvp, then the color at byte 64)
	void DrawModel(Ref<::Model> model, const glm::mat4& world, int onlyMesh, Kind kind, const glm::vec4& color,
		const glm::mat4& viewProjection);
	// A loaded model's normal, tangent or bitangent lines (vectorIndex 0, 1, 2): one line per vertex of every mesh (or only of
	// mesh onlyMesh), lineLength long in world units
	void DrawVectors(Ref<::Model> model, const glm::mat4& world, int onlyMesh, uint32_t vectorIndex, float lineLength,
		int colorMode, const glm::mat4& viewProjection);
	// The edges of the unit cube (0 to 1) moved by mvp, not depth tested
	void DrawBox(const glm::mat4& mvp, const glm::vec4& color);
	// The water's unit square (WaterSettings::GetTransform) moved by mvp, as kind draws it
	void DrawWaterSquare(const glm::mat4& mvp, Kind kind, const glm::vec4& color);

private:
	bool CreatePipelines(const RHI::FramebufferInfo& target);
	bool CreateBuffers();
	void SetColorConstants(const glm::mat4& mvp, const glm::vec4& color);

	RHI::FramebufferInfo m_Target;
	// By kind, static and skinned (the vertex input and the bones' set differ)
	std::array<std::array<RHI::GraphicsPipelineHandle, 2>, (size_t)Kind::Count> m_Pipelines;
	std::array<RHI::GraphicsPipelineHandle, 2> m_VectorsPipelines;
	RHI::GraphicsPipelineHandle m_BoxPipeline;
	bool m_Created = false, m_Failed = false;
	bool m_EdgeLines = false; // no wireframe fill (WebGPU): Kind::Wireframe draws the meshes' edges as lines

	RHI::BufferHandle m_BoxVertices, m_WaterVertices;

	// The pass being drawn
	RHI::CommandList* m_CommandList = nullptr;
	RHI::Texture* m_Color = nullptr;
	PassHelpers::DrawState m_State;
	float m_LineWidth = 1.0f;
	bool m_Drawn = false;
};
