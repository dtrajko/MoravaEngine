#pragma once

#include "EnvMapVulkanMaterialLibrary.h"
#include "EnvMapVulkanTextureTable.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include <vulkan/vulkan.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>


/**
 * The materials of the Material Library in one GPU buffer (SceneEnvMapVulkan), one entry per material in the library's
 * order (Phase B of docs/rendering/SSAO_GI_RayTracing_Guide.html). A draw knows its material through the material's
 * descriptor set (set 1: the maps) and push constants (the values); a shader that lights a point it didn't draw, such as
 * what a probe sees or what a ray hits, has neither. It reads the material here, by index.
 *
 * An entry holds plain values only. Where a material uses a map, the entry has the map's average color: enough for light
 * that bounces, which is blurred over the whole scene (see ShadeSurfaceDiffuse in Include/ShadeSurface.glslh). For a ray
 * hit, which can show a surface sharply, the entry also has the maps themselves: each one's element in the array of all
 * textures (EnvMapVulkanTextureTable, given to Update; without one the fields say "no map"), and what reading them takes
 * (the tiling, the emissive intensity, how the metalness and roughness are packed).
 *
 * Update gives every material its index (the "MaterialIndex" value, pushed with the material's other values) and uploads
 * the entries when any of them changed. Shaders: u_Materials in Include/FrameSet.glslh (set 0, binding 17).
 *
 * Owns: the buffer (a storage buffer, host visible) and the cache of the maps' average colors.
 */
class EnvMapVulkanMaterialBuffer
{
public:
	// std430, 96 bytes: must match GPUMaterial in Include/GPUMaterial.glslh
	struct GPUMaterial
	{
		glm::vec4 AlbedoColor = glm::vec4(0.0f); // rgb: the albedo color, or the average color of the albedo map when it is used
		glm::vec4 Emissive = glm::vec4(0.0f);    // rgb: the average color of the emissive map * the emissive intensity
		float Metalness = 0.0f;
		float Roughness = 0.0f;
		uint32_t Flags = 0;
		uint32_t AlbedoMapIndex = NoMap;
		uint32_t NormalMapIndex = NoMap;
		uint32_t RoughnessMapIndex = NoMap;
		uint32_t MetalnessMapIndex = NoMap;
		uint32_t EmissiveMapIndex = NoMap;
		float Tiling = 1.0f;             // the texture coordinate scale the maps are read with
		float EmissiveIntensity = 0.0f;  // multiplies the emissive map
		float IOR = 1.5f;                // glass: its index of refraction
		float Cutoff = 0.0f;             // cutout: the albedo map's alpha below which there is no surface
		float Thickness = 0.0f;          // glass: meters the light travels inside it (a tinted shadow)
		float GlassShadow = 0.0f;        // glass: its Cast Shadows (a change of it changes the entry: the probes see it)
		float Padding1 = 0.0f;
		float Padding2 = 0.0f;
	};
	static constexpr uint32_t NoMap = EnvMapVulkanTextureTable::NoSlot;
	static constexpr uint32_t FlagGlass = 1u << 0;
	static constexpr uint32_t FlagMetalRoughPacked = 1u << 1; // glTF: roughness in G, metalness in B of their map
	static constexpr uint32_t FlagGlassSolid = 1u << 2;       // glass: a solid body; otherwise thin (a pane, a shell)
	static constexpr uint32_t FlagCutout = 1u << 3;           // opaque with holes: see Cutoff
	static constexpr uint32_t FlagDisplay = 1u << 4;          // a screen: its emissive map's colors as they are, not lit
	static constexpr uint32_t FlagFlipHorizontally = 1u << 5; // every map read mirrored left-right (u -> 1 - u)

	void Create();
	void Destroy();

	// Call once per frame, after the materials were edited and before anything is recorded. Returns true when the buffer
	// was replaced by a bigger one (it waited for the GPU): descriptor sets that point to it must be written again.
	// textures: the array of all textures the entries' map fields index (ray tracing); the maps in use get their
	// elements there, the ones no material uses any more lose them.
	bool Update(EnvMapVulkanTextureTable* textures = nullptr);

	VkDescriptorBufferInfo GetDescriptorInfo() const { return RHI::Vulkan::GetDescriptorInfo(m_Buffer.Get()); }
	RHI::Buffer* GetBuffer() const { return m_Buffer.Get(); } // a new one when it grew (Update returned true)
	// What was uploaded last, by material index (for the editor)
	const std::vector<GPUMaterial>& GetEntries() const { return m_Entries; }

private:
	void CreateBuffer(uint32_t capacity);
	void DestroyBuffer();
	GPUMaterial Pack(const H2M::RefH2M<EnvMapVulkanMaterial>& material, EnvMapVulkanTextureTable* textures);
	// The average of the map's pixels (color maps: of their linear colors), computed once per image file
	glm::vec4 GetAverageColor(const H2M::RefH2M<H2M::Texture2D_H2M>& texture, bool srgb);

	RHI::BufferHandle m_Buffer; // memory the CPU writes
	uint32_t m_Capacity = 0; // entries
	std::vector<GPUMaterial> m_Entries;
	// What each material's entry was packed from (by material index): an unchanged material keeps its entry. Packing reads
	// some twenty values by name; for the 250 materials of the shooter's base that was a millisecond of every frame
	struct Packed
	{
		const EnvMapVulkanMaterial* Material = nullptr;
		std::vector<uint8_t> Values; // the uniform storage
		std::array<const H2M::Texture2D_H2M*, EnvMapVulkanMaterial::MapCount> Maps{};
		uint32_t Surface = 0;
		std::array<float, EnvMapVulkanMaterial::GlassValueCount> Glass{};
		float Cutoff = 0.0f;
		bool Flip = false;
		const EnvMapVulkanTextureTable* Textures = nullptr; // the map indices' (none: without ray tracing)
		GPUMaterial Entry;
	};
	std::vector<Packed> m_Packed;
	std::unordered_map<std::string, glm::vec4> m_AverageColors;
};
