#pragma once

#include "EnvMapVulkanComponents.h"

#include <glm/glm.hpp>

#include <cstdint>


namespace RHI { class BindingSet; class CommandList; class Texture; }

class EnvMapVulkanScene;
class EnvMapVulkanGBuffer;

/**
 * The decals of the scene in the renderer (Shooter E6; World/Effects.h): the scene's Decal components (in Edit too) and the
 * decals a running game spawned (SceneEffects::Decals: bullet holes). Each frame (Update) all of them go into a buffer of the
 * frame in flight, grouped by texture; Record draws each group as one instanced draw of boxes.
 *
 * Drawn after the scene's render pass (the opaque meshes, the water, the glass) and before the particles, in an RHI render
 * pass of their own (docs/rendering/RHI_Plan.html, R3.4): the scene's color, its depth read-only. A decal's box is drawn by its back faces without a depth test; each
 * pixel reads the scene's depth back to the world and, inside the box, multiplies the decal into the color (Decals.glsl).
 *
 * Not yet in: the water's reflection, render textures and the probes' capture (the main view only); motion vectors (TAA sees
 * the surface's, right for decals that stay where they were put); decals that brighten (paint on a dark wall): they darken.
 *
 * Owns: the per-frame instance buffers, the pipeline, the binding sets.
 */
namespace EnvMapVulkanDecals
{
	void Shutdown();

	// Each frame, before the frame's commands are recorded: the decals into the frame slot's buffer
	void Update(EnvMapVulkanScene& scene, uint32_t frameSlot);

	// After the scene's render pass ended and its depth went to DepthRead | ShaderResource (tested read-only, sampled): the
	// decals multiplied into the scene's color (left in ShaderResource). frameSet: set 0 (per frame); viewProjection: the main
	// view's as drawn
	void Record(RHI::CommandList* commandList, RHI::BindingSet* frameSet, RHI::Texture* color, const EnvMapVulkanGBuffer& gbuffer,
		const glm::mat4& viewProjection, uint32_t frameSlot);

	bool HasDecals();

	struct Stats
	{
		uint32_t Placed = 0;  // the scene's Decal components
		uint32_t Spawned = 0; // the game's pool
		uint32_t Drawn = 0;   // this frame
	};
	const Stats& GetStats();
}
