#pragma once

#include "Scene/Components.h"

#include <glm/glm.hpp>

#include <cstdint>


namespace RHI { class BindingSet; class CommandList; class Texture; struct FramebufferInfo; }

class Scene;
class GBuffer;

/**
 * The decals of the scene in the renderer (Shooter E6; World/Effects.h): the scene's Decal components (in Edit too) and the
 * decals a running game spawned (SceneEffects::Decals: bullet holes). Each frame (Update) all of them go into a buffer of the
 * frame in flight, grouped by texture; Record draws each group as one instanced draw of boxes.
 *
 * Drawn over the opaque meshes and the trails, before the water and the glass (which look at them), in an RHI render pass of
 * their own (docs/rendering/RHI_Plan.html, R3.4) that the scene pass pauses for: the scene's color, its depth read-only. A
 * decal's box is drawn by its back faces without a depth test; each pixel reads the scene's depth back to the world and,
 * inside the box, draws the decal into the color (Decals.glsl), by its blend (DecalSettings::BlendMode): first the painted
 * ones (lit in the shader by the scene's lights, blended by their alpha), then the darkening ones (multiplied).
 *
 * Not yet in: the water's reflection, render textures and the probes' capture (the main view only); motion vectors (TAA sees
 * the surface's, right for decals that stay where they were put); reflections on painted ones (they are matte); an order
 * among overlapping painted ones (by their textures' names, then as placed or spawned).
 *
 * Owns: the per-frame instance buffers, the two blends' pipelines, the binding sets.
 */
namespace Decals
{
	void Shutdown();

	// Each frame, before the scene pass: the pipelines for the scene's target, made when there are none for it yet. Not first by
	// Record: the first bullet hole of a game would then wait for them (half a second on a phone that hasn't them in its cache)
	void Prepare(const RHI::FramebufferInfo& target);

	// Each frame, before the frame's commands are recorded: the decals into the frame slot's buffer
	void Update(Scene& scene, uint32_t frameSlot);

	// Outside the scene's render pass, its depth in DepthRead | ShaderResource (tested read-only, sampled): the decals into
	// the scene's color (left in ShaderResource). frameSet: set 0 (per frame); viewProjection: the main view's as drawn.
	// hasNormals: the G-buffer holds this frame's normals; otherwise (no prepass: RenderSettings::SkipPrepass) from the depth
	void Record(RHI::CommandList* commandList, RHI::BindingSet* frameSet, RHI::Texture* color, const GBuffer& gbuffer,
		const glm::mat4& viewProjection, uint32_t frameSlot, bool hasNormals);

	bool HasDecals();

	struct Stats
	{
		uint32_t Placed = 0;  // the scene's Decal components
		uint32_t Spawned = 0; // the game's pool
		uint32_t Drawn = 0;   // this frame
	};
	const Stats& GetStats();
}
