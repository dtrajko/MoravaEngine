#include "EnvMapVulkanTrails.h"

#include "EnvMapVulkanBindings.h"
#include "EnvMapVulkanProfiler.h"
#include "EnvMapVulkanRHIPass.h"
#include "EnvMapVulkanScene.h"

#include "Core/Log.h"
#include "Core/ResourceManager.h"
#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"
#include "H2M/Platform/Vulkan/VulkanTextureH2M.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <unordered_set>


namespace EnvMapVulkanTrails
{
	// The std430 layout of TrailPoint in Trails.glsl
	struct GPUPoint
	{
		glm::vec4 PositionConnected; // xyz: on the surface, lifted; w: 1 joined to the point before
		glm::vec4 SideAlong;         // xyz: half the ribbon's width, sideways; w: meters along the ribbon
		glm::vec4 Color;
	};
	static_assert(sizeof(GPUPoint) == 48, "layout mismatch with TrailPoint in Trails.glsl");

	// The push constants of Trails.glsl
	struct DrawPush
	{
		glm::uvec4 Trail;   // x: its first point in the buffer; y: 1 textured
		glm::vec4 Texture;  // x: the meters along the ribbon a texture covers once
	};
	static_assert(sizeof(DrawPush) == 32, "layout mismatch with TrailDrawPush in Trails.glsl");

	constexpr uint32_t FramesInFlight = H2M::VulkanFrameSync::MaxFramesInFlight;
	constexpr uint32_t PointSet = 1, TextureSet = 2;

	// A storage buffer the CPU writes through its mapping (one per frame slot: no frame in flight reads the one written)
	struct Buffer
	{
		RHI::BufferHandle Rhi;
		void* Mapped = nullptr;
		uint64_t Size = 0;
	};

	// A trail's draw this frame
	struct Draw
	{
		uint32_t First = 0, Count = 0; // its points in the buffer
		std::string Texture;
		float TileLength = 1.0f;
	};

	struct TextureEntry
	{
		H2M::RefH2M<H2M::Texture2D_H2M> Texture;
		RHI::BindingSetHandle Set;
		bool Failed = false;
	};

	struct State
	{
		RHI::GraphicsPipelineHandle Pipeline;
		RHI::FramebufferInfo PipelineTarget;             // the formats the pipeline was made for
		RHI::BindingLayoutHandle PointLayout, TextureLayout;

		std::array<Buffer, FramesInFlight> Points;       // host visible, one per frame in flight
		std::array<RHI::BindingSetHandle, FramesInFlight> PointSets;
		std::array<RHI::Buffer*, FramesInFlight> SetBuffer = {}; // the buffer each set holds

		std::vector<GPUPoint> FramePoints;
		std::vector<Draw> Draws;
		double Clock = 0.0;

		H2M::RefH2M<H2M::Texture2D_H2M> White;
		RHI::BindingSetHandle WhiteSet;
		std::map<std::string, TextureEntry> Textures;

		Stats FrameStats;
	};
	static State s;

	static void CreateBuffer(Buffer& buffer, uint64_t size)
	{
		RHI::BufferDesc desc;
		desc.ByteSize = size;
		desc.IsStorageBuffer = true;
		desc.CpuAccess = RHI::CpuAccess::Write;
		desc.DebugName = "Trails";
		buffer.Rhi = RHI::GetDevice()->CreateBuffer(desc);
		buffer.Mapped = RHI::GetDevice()->MapBuffer(buffer.Rhi.Get(), RHI::CpuAccess::Write);
		buffer.Size = size;
	}

	static void DestroyBuffer(Buffer& buffer)
	{
		buffer = Buffer(); // the RHI buffer is freed after the frames in flight that read it
	}

	// ---- The pipeline

	static bool SameTarget(const RHI::FramebufferInfo& a, const RHI::FramebufferInfo& b)
	{
		return a.ColorFormats == b.ColorFormats && a.DepthFormat == b.DepthFormat && a.SampleCount == b.SampleCount;
	}

	static void CreatePipeline(const RHI::FramebufferInfo& target)
	{
		RHI::Device* device = RHI::GetDevice();
		// Set 0 (declared as the PBR shaders do: the per-frame set fits), set 1 (the points), set 2 (the texture)
		if (!s.PointLayout)
		{
			RHI::BindingLayoutDesc points;
			points.Visibility = RHI::ShaderType::All;
			points.RegisterSpace = PointSet;
			points.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 0) };
			s.PointLayout = device->CreateBindingLayout(points);
			RHI::BindingLayoutDesc texture;
			texture.Visibility = RHI::ShaderType::All;
			texture.RegisterSpace = TextureSet;
			texture.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0) };
			s.TextureLayout = device->CreateBindingLayout(texture);
		}

		RHI::GraphicsPipelineDesc desc;
		s.PipelineTarget = target;
		if (!EnvMapVulkanRHI::LoadShaders("Trails", desc))
		{
			s.Pipeline = nullptr;
			return;
		}
		// No vertex buffers: the vertex stage makes the ribbon from the points
		desc.BindingLayouts = { EnvMapVulkanBindings::GetFrameLayout(), s.PointLayout, s.TextureLayout, EnvMapVulkanBindings::GetDrawLayout() };
		// Seen from either side; pulled toward the camera a little (on top of the lift) so the road doesn't show through
		RHI::RenderState& state = desc.RenderState;
		state.RasterState.CullMode = RHI::RasterCullMode::None;
		state.RasterState.DepthBias = -1.0f;
		state.RasterState.SlopeScaledDepthBias = -1.0f;
		state.DepthStencilState.DepthWriteEnable = false;
		state.DepthStencilState.DepthFunc = RHI::ComparisonFunc::LessOrEqual;
		// Multiplied: the scene's color times the shader's (1 where there's no mark). The scene's alpha stays
		RHI::BlendState::RenderTarget& blend = state.BlendState.Targets[0];
		blend.BlendEnable = true;
		blend.SrcBlend = RHI::BlendFactor::Zero;
		blend.DestBlend = RHI::BlendFactor::SrcColor;
		blend.SrcBlendAlpha = RHI::BlendFactor::Zero;
		blend.DestBlendAlpha = RHI::BlendFactor::One;
		blend.ColorWriteMask = RHI::ColorMask::Red | RHI::ColorMask::Green | RHI::ColorMask::Blue;
		s.Pipeline = EnvMapVulkanRHI::CreatePipeline(desc, target, "Trails");
	}

	// ---- The trails' texture sets

	static RHI::BindingSet* GetTextureSet(const std::string& path)
	{
		auto makeSet = [](const H2M::RefH2M<H2M::Texture2D_H2M>& texture)
		{
			RHI::BindingSetDesc desc;
			desc.Bindings = { RHI::BindingSetItem::Texture(0, texture.As<H2M::VulkanTexture2D_H2M>()->GetTexture()) };
			return RHI::GetDevice()->CreateBindingSet(desc, s.TextureLayout.Get());
		};
		if (path.empty())
		{
			if (!s.WhiteSet)
			{
				if (!s.White)
				{
					const uint32_t white = 0xFFFFFFFF;
					s.White = H2M::Texture2D_H2M::Create(H2M::ImageFormatH2M::RGBA, 1, 1, &white);
				}
				s.WhiteSet = makeSet(s.White);
			}
			return s.WhiteSet.Get();
		}
		TextureEntry& entry = s.Textures[path];
		if (!entry.Set && !entry.Failed)
		{
			entry.Texture = ResourceManager::LoadTexture2D_H2M(path, true);
			if (!entry.Texture || !entry.Texture->Loaded())
			{
				Log::GetLogger()->error("Trails: can't read the texture '{}' (a plain band instead)", path);
				entry.Failed = true;
				entry.Texture = {};
			}
			else
			{
				entry.Set = makeSet(entry.Texture);
			}
		}
		return entry.Failed ? GetTextureSet("") : entry.Set.Get();
	}

	// ---- Each frame

	static bool IsPreviewed(const EnvMapVulkanScene& scene, EnvMapVulkanEntityID entity, const std::unordered_set<EnvMapVulkanEntityID>& selected)
	{
		for (EnvMapVulkanEntityID e = entity; e != NoEntity; e = scene.GetParent(e))
		{
			if (selected.count(e))
			{
				return true;
			}
		}
		return false;
	}

	// A trail's new points: one when it moved MinDistance from its last (or a new ribbon after a stop or a jump)
	static bool LeavePoints(TrailComponent& trail, const glm::vec3& position, const glm::vec3& up, bool emits)
	{
		const TrailSettings& p = trail.Settings;
		TrailPoints& points = trail.Points;
		if (!emits)
		{
			points.Open = false;
			return false;
		}
		TrailPoint point;
		point.Position = position;
		point.Up = up;
		point.Color = p.Color;
		point.Width = p.Width;
		point.Time = s.Clock;
		if (points.Open && points.GetCount() > 0)
		{
			const TrailPoint& last = points.Newest();
			const float distance = glm::length(position - last.Position);
			if (distance > TrailSettings::BreakDistance)
			{
				points.Push(point); // a jump: a new ribbon from here
				return true;
			}
			if (distance < std::max(p.MinDistance, 0.01f))
			{
				return true;
			}
			point.Along = last.Along + distance;
			point.Connected = true;
			points.Push(point);
			return true;
		}
		points.Push(point);
		points.Open = true;
		return true;
	}

	// A trail's points (and its head: where the entity is now, if it moved from its last point) into the frame's, each with
	// its ribbon's sideways half width (from the way the ribbon goes there: between the points before and after it) and
	// its color faded
	static void AddFramePoints(const TrailComponent& trail, const glm::vec3& position, const glm::vec3& up)
	{
		const TrailSettings& p = trail.Settings;
		const TrailPoints& points = trail.Points;
		std::vector<TrailPoint> ribbon;
		ribbon.reserve(points.GetCount() + 1);
		for (uint32_t i = 0; i < points.GetCount(); i++)
		{
			ribbon.push_back(points.Get(i));
		}
		if (points.Open && points.GetCount() > 0)
		{
			const TrailPoint& last = points.Newest();
			const float distance = glm::length(position - last.Position);
			if (distance > 0.005f)
			{
				TrailPoint head = last;
				head.Position = position;
				head.Up = up;
				head.Color = p.Color;
				head.Width = p.Width;
				head.Time = s.Clock;
				head.Along = last.Along + distance;
				head.Connected = true;
				ribbon.push_back(head);
			}
		}
		if (ribbon.size() < 2)
		{
			return;
		}
		ribbon[0].Connected = false; // the oldest left may have been joined to one gone

		Draw draw;
		draw.First = (uint32_t)s.FramePoints.size();
		draw.Count = (uint32_t)ribbon.size();
		draw.Texture = p.Texture;
		draw.TileLength = std::max(p.TileLength, 0.01f);
		const uint32_t capacity = points.GetCapacity();
		const bool full = points.GetCount() == capacity;
		const float fadeCount = std::max(1.0f, 0.1f * (float)capacity); // in a full ring the oldest tenth fades in
		glm::vec3 lastDirection = glm::vec3(0.0f, 0.0f, 1.0f);
		for (size_t i = 0; i < ribbon.size(); i++)
		{
			const TrailPoint& point = ribbon[i];
			const bool hasPrevious = i > 0 && point.Connected;
			const bool hasNext = i + 1 < ribbon.size() && ribbon[i + 1].Connected;
			glm::vec3 direction = (hasNext ? ribbon[i + 1].Position : point.Position) - (hasPrevious ? ribbon[i - 1].Position : point.Position);
			direction -= point.Up * glm::dot(direction, point.Up); // along the surface
			if (glm::length(direction) > 1e-5f)
			{
				lastDirection = glm::normalize(direction);
			}
			glm::vec3 side = glm::cross(point.Up, lastDirection);
			side = glm::length(side) > 1e-5f ? glm::normalize(side) : glm::vec3(1.0f, 0.0f, 0.0f);

			glm::vec4 color = point.Color;
			if (p.Lifetime > 0.0f)
			{
				const float age = (float)(s.Clock - point.Time);
				color.a *= glm::clamp(2.0f * (1.0f - age / p.Lifetime), 0.0f, 1.0f); // full over the first half, then fading
			}
			if (full)
			{
				color.a *= glm::clamp((float)i / fadeCount, 0.0f, 1.0f);
			}

			GPUPoint gpu;
			gpu.PositionConnected = glm::vec4(point.Position + point.Up * TrailSettings::Lift, point.Connected && i > 0 ? 1.0f : 0.0f);
			gpu.SideAlong = glm::vec4(side * (0.5f * point.Width), point.Along);
			gpu.Color = color;
			s.FramePoints.push_back(gpu);
		}
		s.Draws.push_back(std::move(draw));
	}

	void Update(EnvMapVulkanScene& scene, float deltaTime, bool gameRunning, float timeScale, const std::vector<EnvMapVulkanEntityID>& selection,
		uint32_t frameSlot)
	{
		s.FrameStats = Stats();
		s.FramePoints.clear();
		s.Draws.clear();
		s.Clock += (double)(std::max(deltaTime, 0.0f) * std::max(timeScale, 0.0f));

		const std::unordered_set<EnvMapVulkanEntityID> selected(selection.begin(), selection.end());
		scene.Each<TrailComponent>([&](EnvMapVulkanEntityID entity, TrailComponent& trail)
		{
			s.FrameStats.Trails++;
			TrailSettings& p = trail.Settings;
			p.Clamp();
			TrailPoints& points = trail.Points;
			points.SetCapacity(p.MaxPoints);
			if (trail.ClearRequested)
			{
				points.Clear();
				trail.ClearRequested = false;
			}
			// The marks past their lifetime go, oldest first
			while (p.Lifetime > 0.0f && points.GetCount() > 0 && s.Clock - points.Get(0).Time > (double)p.Lifetime)
			{
				points.PopOldest();
			}
			if (points.GetCount() == 0)
			{
				points.Open = false;
			}

			const glm::mat4 world = scene.GetWorldTransform(entity);
			const glm::vec3 position = glm::vec3(world[3]);
			glm::vec3 up = glm::vec3(world[1]);
			up = glm::length(up) > 1e-6f ? glm::normalize(up) : glm::vec3(0.0f, 1.0f, 0.0f);
			const bool emits = p.Emitting && (gameRunning || IsPreviewed(scene, entity, selected));
			if (LeavePoints(trail, position, up, emits))
			{
				s.FrameStats.Emitting++;
			}
			AddFramePoints(trail, position, up);
		});
		s.FrameStats.Points = (uint32_t)s.FramePoints.size();
		if (s.FramePoints.empty())
		{
			return;
		}

		// The frame's points into its buffer (grown when there are more)
		frameSlot %= FramesInFlight;
		Buffer& buffer = s.Points[frameSlot];
		const uint64_t size = s.FramePoints.size() * sizeof(GPUPoint);
		if (buffer.Size < size)
		{
			DestroyBuffer(buffer); // (the old one is freed after the frames in flight that read it)
			CreateBuffer(buffer, std::max<uint64_t>(size * 2, 1024 * sizeof(GPUPoint)));
		}
		memcpy(buffer.Mapped, s.FramePoints.data(), (size_t)size);
	}

	void Record(EnvMapVulkanRHI::DrawState& state, const RHI::FramebufferInfo& target, RHI::BindingSet* frameSet, uint32_t frameSlot)
	{
		if (s.Draws.empty())
		{
			return;
		}
		frameSlot %= FramesInFlight;
		if (!s.Pipeline || !SameTarget(s.PipelineTarget, target))
		{
			CreatePipeline(target); // (the old one is freed after the frames in flight that use it)
		}
		if (!s.Pipeline)
		{
			return;
		}
		// The frame slot's set holds its buffer (made again when the buffer grew)
		RHI::Buffer* points = s.Points[frameSlot].Rhi.Get();
		if (s.SetBuffer[frameSlot] != points || !s.PointSets[frameSlot])
		{
			RHI::BindingSetDesc desc;
			desc.Bindings = { RHI::BindingSetItem::Buffer(0, points) };
			s.PointSets[frameSlot] = RHI::GetDevice()->CreateBindingSet(desc, s.PointLayout.Get());
			s.SetBuffer[frameSlot] = points;
		}

		for (const Draw& draw : s.Draws)
		{
			RHI::BindingSet* textureSet = GetTextureSet(draw.Texture);
			if (!textureSet || !state.Set(s.Pipeline.Get(), { frameSet, s.PointSets[frameSlot].Get(), textureSet }, nullptr, nullptr))
			{
				continue;
			}
			DrawPush push;
			push.Trail = glm::uvec4(draw.First, draw.Texture.empty() ? 0u : 1u, 0u, 0u);
			push.Texture = glm::vec4(draw.TileLength, 0.0f, 0.0f, 0.0f);
			state.CommandList->SetDrawConstants(&push, sizeof(push));
			RHI::DrawArguments args;
			args.VertexCount = (draw.Count - 1) * 6;
			state.CommandList->Draw(args);
			EnvMapVulkanProfiler::CountDraw(2 * (draw.Count - 1));
		}
	}

	bool HasPoints()
	{
		return !s.Draws.empty();
	}

	const Stats& GetStats()
	{
		return s.FrameStats;
	}

	void Shutdown()
	{
		if (!RHI::GetDevice())
		{
			return;
		}
		s = State(); // (the RHI's pipeline, buffers and sets are freed after the frames in flight that use them)
	}
}
