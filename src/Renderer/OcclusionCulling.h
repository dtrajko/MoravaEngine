#pragma once

#include "Core/Math/AABB.h"
#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>


/**
 * Occlusion culling of the main view: which meshes are hidden behind others, so they needn't be drawn. After the G-buffer
 * prepass the GPU finds, in each block of 16 x 16 pixels, the farthest depth and the depth edges (OcclusionDepth.glsl). The
 * CPU reads that when the frame is done, one or two frames later: a mesh whose whole box was behind the farthest depth of
 * every block it covers was hidden in that frame.
 *
 * That frame is old: what was hidden in it can be in view now. Prepare opens every place where that can be (an open block
 * hides nothing):
 *  - a camera that moved sees past the edges: the blocks beside an edge, as far as it can have been uncovered;
 *  - what moved, opened or is gone hides nothing any more: the blocks where it was;
 *  - a character moves all the time: the edges in its box, as far as it can have moved;
 *  - the first person's arms and gun: their blocks (they move with the camera);
 *  - what is so near that the camera can have moved up to it, and see through where the near plane cuts it.
 * What the old view didn't show at all isn't known, so it is drawn. A jump of the camera or a zoom in: nothing is known.
 * Meshes are drawn too often rather than too seldom.
 */
class OcclusionCulling
{
public:
	static constexpr uint32_t BlockSize = 16; // pixels along an axis, as in OcclusionDepth.glsl
	// With fewer meshes in the camera's view than this, drawing them takes less than finding the hidden ones
	static constexpr uint32_t LeastMeshes = 64;

	struct View
	{
		glm::mat4 ViewProjection = glm::mat4(1.0f); // as it is drawn with
		glm::mat4 Projection = glm::mat4(1.0f);
		glm::vec3 Position = glm::vec3(0.0f);
		double Seconds = 0.0; // when: any clock
	};
	// What the GPU finds in a block (as in OcclusionDepth.glsl)
	struct Block
	{
		float Farthest = 1.0f;    // depth
		float EdgeJump = 0.0f;    // the largest jump of the depth between neighboring pixels, a plane's slope aside. 0: no edge
		float EdgeNearest = 1.0f; // the nearest depth at such a jump
	};

	void Create();
	void Destroy();
	// Another scene, or turned off: nothing is known
	void Reset();

	// Every frame, in this order: BeginFrame (the slot's last frame is done), what is in the scene, Prepare, IsHidden
	void BeginFrame(uint32_t frameSlot);
	// A model drawn in this frame, by an ID that stays, with its box in the world: gone in a later frame, its place opens
	void AddModel(const void* id, const glm::vec3& boxMin, const glm::vec3& boxMax);
	// A mesh that isn't any more where it was in the last frame: its transform then
	void AddMoved(const glm::mat4& previousTransform, const AABB& box);
	// A character, with its box in the world
	void AddSkinned(const glm::vec3& boxMin, const glm::vec3& boxMax);
	void Prepare(const View& view);
	bool IsHidden(const glm::mat4& transform, const AABB& box) const;
	bool IsKnown() const { return m_Known; } // false: IsHidden is false for all

	// After the prepass, with the view it was drawn with
	void Record(RHI::CommandList* commandList, RHI::Texture* depth, const View& view, uint32_t frameSlot);

	// The CPU's part with made-up depths: a wall, a door, a camera that moves past an edge
	static void SelfTest();

private:
	struct Box
	{
		glm::mat4 Transform = glm::mat4(1.0f);
		AABB Bounds;
	};
	// A box on the old view's screen: the blocks around it, its nearest and farthest depth
	struct Rectangle
	{
		int Left = 0, Right = -1, Top = 0, Bottom = -1;
		float Nearest = 1.0f, Farthest = 0.0f;
		bool Outside = false;      // all of it is outside the view: no blocks
		bool BehindCamera = false; // some of it is: it can be anywhere on the screen
		bool BeyondLeft = false, BeyondRight = false, BeyondTop = false, BeyondBottom = false; // it goes on outside it
	};
	Rectangle Project(const glm::mat4& transform, const AABB& box) const;
	void SetFrame(uint32_t width, uint32_t height, const View& view, uint64_t frame); // m_Blocks'
	void Open(const Box& moved);
	void OpenEdges(const View& view, float cameraMovement);

	RHI::BindingLayoutHandle m_Layout;
	RHI::ComputePipelineHandle m_Pipeline;
	RHI::BindingSetHandle m_Set;
	RHI::TextureHandle m_SetDepth; // what m_Set was made for
	RHI::BufferHandle m_BlockBuffer;
	struct Readback
	{
		RHI::BufferHandle Buffer;
		View DrawnView;
		uint32_t Width = 0, Height = 0;
		uint64_t Frame = 0;
		bool Pending = false;
	};
	std::array<Readback, RHI::MaxFramesInFlight> m_Readbacks;

	// The old frame
	std::vector<Block> m_Blocks;
	View m_View;
	uint64_t m_BlocksFrame = 0;
	uint32_t m_Width = 0, m_Height = 0; // pixels
	int m_Columns = 0, m_Rows = 0;      // blocks

	// This frame
	uint64_t m_Frame = 0;
	bool m_Known = false;
	std::vector<float> m_Depths;            // the blocks' farthest depths, 1: open
	std::vector<float> m_CharacterMovement; // by block: how far a character in it can have moved (meters)
	std::vector<int> m_OpenCounts;          // (OpenEdges', reused from frame to frame)
	// The new view goes on beyond this side of the old one: what lies across it can be in view there
	bool m_PastLeft = false, m_PastRight = false, m_PastTop = false, m_PastBottom = false;
	// What moved, by the frame it was seen to have moved in: a frame's depth needs those of all the frames after it
	std::array<std::vector<Box>, RHI::MaxFramesInFlight + 1> m_Moved;
	std::vector<std::pair<glm::vec3, glm::vec3>> m_Skinned;
	struct Placed
	{
		const void* Id = nullptr;
		glm::vec3 Min = glm::vec3(0.0f), Max = glm::vec3(0.0f);
	};
	std::vector<Placed> m_Models, m_LastModels; // this frame's and the last one's
};
