#include "Particles.h"

#include "Bindings.h"
#include "GBuffer.h"
#include "Profiler.h"
#include "PassHelpers.h"
#include "Scene/Scene.h"

#include "Core/Log.h"
#include "Core/ResourceManager.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>


namespace Particles
{
	// The std430 layouts of Include/Particles.glslh
	struct GPUParticle
	{
		glm::vec4 PositionAge;
		glm::vec4 VelocityLife;
		glm::vec4 Extra;
		glm::vec4 Light;
	};
	static_assert(sizeof(GPUParticle) == 64, "layout mismatch with Particle in Include/Particles.glslh");

	struct GPUEmitter
	{
		glm::vec4 ColorStart;
		glm::vec4 ColorEnd;
		glm::vec4 AccelerationDrag;
		glm::vec4 SizeSoftFlags;
		glm::vec4 Position;
		glm::vec4 PreviousPosition;
		glm::vec4 AxisCone;
		glm::vec4 VelocityInherit;
		glm::vec4 SpeedLife;
		glm::vec4 SpinRadius;
		glm::uvec4 Slice;
	};
	static_assert(sizeof(GPUEmitter) == 176, "layout mismatch with Emitter in Include/Particles.glslh");

	constexpr uint32_t FlagLit = 1, FlagAdditive = 2, FlagTextured = 4, FlagViewModel = 8;

	// The push constants of ParticleUpdate.glsl, ParticleSpawn.glsl and Particles.glsl
	struct UpdatePush
	{
		float DeltaTime = 0.0f;
		uint32_t Count = 0;
	};
	struct LightPush
	{
		uint32_t Count = 0;
	};
	struct SpawnPush
	{
		float DeltaTime = 0.0f;
		uint32_t Emitter = 0;
		uint32_t Seed = 0;
		uint32_t Padding = 0;
	};
	struct DrawPush
	{
		glm::vec4 CameraRight;
		glm::vec4 CameraUp;
		glm::vec4 CameraForward;
		glm::vec4 DepthParams;
		glm::uvec4 Emitter;
	};
	static_assert(sizeof(DrawPush) == 80, "layout mismatch with ParticleDrawPush in Particles.glsl");

	constexpr uint32_t MaxPoolParticles = 1u << 20; // all emitters together
	constexpr uint32_t FramesInFlight = RHI::MaxFramesInFlight;
	constexpr uint32_t DrawSet = 1, TextureSet = 2;

	struct Buffer
	{
		RHI::BufferHandle Rhi;
		void* Mapped = nullptr;
		size_t Size = 0;
	};

	// An emitter's slice of the pool and what the CPU knows of it between frames
	struct Slot
	{
		EntityID Entity = NoEntity;
		uint32_t First = 0, Count = 0; // its particles in the pool
		uint32_t Head = 0;             // where the ring's next particle goes
		float Pending = 0.0f;          // a part of a particle owed from the last frames (rates don't come in whole numbers)
		glm::vec3 PreviousPosition = glm::vec3(0.0f);
		bool HasPrevious = false;
		std::deque<std::pair<double, uint32_t>> Started; // when particles started end at the latest (the particles' clock), and how many: the count alive
		bool ClearPending = false;     // a script's Clear: the slice zeroed in the next Record
		// This frame's
		uint32_t Spawn = 0;
		glm::vec3 Position = glm::vec3(0.0f);
		float Distance = 0.0f;         // from the camera, for the order they are drawn in
		std::string Texture;
		bool Additive = false;
	};

	struct TextureEntry
	{
		Ref<Texture2D> Texture;
		RHI::BindingSetHandle Set;
		bool Failed = false;
	};

	// A frame slot's draw set (the pool, its emitter buffer, the scene's depth) and what it holds (held: a new texture
	// can't take the place of one gone unseen)
	struct DrawSetEntry
	{
		RHI::BindingSetHandle Set;
		RHI::Buffer* Pool = nullptr;
		RHI::Buffer* Emitters = nullptr;
		RHI::TextureHandle Depth;
	};

	// A frame slot's compute sets (the pool, its emitter buffer): the update's and spawn's set 0, the light pass's set 1
	struct ComputeSetEntry
	{
		RHI::BindingSetHandle Simulate, Light;
		RHI::Buffer* Pool = nullptr;
		RHI::Buffer* Emitters = nullptr;
	};

	struct State
	{
		// The compute passes: the update's and the spawn's set 0 (the pool, the emitters), the light pass's set 1 (the same;
		// its set 0 is the frame set)
		RHI::BindingLayoutHandle SimulateLayout, LightLayout;
		RHI::ComputePipelineHandle UpdatePipeline, SpawnPipeline, LightPipeline;
		std::array<ComputeSetEntry, FramesInFlight> ComputeSets;
		// The draws: set 1 (the pool, the emitters, the depth), set 2 (the texture)
		RHI::BindingLayoutHandle DrawLayout, TextureLayout;
		RHI::GraphicsPipelineHandle AlphaPipeline, AdditivePipeline;
		RHI::FramebufferInfo PipelineTarget;             // the formats the pipelines were made for
		std::array<DrawSetEntry, FramesInFlight> DrawSets;

		Buffer Pool;                                     // device local
		bool PoolCleared = false;                        // zeroed since it was made (all dead)
		std::array<Buffer, FramesInFlight> Emitters;     // host visible, one per frame in flight

		std::vector<Slot> Slots;
		std::unordered_map<EntityID, uint32_t> SlotOf;
		uint32_t Capacity = 0;
		std::vector<GPUEmitter> FrameEmitters;  // the slots' (in their order), then this frame's placed bursts
		std::vector<std::pair<uint32_t, uint32_t>> BurstSpawns; // a placed burst's entry in FrameEmitters, and how many it starts
		float DeltaTime = 0.0f; // this frame's, on the particles' clock
		double Clock = 0.0;
		double LastAlive = 0.0;                 // the clock when a particle was last alive, or the pool new (IsIdle)
		uint32_t Seed = 1;
		bool Warned = false;

		Ref<Texture2D> White;
		RHI::BindingSetHandle WhiteSet;
		std::map<std::string, TextureEntry> Textures;

		Stats FrameStats;
	};
	static State s;

	// A storage buffer: GPU-only (the pool, written by the compute passes), or one the CPU writes through its mapping (the
	// emitters: one per frame slot, so no frame in flight reads the one written)
	static void CreateBuffer(Buffer& buffer, size_t size, const char* name, bool hostVisible)
	{
		RHI::BufferDesc desc;
		desc.ByteSize = size;
		desc.IsStorageBuffer = true;
		desc.CpuAccess = hostVisible ? RHI::CpuAccess::Write : RHI::CpuAccess::None;
		if (!hostVisible)
		{
			desc.InitialState = RHI::ResourceStates::ShaderResource; // between command lists: as the draws read it
			desc.KeepInitialState = true;
		}
		desc.DebugName = name;
		buffer.Rhi = RHI::GetDevice()->CreateBuffer(desc);
		buffer.Mapped = hostVisible ? RHI::GetDevice()->MapBuffer(buffer.Rhi.Get(), RHI::CpuAccess::Write) : nullptr;
		buffer.Size = size;
	}

	// ---- The pipelines

	static bool CreateComputePipelines()
	{
		auto makeLayout = [](uint32_t space)
		{
			RHI::BindingLayoutDesc desc;
			desc.Visibility = RHI::ShaderType::Compute;
			desc.RegisterSpace = space;
			desc.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::StorageBuffer, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 1) };
			return RHI::GetDevice()->CreateBindingLayout(desc);
		};
		s.SimulateLayout = makeLayout(0);
		s.LightLayout = makeLayout(1);
		s.UpdatePipeline = PassHelpers::CreateComputePipeline("ParticleUpdate", { s.SimulateLayout });
		s.SpawnPipeline = PassHelpers::CreateComputePipeline("ParticleSpawn", { s.SimulateLayout });
		s.LightPipeline = PassHelpers::CreateComputePipeline("ParticleLight", { Bindings::GetFrameLayout(), s.LightLayout });
		return s.UpdatePipeline && s.SpawnPipeline && s.LightPipeline;
	}

	static bool SameTarget(const RHI::FramebufferInfo& a, const RHI::FramebufferInfo& b)
	{
		return a.ColorFormats == b.ColorFormats && a.DepthFormat == b.DepthFormat && a.SampleCount == b.SampleCount;
	}

	// The draw pipelines, alpha blended and additive: drawn into the scene's color, its depth read-only
	// (PassHelpers::BeginAfterScenePass, as the decals)
	static void CreateDrawPipelines(const RHI::FramebufferInfo& target)
	{
		RHI::Device* device = RHI::GetDevice();
		// Set 0 (declared as the PBR shaders do: the per-frame set fits), set 1 (the pool, the emitters, the depth), set 2
		// (the texture), and the draw constants of both stages
		if (!s.DrawLayout)
		{
			RHI::BindingLayoutDesc draw;
			draw.Visibility = RHI::ShaderType::All;
			draw.RegisterSpace = DrawSet;
			draw.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 1),
				RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 2) };
			s.DrawLayout = device->CreateBindingLayout(draw);
			RHI::BindingLayoutDesc texture;
			texture.Visibility = RHI::ShaderType::All;
			texture.RegisterSpace = TextureSet;
			texture.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0) };
			s.TextureLayout = device->CreateBindingLayout(texture);
		}
		s.PipelineTarget = target;
		auto create = [&target](bool additive) -> RHI::GraphicsPipelineHandle
		{
			RHI::GraphicsPipelineDesc desc;
			if (!PassHelpers::LoadShaders("Particles", desc))
			{
				return nullptr;
			}
			// No vertex buffers: the vertex stage makes the squares from the vertex and instance index
			desc.BindingLayouts = { Bindings::GetFrameLayout(), s.DrawLayout, s.TextureLayout, Bindings::GetDrawLayout() };
			RHI::RenderState& state = desc.RenderState;
			state.RasterState.CullMode = RHI::RasterCullMode::None;
			state.RasterState.FrontCounterClockwise = true;
			// Hidden behind the scene's surfaces, but not hiding each other: the depth is tested, never written
			state.DepthStencilState.DepthTestEnable = true;
			state.DepthStencilState.DepthWriteEnable = false;
			state.DepthStencilState.DepthFunc = RHI::ComparisonFunc::LessOrEqual;
			// Alpha: over the scene by the particle's alpha; additive: added (the shader multiplies by the alpha). The scene's
			// alpha stays
			RHI::BlendState::RenderTarget& blend = state.BlendState.Targets[0];
			blend.BlendEnable = true;
			blend.SrcBlend = additive ? RHI::BlendFactor::One : RHI::BlendFactor::SrcAlpha;
			blend.DestBlend = additive ? RHI::BlendFactor::One : RHI::BlendFactor::InvSrcAlpha;
			blend.BlendOp = RHI::BlendOp::Add;
			blend.SrcBlendAlpha = RHI::BlendFactor::Zero;
			blend.DestBlendAlpha = RHI::BlendFactor::One;
			blend.BlendOpAlpha = RHI::BlendOp::Add;
			blend.ColorWriteMask = RHI::ColorMask::Red | RHI::ColorMask::Green | RHI::ColorMask::Blue;
			return PassHelpers::CreatePipeline(desc, target, additive ? "Particles (additive)" : "Particles");
		};
		s.AlphaPipeline = create(false); // (the old ones are freed after the frames in flight that use them)
		s.AdditivePipeline = create(true);
	}

	// ---- The emitters' texture sets

	static RHI::BindingSet* GetTextureSet(const std::string& path)
	{
		auto makeSet = [](const Ref<Texture2D>& texture)
		{
			RHI::BindingSetDesc desc;
			desc.Bindings = { RHI::BindingSetItem::Texture(0, texture->GetRHITexture()) };
			return RHI::GetDevice()->CreateBindingSet(desc, s.TextureLayout.Get());
		};
		if (path.empty())
		{
			if (!s.WhiteSet)
			{
				const uint32_t white = 0xFFFFFFFF;
				s.White = Texture2D::Create(ImageFormat::RGBA, 1, 1, &white);
				s.WhiteSet = makeSet(s.White);
			}
			return s.WhiteSet.Get();
		}
		TextureEntry& entry = s.Textures[path];
		if (!entry.Set && !entry.Failed)
		{
			entry.Texture = ResourceManager::LoadTexture2D(path, true);
			if (!entry.Texture || !entry.Texture->Loaded() || !entry.Texture->GetRHITexture())
			{
				Log::GetLogger()->error("Particles: can't read the texture '{}' (a round puff instead)", path);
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

	static bool IsPreviewed(const Scene& scene, EntityID entity, const std::unordered_set<EntityID>& selected)
	{
		for (EntityID e = entity; e != NoEntity; e = scene.GetParent(e))
		{
			if (selected.count(e))
			{
				return true;
			}
		}
		return false;
	}

	// The slices again: a new emitter, one gone, or a changed MaxParticles. The particles alive go (a new pool)
	static void Relayout(const std::vector<std::pair<EntityID, uint32_t>>& emitters)
	{
		std::unordered_map<EntityID, Slot> previous;
		for (Slot& slot : s.Slots)
		{
			previous[slot.Entity] = std::move(slot);
		}
		s.Slots.clear();
		s.SlotOf.clear();
		uint32_t first = 0;
		for (const auto& [entity, count] : emitters)
		{
			Slot slot;
			if (auto it = previous.find(entity); it != previous.end())
			{
				slot = std::move(it->second);
			}
			slot.Entity = entity;
			slot.First = first;
			slot.Count = std::min(count, MaxPoolParticles - first);
			if (slot.Count < count && !s.Warned)
			{
				Log::GetLogger()->warn("Particles: more than {} particles in the scene's emitters: the last ones get fewer", MaxPoolParticles);
				s.Warned = true;
			}
			slot.Head = 0;
			slot.Started.clear();
			slot.ClearPending = false;
			first += slot.Count;
			s.SlotOf[entity] = (uint32_t)s.Slots.size();
			s.Slots.push_back(std::move(slot));
		}

		const uint32_t capacity = std::max(first, 1u);
		if (capacity != s.Capacity || !s.Pool.Rhi)
		{
			// (the old one is freed after the frames in flight that read it)
			CreateBuffer(s.Pool, (size_t)capacity * sizeof(GPUParticle), "Particle pool", false);
			s.Capacity = capacity;
		}
		s.PoolCleared = false; // all dead: the slices hold other emitters' particles now
	}

	void Update(Scene& scene, float deltaTime, bool gameRunning, float timeScale, const std::vector<EntityID>& selection,
		float rateScale, uint32_t frameSlot)
	{
		s.FrameStats = Stats();
		const float dt = std::max(deltaTime, 0.0f) * std::max(timeScale, 0.0f);
		s.DeltaTime = dt;
		s.Clock += dt;
		s.Seed = s.Seed * 1664525u + 1013904223u;

		// The emitters and their slices, in the order of their IDs (the same layout every frame while nothing changes)
		std::vector<std::pair<EntityID, uint32_t>> emitters;
		scene.Each<ParticleEmitterComponent>([&](EntityID entity, ParticleEmitterComponent& emitter)
		{
			const uint32_t count = (uint32_t)std::ceil((float)std::min(emitter.Settings.MaxParticles, ParticleEmitterSettings::MaxParticlesLimit) *
				glm::clamp(rateScale, 0.0f, 1.0f));
			emitters.emplace_back(entity, std::max(count, 1u));
		});
		std::sort(emitters.begin(), emitters.end());
		bool same = emitters.size() == s.Slots.size();
		for (size_t i = 0; same && i < emitters.size(); i++)
		{
			same = s.Slots[i].Entity == emitters[i].first && s.Slots[i].Count == std::min(emitters[i].second, MaxPoolParticles - s.Slots[i].First);
		}
		if (!same)
		{
			if (emitters.empty())
			{
				s.Slots.clear();
				s.SlotOf.clear();
			}
			else
			{
				Relayout(emitters);
			}
		}
		s.FrameStats.Emitters = (uint32_t)s.Slots.size();
		s.FrameStats.Capacity = s.Slots.empty() ? 0 : s.Capacity;
		if (s.Slots.empty())
		{
			return;
		}

		const std::unordered_set<EntityID> selected(selection.begin(), selection.end());
		s.FrameEmitters.resize(s.Slots.size());
		s.BurstSpawns.clear();
		for (uint32_t i = 0; i < (uint32_t)s.Slots.size(); i++)
		{
			Slot& slot = s.Slots[i];
			ParticleEmitterComponent& component = scene.Get<ParticleEmitterComponent>(slot.Entity);
			const ParticleEmitterSettings& p = component.Settings;
			const glm::mat4 world = scene.GetWorldTransform(slot.Entity);
			const glm::vec3 position = glm::vec3(world[3]);
			const glm::vec3 previous = slot.HasPrevious ? slot.PreviousPosition : position;
			glm::vec3 axis = glm::vec3(world[1]);
			axis = glm::length(axis) > 1e-6f ? glm::normalize(axis) : glm::vec3(0.0f, 1.0f, 0.0f);

			// How many start: the rate, the way it moved, a script's burst. A preview: the selected ones only
			const bool emits = gameRunning || IsPreviewed(scene, slot.Entity, selected);
			float count = 0.0f;
			if (emits && p.Emitting && dt > 0.0f)
			{
				count = (std::max(p.Rate, 0.0f) * dt + std::max(p.RatePerMeter, 0.0f) * glm::length(position - previous)) * glm::clamp(rateScale, 0.0f, 1.0f);
			}
			count += slot.Pending;
			uint32_t spawn = (uint32_t)count;
			slot.Pending = (emits && p.Emitting) ? count - (float)spawn : 0.0f;
			if (component.Burst > 0)
			{
				spawn += component.Burst;
				component.Burst = 0;
			}
			if (component.ClearRequested)
			{
				slot.ClearPending = true;
				slot.Started.clear();
				component.ClearRequested = false;
			}
			spawn = std::min(spawn, slot.Count);
			// Emitting: on with a rate (a slow rate starts nothing in most frames), or a burst now
			if ((emits && p.Emitting && (p.Rate > 0.0f || p.RatePerMeter > 0.0f)) || spawn > 0)
			{
				s.FrameStats.Emitting++;
			}
			if (spawn > 0)
			{
				s.FrameStats.Started += spawn;
				slot.Started.emplace_back(s.Clock + std::max(p.LifetimeMin, p.LifetimeMax), spawn);
			}
			// A script's bursts from places of their own (they start below, as entries of their own)
			for (const ParticleBurst& burst : component.PlacedBursts)
			{
				const uint32_t count = std::min(burst.Count, slot.Count);
				if (count > 0)
				{
					s.FrameStats.Started += count;
					slot.Started.emplace_back(s.Clock + (burst.Lifetime > 0.0f ? burst.Lifetime : std::max(p.LifetimeMin, p.LifetimeMax)), count);
				}
			}
			// The count alive: those started that may not have ended yet (an upper bound), at most the slice
			slot.Started.erase(std::remove_if(slot.Started.begin(), slot.Started.end(),
				[](const std::pair<double, uint32_t>& started) { return started.first < s.Clock; }), slot.Started.end());
			uint32_t alive = 0;
			for (const auto& started : slot.Started)
			{
				alive += started.second;
			}
			s.FrameStats.Alive += std::min(alive, slot.Count);
			s.LastAlive = alive > 0 ? s.Clock : s.LastAlive;

			GPUEmitter& gpu = s.FrameEmitters[i];
			const ParticleEmitterSettings::BlendMode blend = p.Blend;
			uint32_t flags = (p.Lit ? FlagLit : 0) | (blend == ParticleEmitterSettings::BlendMode::Additive ? FlagAdditive : 0) |
				(p.Texture.empty() ? 0 : FlagTextured) | (p.ViewModel ? FlagViewModel : 0);
			gpu.ColorStart = p.ColorStart;
			gpu.ColorEnd = p.ColorEnd;
			gpu.AccelerationDrag = glm::vec4(p.Acceleration, std::max(p.Drag, 0.0f));
			gpu.SizeSoftFlags = glm::vec4(std::max(p.SizeStart, 0.0f), std::max(p.SizeEnd, 0.0f), std::max(p.SoftDistance, 0.0f), (float)flags);
			gpu.Position = glm::vec4(position, 0.0f);
			gpu.PreviousPosition = glm::vec4(previous, 0.0f);
			gpu.AxisCone = glm::vec4(axis, std::cos(glm::radians(glm::clamp(p.ConeAngle, 0.0f, 180.0f))));
			gpu.VelocityInherit = glm::vec4(dt > 0.0f ? (position - previous) / dt : glm::vec3(0.0f), p.InheritVelocity);
			gpu.SpeedLife = glm::vec4(p.SpeedMin, std::max(p.SpeedMax, p.SpeedMin), std::max(p.LifetimeMin, 0.001f), std::max(p.LifetimeMax, p.LifetimeMin));
			gpu.SpinRadius = glm::vec4(glm::radians(std::max(p.SpinSpeed, 0.0f)), std::max(p.StartRadius, 0.0f), (float)i, std::max(p.Stretch, 0.0f));
			gpu.Slice = glm::uvec4(slot.First, slot.Count, slot.Head, spawn);

			slot.Head = (slot.Head + spawn) % std::max(slot.Count, 1u);
			slot.Spawn = spawn;

			// The placed bursts: each an entry after the slots' with the emitter's settings and its own place, direction,
			// speed and lifetime, starting particles in the slot's ring. They belong to the slot (SpinRadius.z: its draw, its
			// acceleration and drag)
			const GPUEmitter own = gpu; // (a reference into FrameEmitters, which grows below)
			for (const ParticleBurst& burst : component.PlacedBursts)
			{
				const uint32_t count = std::min(burst.Count, slot.Count);
				if (count == 0)
				{
					continue;
				}
				GPUEmitter placed = own;
				placed.Position = glm::vec4(burst.Position, 0.0f);
				placed.PreviousPosition = placed.Position;
				placed.AxisCone = glm::vec4(burst.Direction, own.AxisCone.w);
				placed.VelocityInherit = glm::vec4(0.0f);
				if (burst.Speed > 0.0f)
				{
					placed.SpeedLife.x = placed.SpeedLife.y = burst.Speed;
				}
				if (burst.Lifetime > 0.0f)
				{
					placed.SpeedLife.z = placed.SpeedLife.w = burst.Lifetime;
				}
				placed.Slice = glm::uvec4(slot.First, slot.Count, slot.Head, count);
				slot.Head = (slot.Head + count) % std::max(slot.Count, 1u);
				s.BurstSpawns.emplace_back((uint32_t)s.FrameEmitters.size(), count);
				s.FrameEmitters.push_back(placed);
			}
			component.PlacedBursts.clear();
			slot.Position = position;
			slot.Texture = p.Texture;
			slot.Additive = blend == ParticleEmitterSettings::BlendMode::Additive;
			slot.PreviousPosition = position;
			slot.HasPrevious = true;
		}

		// This frame's emitters into its buffer (grown when there are more)
		Buffer& buffer = s.Emitters[frameSlot % FramesInFlight];
		const size_t size = s.FrameEmitters.size() * sizeof(GPUEmitter);
		if (buffer.Size < size)
		{
			// (the old one is freed after the frames in flight that read it)
			CreateBuffer(buffer, std::max<size_t>(size * 2, 16 * sizeof(GPUEmitter)), "Particle emitters", true);
		}
		memcpy(buffer.Mapped, s.FrameEmitters.data(), size);
	}

	// The frame slot's compute sets (made again when the pool or its emitter buffer is new). False: not made
	static bool UpdateComputeSets(uint32_t frameSlot)
	{
		ComputeSetEntry& entry = s.ComputeSets[frameSlot];
		RHI::Buffer* pool = s.Pool.Rhi.Get();
		RHI::Buffer* emitters = s.Emitters[frameSlot].Rhi.Get();
		if (!entry.Simulate || !entry.Light || entry.Pool != pool || entry.Emitters != emitters)
		{
			RHI::BindingSetDesc desc;
			desc.Bindings = { RHI::BindingSetItem::StorageBuffer(0, pool), RHI::BindingSetItem::Buffer(1, emitters) };
			entry.Simulate = RHI::GetDevice()->CreateBindingSet(desc, s.SimulateLayout.Get());
			entry.Light = RHI::GetDevice()->CreateBindingSet(desc, s.LightLayout.Get());
			entry.Pool = pool;
			entry.Emitters = emitters;
		}
		return entry.Simulate && entry.Light;
	}

	// The compute passes: the pool zeroed where it must be, every particle a frame older, the new ones started, the lit ones
	// lit. The pool's state (Storage in each SetComputeState) puts a barrier between them
	static void RecordCompute(RHI::CommandList* commandList, RHI::BindingSet* frameSet, uint32_t frameSlot, bool lit)
	{
		RHI::Buffer* pool = s.Pool.Rhi.Get();
		// All dead: a new layout, a script's Clear
		if (!s.PoolCleared)
		{
			commandList->ClearBufferUInt(pool, 0);
			s.PoolCleared = true;
		}
		for (Slot& slot : s.Slots)
		{
			if (slot.ClearPending)
			{
				commandList->ClearBufferUInt(pool, 0, RHI::BufferRange((uint64_t)slot.First * sizeof(GPUParticle), (uint64_t)slot.Count * sizeof(GPUParticle)));
				slot.ClearPending = false;
			}
		}

		commandList->ClearState(); // (nothing kept from the pass before)
		const ComputeSetEntry& sets = s.ComputeSets[frameSlot];
		auto setState = [commandList](RHI::ComputePipeline* pipeline, const std::vector<RHI::BindingSet*>& bindings)
		{
			RHI::ComputeState state;
			state.Pipeline = pipeline;
			state.Bindings = bindings;
			commandList->SetComputeState(state);
		};

		// Every particle a frame older, then the new ones
		if (s.DeltaTime > 0.0f)
		{
			UpdatePush push;
			push.DeltaTime = s.DeltaTime;
			push.Count = s.Capacity;
			setState(s.UpdatePipeline.Get(), { sets.Simulate.Get() });
			commandList->SetDrawConstants(push);
			commandList->Dispatch((s.Capacity + 63) / 64);
		}
		// (no barrier between the emitters' dispatches: each starts particles in its own slot)
		bool spawning = false;
		auto spawn = [&](uint32_t emitter, uint32_t count, float deltaTime, uint32_t seed)
		{
			if (!spawning)
			{
				setState(s.SpawnPipeline.Get(), { sets.Simulate.Get() });
				spawning = true;
			}
			SpawnPush push;
			push.DeltaTime = deltaTime;
			push.Emitter = emitter;
			push.Seed = seed;
			commandList->SetDrawConstants(push);
			commandList->Dispatch((count + 63) / 64);
		};
		for (uint32_t i = 0; i < (uint32_t)s.Slots.size(); i++)
		{
			if (s.Slots[i].Spawn > 0)
			{
				spawn(i, s.Slots[i].Spawn, s.DeltaTime, s.Seed ^ (i * 2654435761u));
			}
		}
		// The placed bursts (each its own entry; their particles go to their slots' rings, past the slots' own new ones):
		// started now (where the script put them), not spread over the frame
		for (const auto& [entry, count] : s.BurstSpawns)
		{
			spawning = false; // (the state set again puts a barrier: with many new particles a slot's ring wraps onto the ones just started)
			spawn(entry, count, 0.0f, s.Seed ^ (entry * 2654435761u) ^ 0x9E3779B9u);
		}
		// The light of the lit emitters' particles: the old ones' and the new ones' (after both)
		if (lit)
		{
			LightPush push;
			push.Count = s.Capacity;
			setState(s.LightPipeline.Get(), { frameSet, sets.Light.Get() });
			commandList->SetDrawConstants(push);
			commandList->Dispatch((s.Capacity + 63) / 64);
		}
	}

	// No particle alive for a while of the particles' clock: nothing to move, light or draw until one starts. (A while: the
	// count alive is the CPU's; the GPU's particles have aged past their ends by then, so none is left half alive)
	static bool IsIdle()
	{
		constexpr double IdleSeconds = 0.25;
		return s.PoolCleared && s.Clock - s.DeltaTime - s.LastAlive > IdleSeconds;
	}

	void Record(RHI::CommandList* commandList, RHI::BindingSet* frameSet, RHI::Texture* color,
		const GBuffer& gbuffer, const glm::mat4& view, const glm::mat4& projection, uint32_t frameSlot)
	{
		RHI::Texture* depth = gbuffer.GetDepthTexture();
		if (s.Slots.empty() || !gbuffer.IsValid() || !color || !depth || !frameSet)
		{
			return;
		}
		frameSlot %= FramesInFlight;
		if (!s.LightPipeline && !CreateComputePipelines())
		{
			return;
		}
		RHI::FramebufferInfo target;
		target.ColorFormats = { color->GetDesc().Format };
		target.DepthFormat = depth->GetDesc().Format;
		if (!s.AlphaPipeline || !SameTarget(s.PipelineTarget, target))
		{
			CreateDrawPipelines(target);
		}
		if (!s.AlphaPipeline || !s.AdditivePipeline)
		{
			return;
		}
		if (!UpdateComputeSets(frameSlot))
		{
			return;
		}
		// The frame slot's draw set (made again when the pool, its emitter buffer or the depth is new)
		DrawSetEntry& drawSet = s.DrawSets[frameSlot];
		RHI::Buffer* pool = s.Pool.Rhi.Get();
		RHI::Buffer* emitters = s.Emitters[frameSlot].Rhi.Get();
		if (!drawSet.Set || drawSet.Pool != pool || drawSet.Emitters != emitters || drawSet.Depth.Get() != depth)
		{
			RHI::BindingSetDesc desc;
			desc.Bindings = { RHI::BindingSetItem::Buffer(0, pool), RHI::BindingSetItem::Buffer(1, emitters), RHI::BindingSetItem::Texture(2, depth) };
			drawSet.Set = RHI::GetDevice()->CreateBindingSet(desc, s.DrawLayout.Get());
			drawSet.Pool = pool;
			drawSet.Emitters = emitters;
			drawSet.Depth = depth;
		}
		if (!drawSet.Set)
		{
			return;
		}
		if (IsIdle())
		{
			return; // (the pipelines and sets above are made all the same: the first burst doesn't wait for them)
		}
		bool lit = false;
		for (const GPUEmitter& emitter : s.FrameEmitters)
		{
			lit |= ((uint32_t)(emitter.SizeSoftFlags.w + 0.5f) & FlagLit) != 0;
		}

		Profiler::Scope particlesScope(commandList, "Particles", "The particle emitters' particles: two compute passes move "
			"and age every particle and start the frame's new ones (on the GPU only), a third lights each particle of the lit emitters "
			"once (the sun through its shadow, the sky), then one instanced draw per emitter of camera-facing "
			"squares, blended over the scene, tested against its depth without writing it, and faded where they meet a surface.");

		RecordCompute(commandList, frameSet, frameSlot, lit);

		// The draws: the emitters far to near
		const glm::mat4 cameraWorld = glm::inverse(view);
		const glm::vec3 cameraPosition = glm::vec3(cameraWorld[3]);
		std::vector<uint32_t> order;
		for (uint32_t i = 0; i < (uint32_t)s.Slots.size(); i++)
		{
			s.Slots[i].Distance = glm::length(s.Slots[i].Position - cameraPosition);
			order.push_back(i);
		}
		std::sort(order.begin(), order.end(), [](uint32_t a, uint32_t b) { return s.Slots[a].Distance > s.Slots[b].Distance; });

		commandList->SetResourceStatesForBindingSet(drawSet.Set.Get());
		PassHelpers::BeginAfterScenePass(commandList, color, depth, "Particles");
		const uint32_t width = color->GetDesc().Width, height = color->GetDesc().Height;
		Profiler::CountRenderPass(width, height);
		PassHelpers::DrawState state;
		state.CommandList = commandList;
		state.Reset(width, height);

		DrawPush push;
		push.CameraRight = glm::vec4(view[0][0], view[1][0], view[2][0], 0.0f);
		push.CameraUp = glm::vec4(view[0][1], view[1][1], view[2][1], 0.0f);
		push.CameraForward = glm::vec4(-view[0][2], -view[1][2], -view[2][2], 0.0f);
		push.DepthParams = glm::vec4(projection[2][2], projection[3][2], projection[2][3], 0.0f);
		for (uint32_t i : order)
		{
			const Slot& slot = s.Slots[i];
			if (slot.Started.empty() && slot.Spawn == 0)
			{
				continue; // nothing alive in it
			}
			RHI::GraphicsPipeline* pipeline = slot.Additive ? s.AdditivePipeline.Get() : s.AlphaPipeline.Get();
			RHI::BindingSet* textureSet = GetTextureSet(slot.Texture);
			if (!textureSet || !state.Set(pipeline, { frameSet, drawSet.Set.Get(), textureSet }, nullptr, nullptr))
			{
				continue;
			}
			push.Emitter = glm::uvec4(i, 0, 0, 0);
			commandList->SetDrawConstants(&push, sizeof(push));
			RHI::DrawArguments args;
			args.VertexCount = 6;
			args.InstanceCount = slot.Count;
			args.StartInstanceLocation = slot.First;
			commandList->Draw(args);
			Profiler::CountDraw(2 * slot.Count);
		}
		PassHelpers::EndAfterScenePass(commandList, color);
	}

	bool HasEmitters()
	{
		return !s.Slots.empty();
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
		s = State(); // (the RHI's pipelines, buffers and sets are freed after the frames in flight that use them)
	}
}
