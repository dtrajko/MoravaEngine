#pragma once

#include "H2M/Core/RefH2M.h"

#include "EnvMapVulkanRHIPass.h"

#include "RHI/RHIDevice.h"

#include <cstdint>
#include <unordered_map>


namespace H2M
{
	class Texture2D_H2M;
}

struct UIDrawList;

/**
 * The game UI's GPU side (docs/engine/Game_Engine_Runtime_Guide.html, 7.2): draws a UIDrawList (UI/UILayout) into the
 * viewport composite, inside its render pass after the composite's quad: after tonemapping, so the UI's colors are the
 * colors given, and blended without changing the composite's alpha (the Viewport panel shows it with its alpha).
 *
 * Through the RHI (docs/rendering/RHI_Plan.html, R2.3b). The quads are written every frame into vertex and index buffers
 * the CPU writes, which grow as needed (the old ones are freed after the frames that read them). A texture gets a binding
 * set the first time it is drawn, let go after it hasn't been drawn for a few frames; a quad without a texture reads a
 * white texel.
 */
class EnvMapVulkanUI
{
public:
	void Create();
	void Destroy();
	bool IsValid() const { return m_Pass.IsValid(); }

	// Before the render pass Record draws in: the list's quads written, its textures' binding sets made and their states set
	void Prepare(RHI::CommandList* commandList, const UIDrawList& list);
	// Inside a render pass of a target of this format: draws the list's quads (Prepare's) for a view of width x height
	// pixels. exposure, huePreservation: the scene's, for images of HDR textures (an HDR render texture)
	void Record(RHI::CommandList* commandList, const UIDrawList& list, RHI::Format format, uint32_t width, uint32_t height,
		float exposure = 1.0f, float huePreservation = 0.5f);

	uint32_t GetBindingSetCount() const { return (uint32_t)m_TextureSets.size(); }

private:
	struct TextureSet
	{
		H2M::RefH2M<H2M::Texture2D_H2M> Texture; // kept alive while its set may be read
		RHI::BindingSetHandle Set;
		uint64_t LastFrame = 0;
	};

	void Reserve(RHI::BufferHandle& buffer, uint64_t size, bool indices);
	RHI::BindingSet* GetTextureSet(const H2M::RefH2M<H2M::Texture2D_H2M>& texture);

	EnvMapVulkanRHIPass m_Pass;
	H2M::RefH2M<H2M::Texture2D_H2M> m_White;
	RHI::BufferHandle m_Vertices; // memory the CPU writes (RHI buffers: freed after the frames that read them)
	RHI::BufferHandle m_Indices;
	bool m_Written = false;       // this frame's list is in them (Prepare)
	std::unordered_map<const H2M::Texture2D_H2M*, TextureSet> m_TextureSets;
	uint64_t m_Frame = 0;
};
