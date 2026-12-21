#include "EnvMapVulkanParticles.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include "EnvMapVulkanBindings.h"
#include "EnvMapVulkanGBuffer.h"
#include "EnvMapVulkanProfiler.h"
#include "EnvMapVulkanRHIPass.h"
#include "EnvMapVulkanScene.h"

#include "Core/Log.h"
#include "Core/ResourceManager.h"
#include "H2M/Platform/Vulkan/VulkanAllocatorH2M.h"
#include "H2M/Platform/Vulkan/VulkanComputePipelineH2M.h"
#include "H2M/Platform/Vulkan/VulkanContextH2M.h"
#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"
#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"
#include "H2M/Platform/Vulkan/VulkanTextureH2M.h"
#include "H2M/Renderer/RendererH2M.h"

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


namespace EnvMapVulkanParticles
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
	constexpr uint32_t FramesInFlight = H2M::VulkanFrameSync::MaxFramesInFlight;
	constexpr uint32_t DrawSet = 1, TextureSet = 2;

	struct Buffer
	{
		RHI::BufferHandle Rhi;
		VkBuffer Handle = VK_NULL_HANDLE;
		void* Mapped = nullptr;
		VkDeviceSize Size = 0;
	};

	// An emitter's slice of the pool and what the CPU knows of it between frames
	struct Slot
	{
		EnvMapVulkanEntityID Entity = NoEntity;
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
		H2M::RefH2M<H2M::Texture2D_H2M> Texture;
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

	struct State
	{
		bool Created = false;
		H2M::RefH2M<H2M::VulkanComputePipelineH2M> UpdatePipeline, SpawnPipeline, LightPipeline;
		std::array<H2M::VulkanShaderH2M::ShaderMaterialDescriptorSet, FramesInFlight> UpdateSets, SpawnSets;
		// The light pass's: set 0 (a copy of the frame's lighting descriptors) and set 1 (the pool, the emitters)
		std::array<H2M::VulkanShaderH2M::ShaderMaterialDescriptorSet, FramesInFlight> LightFrameSets, LightSets;
		std::array<VkDescriptorSet, FramesInFlight> LightFrameCopiedFrom = {}; // the frame set copied, and its update count then
		std::array<uint64_t, FramesInFlight> LightFrameCopiedAt = {};
		// The draws (through the RHI, R3.4): set 1 (the pool, the emitters, the depth), set 2 (the texture)
		RHI::BindingLayoutHandle DrawLayout, TextureLayout;
		RHI::GraphicsPipelineHandle AlphaPipeline, AdditivePipeline;
		RHI::FramebufferInfo PipelineTarget;             // the formats the pipelines were made for
		std::array<DrawSetEntry, FramesInFlight> DrawSets;

		Buffer Pool;                                     // device local
		bool PoolCleared = false;                        // zeroed since it was made (all dead)
		std::array<Buffer, FramesInFlight> Emitters;     // host visible, one per frame in flight
		std::array<bool, FramesInFlight> SetsWritten = {};  // the compute sets point at the current pool and emitter buffers

		std::vector<Slot> Slots;
		std::unordered_map<EnvMapVulkanEntityID, uint32_t> SlotOf;
		uint32_t Capacity = 0;
		std::vector<GPUEmitter> FrameEmitters;  // the slots' (in their order), then this frame's placed bursts
		std::vector<std::pair<uint32_t, uint32_t>> BurstSpawns; // a placed burst's entry in FrameEmitters, and how many it starts
		float DeltaTime = 0.0f; // this frame's, on the particles' clock
		double Clock = 0.0;
		uint32_t Seed = 1;
		bool Warned = false;

		H2M::RefH2M<H2M::Texture2D_H2M> White;
		RHI::BindingSetHandle WhiteSet;
		std::map<std::string, TextureEntry> Textures;

		Stats FrameStats;
	};
	static State s;

	static VkDevice Device()
	{
		return H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
	}

	// A storage buffer: GPU-only (the pool, written by the compute passes), or one the CPU writes through its mapping (the
	// emitters: one per frame slot, so no frame in flight reads the one written)
	static void CreateBuffer(Buffer& buffer, VkDeviceSize size, const char* name, bool hostVisible)
	{
		RHI::BufferDesc desc;
		desc.ByteSize = size;
		desc.IsStorageBuffer = true;
		desc.CpuAccess = hostVisible ? RHI::CpuAccess::Write : RHI::CpuAccess::None;
		desc.DebugName = name;
		buffer.Rhi = RHI::GetDevice()->CreateBuffer(desc);
		buffer.Handle = RHI::Vulkan::GetVkBuffer(buffer.Rhi.Get());
		buffer.Mapped = hostVisible ? RHI::GetDevice()->MapBuffer(buffer.Rhi.Get(), RHI::CpuAccess::Write) : nullptr;
		buffer.Size = size;
	}

	static void DestroyBuffer(Buffer& buffer)
	{
		buffer = Buffer(); // the RHI buffer is freed after the frames in flight that use it
	}

	static void FreeSet(H2M::VulkanShaderH2M::ShaderMaterialDescriptorSet& set)
	{
		if (set.Pool)
		{
			vkDestroyDescriptorPool(Device(), set.Pool, nullptr);
		}
		set = H2M::VulkanShaderH2M::ShaderMaterialDescriptorSet();
	}

	// ---- The pipelines

	static void CreateComputePipelines()
	{
		s.UpdatePipeline = H2M::RefH2M<H2M::VulkanComputePipelineH2M>::Create(H2M::RendererH2M::GetShaderLibrary()->Get("ParticleUpdate"));
		s.SpawnPipeline = H2M::RefH2M<H2M::VulkanComputePipelineH2M>::Create(H2M::RendererH2M::GetShaderLibrary()->Get("ParticleSpawn"));
		s.LightPipeline = H2M::RefH2M<H2M::VulkanComputePipelineH2M>::Create(H2M::RendererH2M::GetShaderLibrary()->Get("ParticleLight"));
		for (uint32_t slot = 0; slot < FramesInFlight; slot++)
		{
			s.UpdateSets[slot] = s.UpdatePipeline->GetShader()->CreateDescriptorSets();
			s.SpawnSets[slot] = s.SpawnPipeline->GetShader()->CreateDescriptorSets();
			s.LightFrameSets[slot] = s.LightPipeline->GetShader()->CreateDescriptorSets(0);
			s.LightSets[slot] = s.LightPipeline->GetShader()->CreateDescriptorSets(1);
		}
		const uint32_t white = 0xFFFFFFFF;
		s.White = H2M::Texture2D_H2M::Create(H2M::ImageFormatH2M::RGBA, 1, 1, &white);
	}

	static bool SameTarget(const RHI::FramebufferInfo& a, const RHI::FramebufferInfo& b)
	{
		return a.ColorFormats == b.ColorFormats && a.DepthFormat == b.DepthFormat && a.SampleCount == b.SampleCount;
	}

	// The draw pipelines, alpha blended and additive: drawn into the scene's color, its depth read-only
	// (EnvMapVulkanRHI::BeginAfterScenePass, as the decals)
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
			if (!EnvMapVulkanRHI::LoadShaders("Particles", desc))
			{
				return nullptr;
			}
			// No vertex buffers: the vertex stage makes the squares from the vertex and instance index
			desc.BindingLayouts = { EnvMapVulkanBindings::GetFrameLayout(), s.DrawLayout, s.TextureLayout, EnvMapVulkanBindings::GetDrawLayout() };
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
			return EnvMapVulkanRHI::CreatePipeline(desc, target, additive ? "Particles (additive)" : "Particles");
		};
		s.AlphaPipeline = create(false); // (the old ones are freed after the frames in flight that use them)
		s.AdditivePipeline = create(true);
	}

	// ---- The emitters' texture sets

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
				s.WhiteSet = makeSet(s.White);
			}
			return s.WhiteSet.Get();
		}
		TextureEntry& entry = s.Textures[path];
		if (!entry.Set && !entry.Failed)
		{
			entry.Texture = ResourceManager::LoadTexture2D_H2M(path, true);
			if (!entry.Texture || !entry.Texture->Loaded() || !entry.Texture.As<H2M::VulkanTexture2D_H2M>()->GetTexture())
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

	// The slices again: a new emitter, one gone, or a changed MaxParticles. The particles alive go (a new pool)
	static void Relayout(const std::vector<std::pair<EnvMapVulkanEntityID, uint32_t>>& emitters)
	{
		std::unordered_map<EnvMapVulkanEntityID, Slot> previous;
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
		if (capacity != s.Capacity || !s.Pool.Handle)
		{
			DestroyBuffer(s.Pool); // (the old one is freed after the frames in flight that read it)
			CreateBuffer(s.Pool, (VkDeviceSize)capacity * sizeof(GPUParticle), "Particle pool", false);
			s.Capacity = capacity;
			s.SetsWritten.fill(false);
		}
		s.PoolCleared = false; // all dead: the slices hold other emitters' particles now
	}

	void Update(EnvMapVulkanScene& scene, float deltaTime, bool gameRunning, float timeScale, const std::vector<EnvMapVulkanEntityID>& selection,
		float rateScale, uint32_t frameSlot)
	{
		s.FrameStats = Stats();
		const float dt = std::max(deltaTime, 0.0f) * std::max(timeScale, 0.0f);
		s.DeltaTime = dt;
		s.Clock += dt;
		s.Seed = s.Seed * 1664525u + 1013904223u;

		// The emitters and their slices, in the order of their IDs (the same layout every frame while nothing changes)
		std::vector<std::pair<EnvMapVulkanEntityID, uint32_t>> emitters;
		scene.Each<ParticleEmitterComponent>([&](EnvMapVulkanEntityID entity, ParticleEmitterComponent& emitter)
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

		const std::unordered_set<EnvMapVulkanEntityID> selected(selection.begin(), selection.end());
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
		const VkDeviceSize size = s.FrameEmitters.size() * sizeof(GPUEmitter);
		if (buffer.Size < size)
		{
			DestroyBuffer(buffer); // (the old one is freed after the frames in flight that read it)
			CreateBuffer(buffer, std::max<VkDeviceSize>(size * 2, 16 * sizeof(GPUEmitter)), "Particle emitters", true);
			s.SetsWritten[frameSlot % FramesInFlight] = false;
		}
		memcpy(buffer.Mapped, s.FrameEmitters.data(), (size_t)size);
	}

	// The frame slot's compute sets: the pool, its emitter buffer
	static void WriteSets(uint32_t frameSlot)
	{
		const VkDescriptorBufferInfo pool = { s.Pool.Handle, 0, VK_WHOLE_SIZE };
		const VkDescriptorBufferInfo emitters = { s.Emitters[frameSlot].Handle, 0, VK_WHOLE_SIZE };
		std::vector<VkWriteDescriptorSet> writes;
		auto addBuffer = [&writes](const H2M::RefH2M<H2M::VulkanShaderH2M>& shader, VkDescriptorSet set, uint32_t setIndex, const char* name, const VkDescriptorBufferInfo* info)
		{
			VkWriteDescriptorSet write = *shader->GetDescriptorSet(name, setIndex);
			write.dstSet = set;
			write.descriptorCount = 1;
			write.pBufferInfo = info;
			writes.push_back(write);
		};
		addBuffer(s.UpdatePipeline->GetShader(), s.UpdateSets[frameSlot].DescriptorSets[0], 0, "ParticlePool", &pool);
		addBuffer(s.UpdatePipeline->GetShader(), s.UpdateSets[frameSlot].DescriptorSets[0], 0, "ParticleEmitters", &emitters);
		addBuffer(s.SpawnPipeline->GetShader(), s.SpawnSets[frameSlot].DescriptorSets[0], 0, "ParticlePool", &pool);
		addBuffer(s.SpawnPipeline->GetShader(), s.SpawnSets[frameSlot].DescriptorSets[0], 0, "ParticleEmitters", &emitters);
		addBuffer(s.LightPipeline->GetShader(), s.LightSets[frameSlot].DescriptorSets[0], 1, "ParticlePool", &pool);
		addBuffer(s.LightPipeline->GetShader(), s.LightSets[frameSlot].DescriptorSets[0], 1, "ParticleEmitters", &emitters);
		vkUpdateDescriptorSets(Device(), (uint32_t)writes.size(), writes.data(), 0, nullptr);
		s.SetsWritten[frameSlot] = true;
	}

	// The frame's lighting descriptors into the light pass's set 0 (its layout is the compute shader's own, so the frame's
	// set can't be bound): the bindings of Include/FrameSet.glslh but the camera's and the samplers' (the set has its own).
	// Again only when a descriptor was written since. Each frame slot has its set, last used by the frame two before, which
	// the GPU has finished: so the copy needs no wait, and goes around the sync shim (its form waits and counts, and the two
	// slots' copies would then set each other off every frame)
	static void CopyFrameSet(VkDescriptorSet frameSet, uint32_t frameSlot)
	{
		const uint64_t updates = H2M::VulkanFrameSync::GetDescriptorUpdateCount();
		if (s.LightFrameCopiedFrom[frameSlot] == frameSet && s.LightFrameCopiedAt[frameSlot] == updates)
		{
			return;
		}
		static constexpr uint32_t bindings[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 22, 23, 24, 25, 26, 27 };
		std::array<VkCopyDescriptorSet, sizeof(bindings) / sizeof(bindings[0])> copies = {};
		for (size_t i = 0; i < copies.size(); i++)
		{
			copies[i].sType = VK_STRUCTURE_TYPE_COPY_DESCRIPTOR_SET;
			copies[i].srcSet = frameSet;
			copies[i].srcBinding = bindings[i];
			copies[i].dstSet = s.LightFrameSets[frameSlot].DescriptorSets[0];
			copies[i].dstBinding = bindings[i];
			copies[i].descriptorCount = 1;
		}
		(vkUpdateDescriptorSets)(Device(), 0, nullptr, (uint32_t)copies.size(), copies.data());
		s.LightFrameCopiedFrom[frameSlot] = frameSet;
		s.LightFrameCopiedAt[frameSlot] = H2M::VulkanFrameSync::GetDescriptorUpdateCount();
	}

	void Record(RHI::CommandList* commandList, VkDescriptorSet frameDescriptor, RHI::BindingSet* frameSet, RHI::Texture* color,
		const EnvMapVulkanGBuffer& gbuffer, const glm::mat4& view, const glm::mat4& projection, uint32_t frameSlot)
	{
		RHI::Texture* depth = gbuffer.GetDepthTexture();
		if (s.Slots.empty() || !gbuffer.IsValid() || !color || !depth || !frameSet)
		{
			return;
		}
		frameSlot %= FramesInFlight;
		if (!s.Created)
		{
			CreateComputePipelines();
			s.Created = true;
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
		if (!s.SetsWritten[frameSlot])
		{
			WriteSets(frameSlot);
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
		bool lit = false;
		for (const GPUEmitter& emitter : s.FrameEmitters)
		{
			lit |= ((uint32_t)(emitter.SizeSoftFlags.w + 0.5f) & FlagLit) != 0;
		}
		if (lit)
		{
			CopyFrameSet(frameDescriptor, frameSlot);
		}
		// The compute passes record Vulkan commands until R4
		const VkCommandBuffer commandBuffer = RHI::Vulkan::GetVkCommandBuffer(commandList);

		EnvMapVulkanProfiler::Scope particlesScope(commandBuffer, "Particles", "The particle emitters' particles: two compute passes move "
			"and age every particle and start the frame's new ones (on the GPU only), a third lights each particle of the lit emitters "
		"once (the sun through its shadow, the sky), then one instanced draw per emitter of camera-facing "
			"squares, blended over the scene, tested against its depth without writing it, and faded where they meet a surface.");

		auto barrier = [commandBuffer](VkPipelineStageFlags sourceStages, VkAccessFlags sourceAccess, VkPipelineStageFlags destinationStages, VkAccessFlags destinationAccess)
		{
			VkMemoryBarrier memoryBarrier = {};
			memoryBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
			memoryBarrier.srcAccessMask = sourceAccess;
			memoryBarrier.dstAccessMask = destinationAccess;
			vkCmdPipelineBarrier(commandBuffer, sourceStages, destinationStages, 0, 1, &memoryBarrier, 0, nullptr, 0, nullptr);
		};
		const VkPipelineStageFlags compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
		const VkAccessFlags readWrite = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;

		// After the last frame's draws read the pool: zeroed where it must be (a new layout, a script's Clear)
		barrier(VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | compute, readWrite, VK_PIPELINE_STAGE_TRANSFER_BIT | compute, VK_ACCESS_TRANSFER_WRITE_BIT | readWrite);
		bool filled = false;
		if (!s.PoolCleared)
		{
			vkCmdFillBuffer(commandBuffer, s.Pool.Handle, 0, VK_WHOLE_SIZE, 0);
			s.PoolCleared = true;
			filled = true;
		}
		for (Slot& slot : s.Slots)
		{
			if (slot.ClearPending)
			{
				vkCmdFillBuffer(commandBuffer, s.Pool.Handle, (VkDeviceSize)slot.First * sizeof(GPUParticle), (VkDeviceSize)slot.Count * sizeof(GPUParticle), 0);
				slot.ClearPending = false;
				filled = true;
			}
		}
		if (filled)
		{
			barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, compute, readWrite);
		}

		// Every particle a frame older, then the new ones
		if (s.DeltaTime > 0.0f)
		{
			UpdatePush push;
			push.DeltaTime = s.DeltaTime;
			push.Count = s.Capacity;
			VkPipelineLayout layout = s.UpdatePipeline->GetVulkanPipelineLayout();
			vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, s.UpdatePipeline->GetVulkanPipeline());
			vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, s.UpdateSets[frameSlot].DescriptorSets.data(), 0, nullptr);
			vkCmdPushConstants(commandBuffer, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(commandBuffer, (s.Capacity + 63) / 64, 1, 1);
			barrier(compute, VK_ACCESS_SHADER_WRITE_BIT, compute, readWrite);
		}
		bool spawned = false;
		for (uint32_t i = 0; i < (uint32_t)s.Slots.size(); i++)
		{
			if (s.Slots[i].Spawn == 0)
			{
				continue;
			}
			if (!spawned)
			{
				vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, s.SpawnPipeline->GetVulkanPipeline());
				vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, s.SpawnPipeline->GetVulkanPipelineLayout(), 0, 1,
					s.SpawnSets[frameSlot].DescriptorSets.data(), 0, nullptr);
				spawned = true;
			}
			SpawnPush push;
			push.DeltaTime = s.DeltaTime;
			push.Emitter = i;
			push.Seed = s.Seed ^ (i * 2654435761u);
			vkCmdPushConstants(commandBuffer, s.SpawnPipeline->GetVulkanPipelineLayout(), VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(commandBuffer, (s.Slots[i].Spawn + 63) / 64, 1, 1);
		}
		// The placed bursts (each its own entry; their particles go to their slots' rings, past the slots' own new ones)
		for (const auto& [entry, count] : s.BurstSpawns)
		{
			if (!spawned)
			{
				vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, s.SpawnPipeline->GetVulkanPipeline());
				vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, s.SpawnPipeline->GetVulkanPipelineLayout(), 0, 1,
					s.SpawnSets[frameSlot].DescriptorSets.data(), 0, nullptr);
				spawned = true;
			}
			SpawnPush push;
			push.DeltaTime = 0.0f; // started now (where the script put them), not spread over the frame
			push.Emitter = entry;
			push.Seed = s.Seed ^ (entry * 2654435761u) ^ 0x9E3779B9u;
			vkCmdPushConstants(commandBuffer, s.SpawnPipeline->GetVulkanPipelineLayout(), VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(commandBuffer, (count + 63) / 64, 1, 1);
		}
		// The light of the lit emitters' particles: the old ones' and the new ones' (after both)
		if (lit)
		{
			barrier(compute, VK_ACCESS_SHADER_WRITE_BIT, compute, readWrite);
			LightPush push;
			push.Count = s.Capacity;
			VkPipelineLayout layout = s.LightPipeline->GetVulkanPipelineLayout();
			const VkDescriptorSet sets[2] = { s.LightFrameSets[frameSlot].DescriptorSets[0], s.LightSets[frameSlot].DescriptorSets[0] };
			vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, s.LightPipeline->GetVulkanPipeline());
			vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 2, sets, 0, nullptr);
			vkCmdPushConstants(commandBuffer, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(commandBuffer, (s.Capacity + 63) / 64, 1, 1);
		}
		barrier(compute | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
			VK_ACCESS_SHADER_READ_BIT);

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
		EnvMapVulkanRHI::BeginAfterScenePass(commandList, color, depth, "Particles");
		const uint32_t width = color->GetDesc().Width, height = color->GetDesc().Height;
		EnvMapVulkanProfiler::CountRenderPass(width, height);
		EnvMapVulkanRHI::DrawState state;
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
			EnvMapVulkanProfiler::CountDraw(2 * slot.Count);
		}
		EnvMapVulkanRHI::EndAfterScenePass(commandList, color);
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
		if (!H2M::VulkanContextH2M::GetCurrentDevice())
		{
			return;
		}
		vkDeviceWaitIdle(Device());
		DestroyBuffer(s.Pool);
		for (Buffer& buffer : s.Emitters)
		{
			DestroyBuffer(buffer);
		}
		for (uint32_t slot = 0; slot < FramesInFlight; slot++)
		{
			FreeSet(s.UpdateSets[slot]);
			FreeSet(s.SpawnSets[slot]);
			FreeSet(s.LightFrameSets[slot]);
			FreeSet(s.LightSets[slot]);
		}
		s = State(); // (the RHI's pipelines and sets are freed after the frames in flight that use them)
	}
}
