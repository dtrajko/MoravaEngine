#pragma once

#include "Bindings.h"

#include "Core/Ref.h"
#include "Renderer/Resources/Texture.h"

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>


/**
 * Which element of the array of all textures each texture has (EditorAppScene, Phase G of
 * docs/rendering/SSAO_GI_RayTracing_Guide.html). A mesh shader gets its material's maps through the material's descriptor
 * set; a ray can hit any material, so its shader has one big array, "texture2D u_Textures[]" in a set of its own
 * (Include/RayTracing.glslh, set 2: an RHI bindless table), and the material buffer's entries say which element each map is.
 *
 * The table only keeps the numbers. A texture gets an element when the material buffer first asks for it (GetSlot) and
 * keeps it while any material uses it: the material buffer brackets its pass over the materials with BeginUse / EndUse,
 * and an element nobody asked for in between is free again: for another texture only after the frames in flight that may
 * read it (ReuseAfter), as a bindless table's elements must not change while the GPU reads them. New elements wait in the
 * writes (TakeWrites) for the owner of the bindless table to write them (RayTracing).
 *
 * Owns: a reference to every texture in the table (the bindless table keeps none).
 */
class TextureTable
{
public:
	static constexpr uint32_t Capacity = Bindings::TextureTableCapacity;
	static constexpr uint32_t ReuseAfter = 4; // passes over the materials (a frame each): more than there are frames in flight
	static constexpr uint32_t NoSlot = 0xFFFFFFFF;

	struct Write
	{
		uint32_t Slot = 0;
		RHI::TextureHandle Texture;
	};

	void BeginUse();
	// The texture's element, a new one when it has none. NoSlot: the table is full (the caller's value takes over).
	uint32_t GetSlot(const Ref<Texture2D>& texture);
	void EndUse();

	// The elements given out since the last call, with what to write into them
	std::vector<Write> TakeWrites();

	uint32_t GetCount() const { return (uint32_t)m_Index.size(); } // textures in the table
	void Clear();
	// Every element written again: its texture has a new image (Renderer::SetReducedTextures; the GPU is idle)
	void WriteAgain();

private:
	struct Slot
	{
		Ref<Texture2D> Texture;
		bool Used = false;
	};
	std::vector<Slot> m_Slots;
	std::vector<uint32_t> m_FreeSlots;
	std::vector<std::pair<uint32_t, uint32_t>> m_RetiredSlots; // given up: the element, the passes until it is free
	std::unordered_map<const Texture2D*, uint32_t> m_Index;
	std::vector<Write> m_Writes;
};
