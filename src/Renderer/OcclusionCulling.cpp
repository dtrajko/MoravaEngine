#include "OcclusionCulling.h"

#include "PassHelpers.h"

#include "Core/Log.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>


// A camera that moved farther than this since the old frame (meters) jumped: nothing is known
static constexpr float FarthestMovement = 1.0f;
// Zoomed in by more than this, a gap too narrow for the old picture's pixels can be seen: nothing is known
static constexpr float LargestZoom = 1.05f;
// The GPU leaves out the edges past which a camera movement this long (meters) uncovers less than a pixel
static constexpr float EdgeMovement = 0.5f;
// An edge matters when more than this can be seen past it (pixels)
static constexpr float LeastUncovered = 0.5f;
// A surface within so many times the near plane's distance can be cut by it after a turn of the camera
static constexpr float NearPlaneMargin = 2.0f;
// How fast a part of a character can move (meters per second): a kick, a fall
static constexpr float CharacterSpeed = 10.0f;
// The old view's edge counts as the new one's while it is within about a pixel
static constexpr float SideDistance = 0.002f;  // meters
static constexpr float SideDirection = 0.001f; // the sine of an angle

// A perspective camera's depth is even in one over the distance: depth = DepthOffset + DepthScale / distance
static float DepthScale(const glm::mat4& projection) { return std::abs(projection[3][2]); }
static float InverseDistance(const glm::mat4& projection, float depth) { return (depth + projection[2][2]) / projection[3][2]; }
static float DepthAt(const glm::mat4& projection, float distance) { return projection[3][2] / std::max(distance, 1.0e-4f) - projection[2][2]; }
static bool IsPerspective(const glm::mat4& projection) { return projection[3][3] == 0.0f && projection[3][2] != 0.0f; }
// How many pixels something at the distance of a meter moves on the screen when it moves by one
static float FocalLength(const glm::mat4& projection, uint32_t width, uint32_t height)
{
	return 0.5f * std::max(std::abs(projection[0][0]) * (float)width, std::abs(projection[1][1]) * (float)height);
}

void OcclusionCulling::Create()
{
	RHI::BindingLayoutDesc layout;
	layout.Visibility = RHI::ShaderType::Compute;
	layout.Bindings = {
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::StorageBuffer, 1),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, sizeof(float)),
	};
	m_Layout = RHI::GetDevice()->CreateBindingLayout(layout);
	m_Pipeline = PassHelpers::CreateComputePipeline("OcclusionDepth", { m_Layout });
}

void OcclusionCulling::Destroy()
{
	*this = OcclusionCulling();
}

void OcclusionCulling::Reset()
{
	for (Readback& slot : m_Readbacks)
	{
		slot.Pending = false;
	}
	for (std::vector<Box>& moved : m_Moved)
	{
		moved.clear();
	}
	m_Models.clear();
	m_LastModels.clear();
	m_Skinned.clear();
	m_Blocks.clear();
	m_Known = false;
}

void OcclusionCulling::BeginFrame(uint32_t frameSlot)
{
	m_Frame++;
	m_Moved[m_Frame % m_Moved.size()].clear();
	m_Skinned.clear();
	m_LastModels.swap(m_Models);
	m_Models.clear();
	m_Blocks.clear();
	m_Known = false;

	Readback& readback = m_Readbacks[frameSlot];
	if (!readback.Pending)
	{
		return; // (the slot's last frame didn't record it)
	}
	readback.Pending = false;
	if (const void* mapped = RHI::GetDevice()->MapBuffer(readback.Buffer.Get(), RHI::CpuAccess::Read))
	{
		const size_t columns = (readback.Width + BlockSize - 1) / BlockSize, rows = (readback.Height + BlockSize - 1) / BlockSize;
		m_Blocks.resize(columns * rows);
		std::memcpy(m_Blocks.data(), mapped, m_Blocks.size() * sizeof(Block));
		RHI::GetDevice()->UnmapBuffer(readback.Buffer.Get());
		SetFrame(readback.Width, readback.Height, readback.DrawnView, readback.Frame);
	}
}

void OcclusionCulling::SetFrame(uint32_t width, uint32_t height, const View& view, uint64_t frame)
{
	m_Width = width;
	m_Height = height;
	m_Columns = (int)((width + BlockSize - 1) / BlockSize);
	m_Rows = (int)((height + BlockSize - 1) / BlockSize);
	m_View = view;
	m_BlocksFrame = frame;
}

void OcclusionCulling::AddModel(const void* id, const glm::vec3& boxMin, const glm::vec3& boxMax)
{
	m_Models.push_back({ id, boxMin, boxMax });
}

void OcclusionCulling::AddMoved(const glm::mat4& previousTransform, const AABB& box)
{
	m_Moved[m_Frame % m_Moved.size()].push_back({ previousTransform, box });
}

void OcclusionCulling::AddSkinned(const glm::vec3& boxMin, const glm::vec3& boxMax)
{
	m_Skinned.push_back({ boxMin, boxMax });
}

void OcclusionCulling::Prepare(const View& view)
{
	// The models that are gone: usually none, and then the two lists are the same, in the same order
	const bool same = m_Models.size() == m_LastModels.size() && std::equal(m_Models.begin(), m_Models.end(), m_LastModels.begin(),
		[](const Placed& a, const Placed& b) { return a.Id == b.Id; });
	if (!same)
	{
		std::vector<const void*> now;
		now.reserve(m_Models.size());
		for (const Placed& model : m_Models)
		{
			now.push_back(model.Id);
		}
		std::sort(now.begin(), now.end());
		for (const Placed& model : m_LastModels)
		{
			if (!std::binary_search(now.begin(), now.end(), model.Id))
			{
				AddMoved(glm::mat4(1.0f), AABB(model.Min, model.Max));
			}
		}
	}

	m_Known = false;
	if (m_Blocks.empty() || m_Frame <= m_BlocksFrame || m_Frame - m_BlocksFrame >= m_Moved.size())
	{
		return; // (older than what is kept of the movements)
	}
	const float cameraMovement = glm::distance(view.Position, m_View.Position);
	if (!IsPerspective(view.Projection) || !IsPerspective(m_View.Projection) || cameraMovement > FarthestMovement ||
		std::abs(view.Projection[1][1]) > std::abs(m_View.Projection[1][1]) * LargestZoom)
	{
		return;
	}
	m_Known = true;

	// What is nearer than this the near plane can have reached (at the picture's corners it is farther from the camera than
	// in its middle), or it moves in front of nearly everything
	const float nearPlane = std::max(m_View.Projection[3][2] / (m_View.Projection[2][2]), 0.0f); // where the depth is 0
	const float tooNear = DepthAt(m_View.Projection, nearPlane * NearPlaneMargin + cameraMovement);
	m_Depths.resize(m_Blocks.size());
	for (size_t b = 0; b < m_Blocks.size(); b++)
	{
		m_Depths[b] = m_Blocks[b].Farthest <= tooNear ? 1.0f : m_Blocks[b].Farthest;
	}
	for (uint64_t frame = m_BlocksFrame + 1; frame <= m_Frame; frame++)
	{
		for (const Box& moved : m_Moved[frame % m_Moved.size()])
		{
			Open(moved);
		}
	}
	OpenEdges(view, cameraMovement);

	// The old view's sides: on each the new view stays inside when its camera and the directions to its corners do
	const glm::mat4 rows = glm::transpose(m_View.ViewProjection);
	const glm::mat4 toWorld = glm::inverse(view.ViewProjection);
	glm::vec3 corners[4];
	for (int c = 0; c < 4; c++)
	{
		const glm::vec4 corner = toWorld * glm::vec4((c & 1) ? 1.0f : -1.0f, (c & 2) ? 1.0f : -1.0f, 0.5f, 1.0f);
		corners[c] = glm::normalize(glm::vec3(corner) / corner.w - view.Position);
	}
	const auto goesPast = [&](const glm::vec4& side)
	{
		const float length = glm::length(glm::vec3(side));
		const glm::vec3 inward = glm::vec3(side) / length;
		bool past = glm::dot(inward, view.Position) + side.w / length < -SideDistance;
		for (const glm::vec3& corner : corners)
		{
			past = past || glm::dot(inward, corner) < -SideDirection;
		}
		return past;
	};
	m_PastLeft = goesPast(rows[3] + rows[0]);
	m_PastRight = goesPast(rows[3] - rows[0]);
	m_PastTop = goesPast(rows[3] + rows[1]);
	m_PastBottom = goesPast(rows[3] - rows[1]);
}

OcclusionCulling::Rectangle OcclusionCulling::Project(const glm::mat4& transform, const AABB& box) const
{
	Rectangle rectangle;
	const glm::mat4 toClip = m_View.ViewProjection * transform;
	const glm::vec4 base = toClip * glm::vec4(box.Min, 1.0f);
	const glm::vec3 size = box.Max - box.Min;
	const glm::vec4 x = toClip[0] * size.x, y = toClip[1] * size.y, z = toClip[2] * size.z;
	glm::vec2 from(1.0e9f), to(-1.0e9f);
	uint32_t outside = 0x1f; // the view's sides (left, right, top, bottom, near) that all its corners are beyond
	for (int c = 0; c < 8; c++)
	{
		glm::vec4 corner = base;
		if (c & 1) corner += x;
		if (c & 2) corner += y;
		if (c & 4) corner += z;
		outside &= (corner.x < -corner.w ? 1u : 0u) | (corner.x > corner.w ? 2u : 0u) | (corner.y < -corner.w ? 4u : 0u) |
			(corner.y > corner.w ? 8u : 0u) | (corner.z <= 0.0f ? 16u : 0u);
		if (corner.w <= 1.0e-3f || corner.z <= 0.0f)
		{
			rectangle.BehindCamera = true;
			continue;
		}
		const glm::vec3 ndc = glm::vec3(corner) / corner.w;
		from = glm::min(from, glm::vec2(ndc));
		to = glm::max(to, glm::vec2(ndc));
		rectangle.Nearest = std::min(rectangle.Nearest, ndc.z);
		rectangle.Farthest = std::max(rectangle.Farthest, ndc.z);
	}
	rectangle.Outside = outside != 0;
	if (rectangle.Outside || rectangle.BehindCamera)
	{
		return rectangle;
	}
	// In blocks (y goes down the picture as the depth buffer's rows do)
	const glm::vec2 blocks((float)m_Width / BlockSize, (float)m_Height / BlockSize);
	const glm::vec2 first = (glm::clamp(from, -2.0f, 2.0f) * 0.5f + 0.5f) * blocks, last = (glm::clamp(to, -2.0f, 2.0f) * 0.5f + 0.5f) * blocks;
	rectangle.Left = std::max((int)std::floor(first.x), 0);
	rectangle.Top = std::max((int)std::floor(first.y), 0);
	rectangle.Right = std::min((int)std::floor(last.x), m_Columns - 1);
	rectangle.Bottom = std::min((int)std::floor(last.y), m_Rows - 1);
	rectangle.BeyondLeft = from.x < -1.0f;
	rectangle.BeyondRight = to.x > 1.0f;
	rectangle.BeyondTop = from.y < -1.0f;
	rectangle.BeyondBottom = to.y > 1.0f;
	return rectangle;
}

void OcclusionCulling::Open(const Box& moved)
{
	const Rectangle rectangle = Project(moved.Transform, moved.Bounds);
	if (rectangle.Outside)
	{
		return; // (it hid nothing)
	}
	if (rectangle.BehindCamera)
	{
		m_Known = false; // around the camera: it can have hidden anything
		return;
	}
	for (int row = rectangle.Top; row <= rectangle.Bottom; row++)
	{
		for (int column = rectangle.Left; column <= rectangle.Right; column++)
		{
			// (a block all in front of it: it wasn't seen there)
			float& depth = m_Depths[(size_t)row * m_Columns + column];
			depth = depth >= rectangle.Nearest ? 1.0f : depth;
		}
	}
}

void OcclusionCulling::OpenEdges(const View& view, float cameraMovement)
{
	// The characters: by block, how far one there can have moved
	const float characterMovement = std::min((float)std::max(view.Seconds - m_View.Seconds, 0.0) * CharacterSpeed, FarthestMovement);
	m_CharacterMovement.assign(m_Skinned.empty() ? 0 : m_Blocks.size(), 0.0f);
	bool anyCharacter = false;
	// The depth at a box's farthest corner, of a box partly behind the camera
	const auto characterFarthest = [&](const glm::vec3& boxMin, const glm::vec3& boxMax)
	{
		const glm::vec3 reach = glm::max(glm::abs(boxMin - m_View.Position), glm::abs(boxMax - m_View.Position));
		return DepthAt(m_View.Projection, glm::length(reach));
	};
	for (const auto& [boxMin, boxMax] : m_Skinned)
	{
		// (where it can have been then)
		Rectangle rectangle = Project(glm::mat4(1.0f), AABB(boxMin - characterMovement, boxMax + characterMovement));
		if (rectangle.Outside)
		{
			continue;
		}
		if (rectangle.BehindCamera)
		{
			rectangle = Rectangle();
			rectangle.Right = m_Columns - 1;
			rectangle.Bottom = m_Rows - 1;
			rectangle.Nearest = 0.0f;
			rectangle.Farthest = characterFarthest(boxMin - characterMovement, boxMax + characterMovement);
		}
		for (int row = rectangle.Top; row <= rectangle.Bottom; row++)
		{
			for (int column = rectangle.Left; column <= rectangle.Right; column++)
			{
				const size_t block = (size_t)row * m_Columns + column;
				// (all in front of the box, or all behind it: not its edges)
				if (m_Blocks[block].EdgeJump > 0.0f && m_Blocks[block].Farthest >= rectangle.Nearest && m_Blocks[block].EdgeNearest <= rectangle.Farthest)
				{
					m_CharacterMovement[block] = characterMovement;
					anyCharacter = true;
				}
			}
		}
	}
	if (cameraMovement <= 0.0f && !anyCharacter)
	{
		return;
	}

	// An edge at one distance in front of something at another: a movement of m meters uncovers m * (1 / near - 1 / far) *
	// the focal length in pixels, and what is seen there was up to m / near * the focal length away from the edge. Squares
	// around the edges' blocks, added up by their corners
	const float focalLength = FocalLength(m_View.Projection, m_Width, m_Height);
	const float jumpToPixels = focalLength / DepthScale(m_View.Projection);
	const int stride = m_Columns + 1;
	m_OpenCounts.assign((size_t)stride * (m_Rows + 1), 0);
	bool any = false;
	for (int row = 0; row < m_Rows; row++)
	{
		for (int column = 0; column < m_Columns; column++)
		{
			const size_t index = (size_t)row * m_Columns + column;
			const Block& block = m_Blocks[index];
			if (block.EdgeJump <= 0.0f)
			{
				continue;
			}
			const float movement = cameraMovement + (anyCharacter ? m_CharacterMovement[index] : 0.0f);
			if (block.EdgeJump * jumpToPixels * movement <= LeastUncovered)
			{
				continue;
			}
			const float pixels = movement * std::max(InverseDistance(m_View.Projection, block.EdgeNearest), 0.0f) * focalLength;
			const int reach = (int)std::min(std::ceil(pixels / BlockSize), (float)std::max(m_Columns, m_Rows));
			const int left = std::max(column - reach, 0), right = std::min(column + reach + 1, m_Columns);
			const int top = std::max(row - reach, 0), bottom = std::min(row + reach + 1, m_Rows);
			m_OpenCounts[(size_t)top * stride + left]++;
			m_OpenCounts[(size_t)top * stride + right]--;
			m_OpenCounts[(size_t)bottom * stride + left]--;
			m_OpenCounts[(size_t)bottom * stride + right]++;
			any = true;
		}
	}
	if (!any)
	{
		return;
	}
	for (int row = 0; row < m_Rows; row++)
	{
		int inRow = 0; // the squares over this block, of this row's corners; with the rows' above, all
		for (int column = 0; column < m_Columns; column++)
		{
			const size_t corner = (size_t)row * stride + column;
			inRow += m_OpenCounts[corner];
			m_OpenCounts[corner] = inRow + (row > 0 ? m_OpenCounts[corner - stride] : 0);
			if (m_OpenCounts[corner] > 0)
			{
				m_Depths[(size_t)row * m_Columns + column] = 1.0f;
			}
		}
	}
}

bool OcclusionCulling::IsHidden(const glm::mat4& transform, const AABB& box) const
{
	if (!m_Known)
	{
		return false;
	}
	const Rectangle rectangle = Project(transform, box);
	if (rectangle.Outside || rectangle.BehindCamera || rectangle.Left > rectangle.Right || rectangle.Top > rectangle.Bottom ||
		(rectangle.BeyondLeft && m_PastLeft) || (rectangle.BeyondRight && m_PastRight) ||
		(rectangle.BeyondTop && m_PastTop) || (rectangle.BeyondBottom && m_PastBottom))
	{
		return false; // some of it can be where the old view didn't show anything
	}
	for (int row = rectangle.Top; row <= rectangle.Bottom; row++)
	{
		const float* depths = &m_Depths[(size_t)row * m_Columns];
		for (int column = rectangle.Left; column <= rectangle.Right; column++)
		{
			if (rectangle.Nearest <= depths[column])
			{
				return false;
			}
		}
	}
	return true;
}

void OcclusionCulling::Record(RHI::CommandList* commandList, RHI::Texture* depth, const View& view, uint32_t frameSlot)
{
	if (!m_Pipeline || !depth || !IsPerspective(view.Projection))
	{
		return;
	}
	const uint32_t width = depth->GetDesc().Width, height = depth->GetDesc().Height;
	const uint32_t columns = (width + BlockSize - 1) / BlockSize, rows = (height + BlockSize - 1) / BlockSize;
	const uint64_t byteSize = (uint64_t)columns * rows * sizeof(Block);
	if (!m_BlockBuffer || m_BlockBuffer->GetDesc().ByteSize < byteSize)
	{
		RHI::BufferDesc desc;
		desc.ByteSize = byteSize;
		desc.IsStorageBuffer = true;
		desc.InitialState = RHI::ResourceStates::Storage;
		desc.KeepInitialState = true;
		desc.DebugName = "Occlusion depth";
		m_BlockBuffer = RHI::GetDevice()->CreateBuffer(desc);
		m_Set = nullptr;
	}
	Readback& readback = m_Readbacks[frameSlot];
	if (!readback.Buffer || readback.Buffer->GetDesc().ByteSize < byteSize)
	{
		RHI::BufferDesc desc;
		desc.ByteSize = byteSize;
		desc.CpuAccess = RHI::CpuAccess::Read;
		desc.InitialState = RHI::ResourceStates::CopyDest;
		desc.KeepInitialState = true;
		desc.DebugName = "Occlusion depth readback";
		readback.Buffer = RHI::GetDevice()->CreateBuffer(desc);
	}
	if (!m_BlockBuffer || !readback.Buffer)
	{
		return;
	}
	if (!m_Set || m_SetDepth.Get() != depth)
	{
		RHI::BindingSetDesc set;
		set.Bindings = { RHI::BindingSetItem::Texture(0, depth), RHI::BindingSetItem::StorageBuffer(1, m_BlockBuffer.Get()),
			RHI::BindingSetItem::DrawConstants(0, sizeof(float)) };
		m_Set = RHI::GetDevice()->CreateBindingSet(set, m_Layout.Get());
		m_SetDepth = depth;
	}
	commandList->ClearState(); // (nothing kept from the pass before)
	RHI::ComputeState state;
	state.Pipeline = m_Pipeline.Get();
	state.Bindings = { m_Set.Get() };
	commandList->SetComputeState(state);
	const float leastJump = DepthScale(view.Projection) / (FocalLength(view.Projection, width, height) * EdgeMovement);
	commandList->SetDrawConstants(leastJump);
	commandList->Dispatch(columns, rows);
	commandList->CopyBuffer(readback.Buffer.Get(), 0, m_BlockBuffer.Get(), 0, byteSize);
	readback.DrawnView = view;
	readback.Width = width;
	readback.Height = height;
	readback.Frame = m_Frame;
	readback.Pending = true;
}

void OcclusionCulling::SelfTest()
{
	std::string problem;
	const auto check = [&](bool ok, const char* what)
	{
		if (!ok && problem.empty())
		{
			problem = what;
		}
	};
	// A camera at the origin that looks along -z at a wall 5 m away, over the left half of the picture; behind it, all over
	// the picture, one at 20 m
	const uint32_t width = 640, height = 320;
	const int columns = width / BlockSize, rows = height / BlockSize;
	const auto lookFrom = [&](const glm::vec3& position, float yaw, double seconds, float fieldOfView)
	{
		View view;
		view.Projection = glm::perspective(glm::radians(fieldOfView), (float)width / height, 0.1f, 100.0f);
		view.Position = position;
		view.Seconds = seconds;
		view.ViewProjection = view.Projection * glm::rotate(glm::mat4(1.0f), glm::radians(yaw), glm::vec3(0.0f, 1.0f, 0.0f)) *
			glm::translate(glm::mat4(1.0f), -position);
		return view;
	};
	const auto look = [&](const glm::vec3& position, float yaw = 0.0f, double seconds = 0.0) { return lookFrom(position, yaw, seconds, 90.0f); };
	const View old = look(glm::vec3(0.0f));
	const auto depthAt = [&](float distance) { const glm::vec4 clip = old.ViewProjection * glm::vec4(0.0f, 0.0f, -distance, 1.0f); return clip.z / clip.w; };
	const auto block = [&](float farthest) { Block b; b.Farthest = depthAt(farthest); return b; };
	std::vector<Block> picture((size_t)columns * rows, block(20.0f));
	for (int row = 0; row < rows; row++)
	{
		for (int column = 0; column < columns / 2; column++)
		{
			picture[(size_t)row * columns + column] = block(5.0f);
		}
		Block& edge = picture[(size_t)row * columns + columns / 2 - 1];
		edge.EdgeNearest = depthAt(5.0f);
		edge.EdgeJump = depthAt(20.0f) - depthAt(5.0f);
	}
	const glm::mat4 still(1.0f);
	const auto boxAt = [](float x, float z, float half) { return AABB(glm::vec3(x - half, -half, z - half), glm::vec3(x + half, half, z + half)); };
	const AABB nearEdge = boxAt(-0.3f, -10.0f, 0.2f), farFromEdge = boxAt(-6.0f, -10.0f, 0.2f), inFront = boxAt(-2.0f, -3.0f, 0.2f);
	const AABB behindAll = boxAt(6.0f, -30.0f, 0.2f), onTheRight = boxAt(6.0f, -10.0f, 0.2f), overLeftSide = boxAt(-20.0f, -10.0f, 0.5f), overRightSide = boxAt(60.0f, -30.0f, 0.5f);

	// A frame with the picture above as the last one's, and what happened since
	OcclusionCulling test;
	const auto frame = [&](const View& now, const auto& happened)
	{
		test.Reset();
		test.m_Frame++;
		test.m_Moved[test.m_Frame % test.m_Moved.size()].clear();
		test.m_Blocks = picture;
		test.SetFrame(width, height, old, test.m_Frame - 1);
		happened();
		test.Prepare(now);
	};
	const auto nothing = []() {};
	const auto hidden = [&](const AABB& box) { return test.IsHidden(still, box); };

	frame(old, nothing);
	check(hidden(nearEdge) && hidden(farFromEdge) && hidden(behindAll), "what is behind a wall is hidden");
	check(!hidden(inFront) && !hidden(onTheRight), "what is in front of the walls isn't");
	check(!hidden(boxAt(0.0f, -10.0f, 0.5f)), "what looks out past the edge isn't");
	check(hidden(overLeftSide) && hidden(overRightSide), "a box across the picture's side is hidden while the camera stands still");
	check(!hidden(boxAt(0.0f, 0.0f, 1.0f)), "a box around the camera isn't hidden");

	frame(look(glm::vec3(0.1f, 0.0f, 0.0f)), nothing);
	check(!hidden(nearEdge), "a camera that moved can see what was behind the edge");
	check(hidden(farFromEdge) && hidden(behindAll), "but not what is far from it");
	check(!hidden(overRightSide), "nor is known what comes in at the side it moved to");
	frame(look(glm::vec3(0.0f), 5.0f), nothing); // to the right
	check(hidden(nearEdge) && hidden(farFromEdge) && hidden(overLeftSide), "a camera that only turned sees nothing past an edge");
	check(!hidden(overRightSide), "but the side it turned to");
	frame(look(glm::vec3(2.0f, 0.0f, 0.0f)), nothing);
	check(!hidden(farFromEdge), "after a jump of the camera nothing is known");
	frame(lookFrom(glm::vec3(0.0f), 0.0f, 0.0, 45.0f), nothing);
	check(!hidden(farFromEdge), "after a zoom in nothing is known");

	frame(old, [&]() { test.AddMoved(still, boxAt(-3.0f, -5.0f, 0.5f)); });
	check(!hidden(farFromEdge), "a door that opened hides nothing");
	check(hidden(nearEdge) && hidden(behindAll), "only in its place");
	frame(old, [&]() { test.AddMoved(still, boxAt(-6.0f, -10.0f, 0.5f)); });
	check(hidden(farFromEdge), "what moved behind the wall changes nothing");
	frame(old, [&]() { test.AddMoved(still, boxAt(0.0f, 10.0f, 0.5f)); test.AddMoved(still, boxAt(40.0f, -5.0f, 6.0f)); });
	check(hidden(farFromEdge) && hidden(nearEdge), "nor what moved behind the camera or beside it");
	frame(old, [&]() { test.AddMoved(still, boxAt(0.0f, 0.0f, 0.5f)); });
	check(!hidden(farFromEdge), "what moved around the camera can have hidden anything");
	const int id = 0;
	frame(old, [&]() { test.m_LastModels.push_back({ &id, glm::vec3(-3.5f, -0.5f, -5.5f), glm::vec3(-2.5f, 0.5f, -4.5f) }); });
	check(!hidden(farFromEdge) && hidden(nearEdge), "a model that is gone hides nothing");
	frame(old, [&]() { test.m_LastModels.push_back({ &id, glm::vec3(-3.5f, -0.5f, -5.5f), glm::vec3(-2.5f, 0.5f, -4.5f) });
		test.m_Models = test.m_LastModels; });
	check(hidden(farFromEdge), "one that stays does");
	frame(look(glm::vec3(0.0f), 0.0f, 0.02), [&]() { test.AddSkinned(glm::vec3(-1.0f, -1.0f, -6.0f), glm::vec3(0.5f, 1.0f, -4.0f)); });
	check(!hidden(nearEdge) && hidden(farFromEdge), "a character can have moved on");

	if (problem.empty())
	{
		Log::GetLogger()->info("Occlusion culling self-test passed");
	}
	else
	{
		Log::GetLogger()->error("Occlusion culling self-test failed: {0}", problem);
	}
}
