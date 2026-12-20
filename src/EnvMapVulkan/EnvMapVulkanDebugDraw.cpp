#include "EnvMapVulkanDebugDrawPass.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include "EnvMapVulkanProfiler.h"

#include "EnvMapVulkanRHIPass.h"

#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"

#include <algorithm>
#include <array>
#include <cstring>


static_assert(sizeof(EnvMapVulkanDebugDrawList::Triangle) == 48, "layout mismatch with DebugDraw.glsl");
static_assert(sizeof(EnvMapVulkanDebugDrawList::Line) == 32, "layout mismatch with DebugDraw.glsl");
static_assert(sizeof(EnvMapVulkanDebugDrawList::Dot) == 32, "layout mismatch with DebugDraw.glsl");

static float ColorBits(uint32_t color)
{
	float bits;
	memcpy(&bits, &color, sizeof(bits));
	return bits;
}

void EnvMapVulkanDebugDrawList::AddTriangle(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, uint32_t color)
{
	Triangles.push_back({ glm::vec4(a, ColorBits(color)), glm::vec4(b, 0.0f), glm::vec4(c, 0.0f) });
}

void EnvMapVulkanDebugDrawList::AddLine(const glm::vec3& a, const glm::vec3& b, uint32_t color, float width)
{
	Lines.push_back({ glm::vec4(a, ColorBits(color)), glm::vec4(b, width) });
}

void EnvMapVulkanDebugDrawList::AddDot(const glm::vec3& center, uint32_t color, float radius, uint32_t outline)
{
	Dots.push_back({ glm::vec4(center, ColorBits(color)), glm::vec4(radius, ColorBits(outline), 0.0f, 0.0f) });
}

void EnvMapVulkanDebugDrawList::Clear()
{
	Triangles.clear();
	Lines.clear();
	Dots.clear();
}

namespace EnvMapVulkanDebugDraw
{
	// The draw constants of DebugDraw.glsl (128 bytes: the least every GPU has)
	struct DrawPush
	{
		glm::mat4 ViewProjection;
		glm::uvec4 Draw;     // x: the draw's first vec4 in its buffer, y: what it draws (0 triangles, 1 lines, 2 dots)
		glm::vec4 Viewport;  // xy: the size in pixels, z: the hidden parts' alpha, w: the depth tolerance (meters)
		glm::vec4 Camera;    // xyz: where it is, w: the draw distance (0: no limit)
		glm::vec4 Depth;     // xy: the projection's [2][2] and [3][2] (a depth to a distance)
	};
	static_assert(sizeof(DrawPush) == 128, "layout mismatch with DebugDrawPush in DebugDraw.glsl");

	constexpr uint32_t FramesInFlight = H2M::VulkanFrameSync::MaxFramesInFlight;
	constexpr uint64_t PaletteSize = 64 * sizeof(uint32_t); // the frame buffer's first 256 bytes (16 vec4s)
	constexpr uint32_t PaletteVec4s = (uint32_t)(PaletteSize / sizeof(glm::vec4));

	// A storage buffer the CPU writes through its mapping (one per frame slot: no frame in flight reads the one written)
	struct Buffer
	{
		RHI::BufferHandle Rhi;
		void* Mapped = nullptr;
		uint64_t Size = 0;
	};

	// Where a list's primitives are in its buffer, in vec4s
	struct Layout
	{
		uint32_t Triangles = 0, TriangleCount = 0;
		uint32_t Lines = 0, LineCount = 0;
		uint32_t Dots = 0, DotCount = 0;
		uint32_t End = 0;
	};

	struct Persistent
	{
		uint64_t Key = 0;
		Buffer Data;
		RHI::BindingSetHandle Set; // set 1: its primitives
		Layout Where;
	};

	struct State
	{
		RHI::ShaderHandle VertexShader, FragmentShader;
		RHI::BindingLayoutHandle FrameLayout;     // set 0: the scene's depth, the palette, the draw constants
		RHI::BindingLayoutHandle PrimitiveLayout; // set 1: a list's primitives
		std::vector<std::pair<RHI::Format, RHI::GraphicsPipelineHandle>> Pipelines; // by the target's format
		bool LayoutsFailed = false;

		std::array<Buffer, FramesInFlight> FrameData; // the palette, then the frame's list
		std::array<RHI::BindingSetHandle, FramesInFlight> FrameSets;     // depth + palette
		std::array<RHI::BindingSetHandle, FramesInFlight> PrimitiveSets; // the frame's list
		std::array<RHI::Buffer*, FramesInFlight> SetBuffer = {};
		std::array<RHI::Texture*, FramesInFlight> SetDepth = {};

		EnvMapVulkanDebugDrawList FrameList;
		FrameSettings Settings;

		Persistent Current;
		bool CurrentSet = false; // set for the next frame
		EnvMapVulkanDebugDrawList Building; // reused: its memory stays
	};
	static State s;

	// Read by the shaders between command lists (the CPU's writes are seen at the next submission)
	static void CreateBuffer(Buffer& buffer, uint64_t size)
	{
		RHI::BufferDesc desc;
		desc.ByteSize = size;
		desc.IsStorageBuffer = true;
		desc.CpuAccess = RHI::CpuAccess::Write;
		desc.InitialState = RHI::ResourceStates::ShaderResource;
		desc.KeepInitialState = true;
		desc.DebugName = "Debug draw";
		buffer.Rhi = RHI::GetDevice()->CreateBuffer(desc);
		buffer.Mapped = RHI::GetDevice()->MapBuffer(buffer.Rhi.Get(), RHI::CpuAccess::Write);
		buffer.Size = size;
	}

	// The shaders and binding layouts, made the first time they are needed
	static bool CreateLayouts()
	{
		if (s.FrameLayout || s.LayoutsFailed)
		{
			return !s.LayoutsFailed;
		}
		s.VertexShader = EnvMapVulkanRHI::LoadShader("DebugDraw", RHI::ShaderType::Vertex);
		s.FragmentShader = EnvMapVulkanRHI::LoadShader("DebugDraw", RHI::ShaderType::Fragment);
		if (!s.VertexShader || !s.FragmentShader)
		{
			s.LayoutsFailed = true;
			return false;
		}
		RHI::BindingLayoutDesc frameDesc;
		frameDesc.RegisterSpace = 0;
		frameDesc.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 1),
			RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, sizeof(DrawPush)) };
		s.FrameLayout = RHI::GetDevice()->CreateBindingLayout(frameDesc);
		RHI::BindingLayoutDesc primitiveDesc;
		primitiveDesc.RegisterSpace = 1;
		primitiveDesc.Visibility = RHI::ShaderType::Vertex;
		primitiveDesc.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 0) };
		s.PrimitiveLayout = RHI::GetDevice()->CreateBindingLayout(primitiveDesc);
		return true;
	}

	static RHI::BindingSetHandle CreatePrimitiveSet(RHI::Buffer* buffer)
	{
		RHI::BindingSetDesc desc;
		desc.Bindings = { RHI::BindingSetItem::Buffer(0, buffer) };
		return RHI::GetDevice()->CreateBindingSet(desc, s.PrimitiveLayout.Get());
	}

	// No vertex buffers (the vertex stage reads the primitives from the buffer); the scene's depth is tested in the fragment
	// stage (hidden parts are drawn faintly, not dropped); premultiplied "over": the overlay keeps the color times its
	// coverage, and the coverage, as the viewport composite expects them (ViewportComposite.glsl)
	static RHI::GraphicsPipeline* GetPipeline(RHI::Format format)
	{
		for (const auto& [pipelineFormat, pipeline] : s.Pipelines)
		{
			if (pipelineFormat == format)
			{
				return pipeline.Get();
			}
		}
		RHI::GraphicsPipelineDesc desc;
		desc.VS = s.VertexShader;
		desc.FS = s.FragmentShader;
		desc.RenderState = EnvMapVulkanRHI::QuadRenderState();
		RHI::BlendState::RenderTarget& blend = desc.RenderState.BlendState.Targets[0];
		blend.BlendEnable = true;
		blend.SrcBlend = RHI::BlendFactor::One;
		blend.DestBlend = RHI::BlendFactor::InvSrcAlpha;
		blend.SrcBlendAlpha = RHI::BlendFactor::One;
		blend.DestBlendAlpha = RHI::BlendFactor::InvSrcAlpha;
		desc.BindingLayouts = { s.FrameLayout, s.PrimitiveLayout };
		RHI::FramebufferInfo info;
		info.ColorFormats = { format };
		RHI::GraphicsPipelineHandle pipeline = RHI::GetDevice()->CreateGraphicsPipeline(desc, info);
		s.Pipelines.push_back({ format, pipeline });
		return pipeline.Get();
	}

	// The vec4s a list takes, and where each kind starts after first
	static Layout GetLayout(const EnvMapVulkanDebugDrawList& list, uint32_t first)
	{
		Layout layout;
		layout.Triangles = first;
		layout.TriangleCount = (uint32_t)list.Triangles.size();
		layout.Lines = layout.Triangles + layout.TriangleCount * 3;
		layout.LineCount = (uint32_t)list.Lines.size();
		layout.Dots = layout.Lines + layout.LineCount * 2;
		layout.DotCount = (uint32_t)list.Dots.size();
		layout.End = layout.Dots + layout.DotCount * 2;
		return layout;
	}

	static void CopyList(const EnvMapVulkanDebugDrawList& list, const Layout& layout, void* mapped)
	{
		glm::vec4* data = (glm::vec4*)mapped;
		if (!list.Triangles.empty()) memcpy(data + layout.Triangles, list.Triangles.data(), list.Triangles.size() * sizeof(list.Triangles[0]));
		if (!list.Lines.empty()) memcpy(data + layout.Lines, list.Lines.data(), list.Lines.size() * sizeof(list.Lines[0]));
		if (!list.Dots.empty()) memcpy(data + layout.Dots, list.Dots.data(), list.Dots.size() * sizeof(list.Dots[0]));
	}

	// ---- The lists

	EnvMapVulkanDebugDrawList& Frame()
	{
		return s.FrameList;
	}

	FrameSettings& Settings()
	{
		return s.Settings;
	}

	// The current persistent list let go (its buffer and set are freed after the frames that read them)
	static void RetireCurrent()
	{
		s.Current = Persistent();
	}

	void SetPersistent(uint64_t key, const std::function<void(EnvMapVulkanDebugDrawList&)>& fill)
	{
		if (key == 0)
		{
			return;
		}
		s.CurrentSet = true;
		if (key == s.Current.Key || !RHI::GetDevice() || !CreateLayouts())
		{
			return;
		}
		RetireCurrent();
		s.Building.Clear();
		fill(s.Building);
		s.Current.Key = key;
		s.Current.Where = GetLayout(s.Building, 0);
		if (s.Current.Where.End == 0)
		{
			return; // nothing to draw: no buffer
		}
		CreateBuffer(s.Current.Data, (uint64_t)s.Current.Where.End * sizeof(glm::vec4));
		CopyList(s.Building, s.Current.Where, s.Current.Data.Mapped);
		s.Current.Set = CreatePrimitiveSet(s.Current.Data.Rhi.Get());
		s.Building.Clear();
		s.Building.Triangles.shrink_to_fit(); // a large mesh's copy isn't kept
		s.Building.Lines.shrink_to_fit();
		s.Building.Dots.shrink_to_fit();
	}

	bool HasDrawings()
	{
		return !s.FrameList.IsEmpty() || (s.CurrentSet && s.Current.Where.End > 0);
	}

	// ---- Each frame

	void Record(RHI::CommandList* commandList, const RecordInfo& info)
	{
		// A persistent list nobody set for this frame goes
		if (!s.CurrentSet)
		{
			RetireCurrent();
		}
		s.CurrentSet = false;

		const bool persistent = s.Current.Where.End > 0;
		if ((s.FrameList.IsEmpty() && !persistent) || !commandList || !info.Target || !info.SceneDepth || !CreateLayouts())
		{
			s.FrameList.Clear();
			return;
		}
		RHI::GraphicsPipeline* pipeline = GetPipeline(info.Target->GetDesc().Format);
		if (!pipeline)
		{
			s.FrameList.Clear();
			return;
		}
		const uint32_t width = info.Target->GetDesc().Width;
		const uint32_t height = info.Target->GetDesc().Height;
		const uint32_t slot = info.FrameSlot % FramesInFlight;

		// The palette and the frame's list into the slot's buffer (its last frame is done with it)
		const Layout frameLayout = GetLayout(s.FrameList, PaletteVec4s);
		Buffer& buffer = s.FrameData[slot];
		const uint64_t size = (uint64_t)frameLayout.End * sizeof(glm::vec4);
		if (buffer.Size < size)
		{
			CreateBuffer(buffer, std::max<uint64_t>(size * 2, 4096 * sizeof(glm::vec4))); // (the old one is freed after the frames that read it)
		}
		memcpy(buffer.Mapped, s.Settings.Palette, PaletteSize);
		CopyList(s.FrameList, frameLayout, buffer.Mapped);

		if (s.SetBuffer[slot] != buffer.Rhi.Get() || s.SetDepth[slot] != info.SceneDepth)
		{
			RHI::BindingSetDesc frameDesc;
			frameDesc.Bindings = { RHI::BindingSetItem::Texture(0, info.SceneDepth), RHI::BindingSetItem::Buffer(1, buffer.Rhi.Get(), RHI::BufferRange(0, PaletteSize)),
				RHI::BindingSetItem::DrawConstants(0, sizeof(DrawPush)) };
			s.FrameSets[slot] = RHI::GetDevice()->CreateBindingSet(frameDesc, s.FrameLayout.Get());
			s.PrimitiveSets[slot] = CreatePrimitiveSet(buffer.Rhi.Get());
			s.SetBuffer[slot] = buffer.Rhi.Get();
			s.SetDepth[slot] = info.SceneDepth;
		}

		EnvMapVulkanProfiler::Scope debugScope(RHI::Vulkan::GetVkCommandBuffer(commandList), "Debug Drawings", "The debug views' drawings in "
			"the world (the Navigation view's navmesh, paths and agents): triangles, and lines and dots made of two triangles each in the "
			"vertex shader, tested against the scene's depth in the fragment shader (what the scene hides is drawn faintly).");
		// The overlay as its render pass leaves it, the depth as MakeDepthReadable leaves it (R3 moves those passes into the RHI)
		commandList->BeginTrackingTextureState(info.Target, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
		commandList->BeginTrackingTextureState(info.SceneDepth, RHI::AllSubresources, RHI::ResourceStates::DepthRead);
		commandList->SetResourceStatesForBindingSet(s.FrameSets[slot].Get());
		commandList->SetResourceStatesForBindingSet(s.PrimitiveSets[slot].Get());
		if (persistent)
		{
			commandList->SetResourceStatesForBindingSet(s.Current.Set.Get());
		}
		EnvMapVulkanRHI::BeginRenderPass(commandList, info.Target, RHI::LoadOp::Load, RHI::Color(), nullptr, "Debug drawings");
		EnvMapVulkanProfiler::CountRenderPass(width, height);

		DrawPush push;
		push.ViewProjection = info.ViewProjection;
		push.Viewport = glm::vec4((float)width, (float)height, s.Settings.HiddenAlpha, s.Settings.DepthTolerance);
		push.Camera = glm::vec4(info.CameraPosition, std::max(s.Settings.DrawDistance, 0.0f));
		push.Depth = glm::vec4(info.Projection[2][2], info.Projection[3][2], 0.0f, 0.0f);
		RHI::GraphicsState state;
		state.Pipeline = pipeline;
		RHI::Viewport viewport;
		viewport.MaxX = (float)width;
		viewport.MaxY = (float)height;
		state.Viewport.Viewports = { viewport };
		auto drawList = [&](RHI::BindingSet* primitives, const Layout& layout)
		{
			state.Bindings = { s.FrameSets[slot].Get(), primitives };
			commandList->SetGraphicsState(state);
			const struct { uint32_t First, Count, Kind, VerticesEach; } draws[3] = {
				{ layout.Triangles, layout.TriangleCount, 0, 3 }, { layout.Lines, layout.LineCount, 1, 6 }, { layout.Dots, layout.DotCount, 2, 6 } };
			for (const auto& draw : draws)
			{
				if (draw.Count == 0)
				{
					continue;
				}
				push.Draw = glm::uvec4(draw.First, draw.Kind, 0u, 0u);
				commandList->SetDrawConstants(push);
				RHI::DrawArguments arguments;
				arguments.VertexCount = draw.Count * draw.VerticesEach;
				commandList->Draw(arguments);
				EnvMapVulkanProfiler::CountDraw(draw.Count * (draw.VerticesEach / 3));
			}
		};
		// The persistent list (the mesh) under the frame's (what moves on it)
		if (persistent)
		{
			drawList(s.Current.Set.Get(), s.Current.Where);
		}
		drawList(s.PrimitiveSets[slot].Get(), frameLayout);
		commandList->EndRenderPass();
		commandList->SetTextureState(info.Target, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
		commandList->CommitBarriers();
		s.FrameList.Clear();
	}

	void Shutdown()
	{
		s = State(); // (the RHI objects are freed after the frames that use them)
	}
}
