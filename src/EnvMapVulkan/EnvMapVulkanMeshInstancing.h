#pragma once

#include "EnvMapVulkanFoliage.h"

#include <vulkan/vulkan.h>

namespace RHI { class Buffer; }

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>


class EnvMapVulkanMaterial;
namespace H2M
{
	class ModelH2M;
}

/**
 * The main view's repeated static meshes drawn instanced (the Outpost's doors, lift parts, benches, guns on racks): each
 * frame, after the frustum culling, the copies of the same mesh of the same model file with the same material are one draw in
 * the G-buffer prepass and one in the scene pass, instead of one each. The transforms go into an instance buffer of the
 * frame, read by the foliage's instanced shaders (Include/MeshInstance.glslh: an affine transform's bottom row (0, 0, 0, 1)
 * reads as a copy drawn whole, untinted, not an impostor's card).
 *
 * Only copies that didn't move since the last frame: the instanced prepass takes a copy's previous transform to be its
 * transform (no motion of its own), so a door or a lift moving is drawn alone, with its motion, as before. Never skinned
 * meshes, terrains, glass, view models; a mesh with one copy in view stays an ordinary draw.
 *
 * Not in: the shadow maps (they draw few meshes), the water's reflection, render textures, the probes.
 *
 * Owns: the instance buffer of the main view's copies (host visible, written when the frame's slot is free).
 */
namespace EnvMapVulkanMeshInstancing
{
	// A static mesh in the main view this frame: Draw is its index among the submitted models' meshes (s_PreviousDrawTransforms).
	// Geometry: its model's vertex buffer (each entity has a model of its own, ModelH2M::LoadShared, on the file's buffers)
	struct Copy
	{
		const void* Geometry = nullptr;
		const H2M::ModelH2M* Model = nullptr;
		uint32_t Mesh = 0;
		EnvMapVulkanMaterial* Material = nullptr;
		uint32_t Draw = 0;
		glm::mat4 Transform = glm::mat4(1.0f);
		uint32_t Lod = 0; // its model's level of detail: Mesh is among that level's meshes (ModelH2M::GetDrawMeshes)
	};

	struct Stats
	{
		uint32_t Copies = 0; // drawn instanced
		uint32_t Draws = 0;  // their instanced draws (each pass)
	};

	// Groups the copies (sorted here) by geometry, level, mesh and material; a group of 2 or more is an instanced draw. instanced: the
	// Draw indices of the copies drawn instanced (the ordinary passes skip them). tint: the debug view Show Instanced
	void Build(std::vector<Copy>& copies, bool tint, std::vector<uint32_t>& instanced);
	// Nothing instanced this frame (the option off)
	void Clear();

	// The draws (EnvMapVulkanFoliage's kind: a mesh and material for a range of the instance buffer) and the buffer
	const std::vector<EnvMapVulkanFoliage::Draw>& GetDraws();
	RHI::Buffer* GetInstanceBuffer(); // null: no draws
	const Stats& GetStats();

	void Shutdown();
}
