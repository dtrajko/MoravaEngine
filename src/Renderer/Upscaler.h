#pragma once

#include "PassHelpers.h"

#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>


/**
 * The render scale's second half (docs/rendering/RHI_Plan.html, G2.1): the scene is drawn smaller than the view, and here its
 * finished picture (after the composite and the antialiasing, before the UI) is made as large as the view, sharp along its
 * edges (UpscaleSpatial.glsl), then sharpened (UpscaleSharpen.glsl). Then the editor's overlay and the selection's outline,
 * which are drawn at the view's size, go over it (ViewportOverlay.glsl).
 *
 * TAA doesn't use the first two: its resolve builds the large picture itself, from many frames (Antialiasing).
 *
 * Simple (a phone's quality levels, RenderSettings::SimpleUpscaling): one cheap pass in place of the two (UpscaleSimple.glsl). The
 * two cost the view's pixels whatever the render scale: 22 of 33 ms on a phone of 2400 x 1080, 1 ms on a graphics card.
 */
class Upscaler
{
public:
	static constexpr float MinScale = 0.5f; // of the view's width and height: a quarter of its pixels

	// Its shaders' passes (PassHelpers::Init first: the quad)
	void Create();
	void Destroy();

	// The images for a picture of size, drawn up to viewSize (made or remade). spatial: false releases them (TAA, 100 %)
	void Prepare(bool spatial, bool simple, const glm::uvec2& size, const glm::uvec2& viewSize);
	void Release();

	// The small picture: what the composite or the antialiasing's last pass draws into (RGBA8; between the passes in
	// ShaderResource). Null: not prepared
	RHI::Texture* GetInput() const { return m_Input.Get(); }

	// Outside a render pass, after the input was drawn: the enlargement (simple: none yet), and the states for RecordFinish
	void RecordUpscale(RHI::CommandList* commandList);
	// Inside a render pass of the target, as large as the view: the sharpening (simple: all of it)
	void RecordFinish(RHI::CommandList* commandList, const PassHelpers::PictureTarget& target);
	// One pass does it all, and can draw into the window's back buffer
	bool IsSimple() const { return m_SimpleSet != nullptr; }

	// The overlay and the outline (width 0: none) over the finished picture: PrepareOverlay outside a render pass (the
	// images' states), RecordOverlay inside the picture's
	void PrepareOverlay(RHI::CommandList* commandList, RHI::Texture* overlay, RHI::Texture* selectionMask);
	void RecordOverlay(RHI::CommandList* commandList, RHI::Format format, const glm::uvec2& viewSize, const glm::vec4& outlineColor,
		float outlineWidth);

private:
	RHIPass m_UpscalePass, m_SharpenPass, m_SimplePass, m_OverlayPass;
	RHI::TextureHandle m_Input;    // the small picture
	RHI::TextureHandle m_Enlarged; // as large as the view, before the sharpening (simple: none)
	RHI::BindingSetHandle m_UpscaleSet, m_SharpenSet, m_SimpleSet, m_OverlaySet;
	glm::uvec2 m_ViewSize = glm::uvec2(0);
	RHI::Texture* m_Overlay = nullptr; // what m_OverlaySet was made with
	RHI::Texture* m_SelectionMask = nullptr;
};
