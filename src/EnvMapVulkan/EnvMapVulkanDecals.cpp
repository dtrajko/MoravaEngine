#include "EnvMapVulkanDecals.h"

#include "EnvMapVulkanBindings.h"
#include "EnvMapVulkanGBuffer.h"
#include "EnvMapVulkanProfiler.h"
#include "EnvMapVulkanRHIPass.h"
#include "EnvMapVulkanScene.h"

#include "Core/Log.h"
#include "Core/ResourceManager.h"
#include "H2M/Platform/Vulkan/VulkanFrameSyncH2M.h"
#include "H2M/Platform/Vulkan/VulkanTextureH2M.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <string>
#include <vector>


namespace EnvMapVulkanDecals
{
	// The std430 layout of Decal in Decals.glsl
	struct GPUDecal
	{
		glm::mat4 World;
		glm::mat4 Inverse;
		glm::vec4 Color;
		glm::vec4 Params;
	};
	static_assert(sizeof(GPUDecal) == 160, "layout mismatch with Decal in Decals.glsl");

	// The push constants of Decals.glsl
	struct DrawPush
	{
		glm::mat4 InverseViewProjection;
		glm::vec4 ViewSize;
	};
	static_assert(sizeof(DrawPush) == 80, "layout mismatch with DecalDrawPush in Decals.glsl");

	constexpr uint32_t FramesInFlight = H2M::VulkanFrameSync::MaxFramesInFlight;
	constexpr uint32_t DrawSet = 1, TextureSet = 2;

	// A storage buffer the CPU writes through its mapping (one per frame slot: no frame in flight reads the one written)
	struct Buffer
	{
		RHI::BufferHandle Rhi;
		void* Mapped = nullptr;
		size_t Size = 0;
	};

	struct TextureEntry
	{
		H2M::RefH2M<H2M::Texture2D_H2M> Texture;
		RHI::BindingSetHandle Set;
		bool Failed = false;
	};

	using BlendMode = DecalSettings::BlendMode;

	// A run of the frame's decals with one blend and one texture: one instanced draw
	struct Group
	{
		BlendMode Blend = BlendMode::Darken;
		std::string Texture;
		uint32_t First = 0, Count = 0;
	};

	// A frame slot's set (its decals, the scene's depth and normals) and what it holds (held: a new texture can't take the
	// place of one gone unseen)
	struct DrawSetEntry
	{
		RHI::BindingSetHandle Set;
		RHI::Buffer* Decals = nullptr;
		RHI::TextureHandle Depth, Normals;
	};

	struct State
	{
		RHI::BindingLayoutHandle DrawLayout, TextureLayout;
		RHI::GraphicsPipelineHandle DarkenPipeline, PaintPipeline;
		RHI::FramebufferInfo PipelineTarget;           // the formats the pipelines were made for

		std::array<Buffer, FramesInFlight> Instances;  // host visible, one per frame in flight
		std::array<DrawSetEntry, FramesInFlight> Sets;

		std::vector<GPUDecal> FrameDecals;
		std::vector<Group> FrameGroups;

		H2M::RefH2M<H2M::Texture2D_H2M> White;
		RHI::BindingSetHandle WhiteSet;
		std::map<std::string, TextureEntry> Textures;

		Stats FrameStats;
	};
	static State s;

	static void CreateBuffer(Buffer& buffer, size_t size)
	{
		RHI::BufferDesc desc;
		desc.ByteSize = size;
		desc.IsStorageBuffer = true;
		desc.CpuAccess = RHI::CpuAccess::Write;
		desc.DebugName = "Decals";
		buffer.Rhi = RHI::GetDevice()->CreateBuffer(desc);
		buffer.Mapped = RHI::GetDevice()->MapBuffer(buffer.Rhi.Get(), RHI::CpuAccess::Write);
		buffer.Size = size;
	}

	// ---- The pipelines

	static bool SameTarget(const RHI::FramebufferInfo& a, const RHI::FramebufferInfo& b)
	{
		return a.ColorFormats == b.ColorFormats && a.DepthFormat == b.DepthFormat && a.SampleCount == b.SampleCount;
	}

	// Drawn into the scene's color, its depth read-only (EnvMapVulkanRHI::BeginAfterScenePass, as the particles). The two
	// blends: the same shaders, the way the color goes into the scene's
	static void CreatePipelines(const RHI::FramebufferInfo& target)
	{
		RHI::Device* device = RHI::GetDevice();
		// Set 0 (declared as the PBR shaders do: the per-frame set fits), set 1 (the decals, the depth, the normals), set 2
		// (the texture), and the draw constants
		if (!s.DrawLayout)
		{
			RHI::BindingLayoutDesc draw;
			draw.Visibility = RHI::ShaderType::All;
			draw.RegisterSpace = DrawSet;
			draw.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 1),
				RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 2) };
			s.DrawLayout = device->CreateBindingLayout(draw);
			RHI::BindingLayoutDesc texture;
			texture.Visibility = RHI::ShaderType::All;
			texture.RegisterSpace = TextureSet;
			texture.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0) };
			s.TextureLayout = device->CreateBindingLayout(texture);
		}

		RHI::GraphicsPipelineDesc desc;
		s.PipelineTarget = target;
		if (!EnvMapVulkanRHI::LoadShaders("Decals", desc))
		{
			s.DarkenPipeline = nullptr;
			s.PaintPipeline = nullptr;
			return;
		}
		// No vertex buffers: the vertex stage makes the boxes from the vertex and instance index
		desc.BindingLayouts = { EnvMapVulkanBindings::GetFrameLayout(), s.DrawLayout, s.TextureLayout, EnvMapVulkanBindings::GetDrawLayout() };
		RHI::RenderState& state = desc.RenderState;
		// Both sides: the shader keeps the back faces (each pixel of the box once, also with the camera inside it)
		state.RasterState.CullMode = RHI::RasterCullMode::None;
		state.RasterState.FrontCounterClockwise = true;
		// No depth test: the shader reads the surface behind the box's back face itself
		state.DepthStencilState.DepthTestEnable = false;
		state.DepthStencilState.DepthWriteEnable = false;
		// Darken: multiplied into the scene's color (the scene's alpha stays)
		RHI::BlendState::RenderTarget& blend = state.BlendState.Targets[0];
		blend.BlendEnable = true;
		blend.SrcBlend = RHI::BlendFactor::DstColor;
		blend.DestBlend = RHI::BlendFactor::Zero;
		blend.BlendOp = RHI::BlendOp::Add;
		blend.SrcBlendAlpha = RHI::BlendFactor::Zero;
		blend.DestBlendAlpha = RHI::BlendFactor::One;
		blend.BlendOpAlpha = RHI::BlendOp::Add;
		blend.ColorWriteMask = RHI::ColorMask::Red | RHI::ColorMask::Green | RHI::ColorMask::Blue;
		s.DarkenPipeline = EnvMapVulkanRHI::CreatePipeline(desc, target, "Decals");
		// Paint: over the scene's color by the decal's alpha
		blend.SrcBlend = RHI::BlendFactor::SrcAlpha;
		blend.DestBlend = RHI::BlendFactor::InvSrcAlpha;
		s.PaintPipeline = EnvMapVulkanRHI::CreatePipeline(desc, target, "Decals (paint)");
	}

	// ---- The textures' sets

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
			if (!entry.Texture || !entry.Texture->Loaded() || !entry.Texture.As<H2M::VulkanTexture2D_H2M>()->GetTexture())
			{
				Log::GetLogger()->error("Decals: can't read the texture '{}' (a soft spot instead)", path);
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

	void Update(EnvMapVulkanScene& scene, uint32_t frameSlot)
	{
		s.FrameStats = Stats();
		s.FrameDecals.clear();
		s.FrameGroups.clear();

		// The decals with their blends and textures: the painted ones first (the holes and stains mark them), grouped by
		// texture
		struct Item
		{
			BlendMode Blend;
			const std::string* Texture;
			GPUDecal Decal;
		};
		std::vector<Item> items;
		auto add = [&items](const DecalSettings& settings, const glm::mat4& world, const glm::vec4& color)
		{
			if (color.a <= 0.0f || std::abs(glm::determinant(glm::mat3(world))) < 1e-12f)
			{
				return; // nothing to see, or a flat box
			}
			Item item;
			item.Blend = settings.Blend;
			item.Texture = &settings.Texture;
			item.Decal.World = world;
			item.Decal.Inverse = glm::inverse(world);
			item.Decal.Color = color;
			item.Decal.Params = glm::vec4(settings.Texture.empty() ? 0.0f : 1.0f, settings.Blend == BlendMode::Paint ? 1.0f : 0.0f, 0.0f, 0.0f);
			items.push_back(item);
		};
		scene.Each<DecalComponent>([&](EnvMapVulkanEntityID entity, DecalComponent& decal)
		{
			s.FrameStats.Placed++;
			add(decal.Settings, scene.GetWorldTransform(entity), decal.Settings.Color);
		});
		for (const SpawnedDecal& decal : scene.GetEffects().Decals)
		{
			s.FrameStats.Spawned++;
			glm::vec4 color = decal.Settings.Color;
			color.a *= decal.Opacity();
			add(decal.Settings, decal.Transform, color);
		}
		if (items.empty())
		{
			return;
		}
		std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b)
		{
			return a.Blend != b.Blend ? a.Blend == BlendMode::Paint : *a.Texture < *b.Texture;
		});
		for (const Item& item : items)
		{
			if (s.FrameGroups.empty() || s.FrameGroups.back().Blend != item.Blend || s.FrameGroups.back().Texture != *item.Texture)
			{
				Group group;
				group.Blend = item.Blend;
				group.Texture = *item.Texture;
				group.First = (uint32_t)s.FrameDecals.size();
				s.FrameGroups.push_back(group);
			}
			s.FrameGroups.back().Count++;
			s.FrameDecals.push_back(item.Decal);
		}
		s.FrameStats.Drawn = (uint32_t)s.FrameDecals.size();

		// Into the frame slot's buffer (grown when there are more)
		frameSlot %= FramesInFlight;
		Buffer& buffer = s.Instances[frameSlot];
		const size_t size = s.FrameDecals.size() * sizeof(GPUDecal);
		if (buffer.Size < size)
		{
			// (the old one is freed after the frames in flight that read it; the slot's set is made again: it holds another buffer)
			CreateBuffer(buffer, std::max<size_t>(size * 2, 64 * sizeof(GPUDecal)));
		}
		memcpy(buffer.Mapped, s.FrameDecals.data(), size);
	}

	void Record(RHI::CommandList* commandList, RHI::BindingSet* frameSet, RHI::Texture* color, const EnvMapVulkanGBuffer& gbuffer,
		const glm::mat4& viewProjection, uint32_t frameSlot)
	{
		RHI::Texture* depth = gbuffer.GetDepthTexture();
		RHI::Texture* normals = gbuffer.GetNormalRoughnessTexture();
		if (s.FrameDecals.empty() || !gbuffer.IsValid() || !color || !depth || !normals || !frameSet)
		{
			return;
		}
		frameSlot %= FramesInFlight;
		RHI::FramebufferInfo target;
		target.ColorFormats = { color->GetDesc().Format };
		target.DepthFormat = depth->GetDesc().Format;
		if (!s.DarkenPipeline || !SameTarget(s.PipelineTarget, target))
		{
			CreatePipelines(target); // (the old ones are freed after the frames in flight that use them)
		}
		if (!s.DarkenPipeline || !s.PaintPipeline)
		{
			return;
		}
		// The frame slot's set: its decals, the depth, the normals (made again when one of them is new)
		DrawSetEntry& entry = s.Sets[frameSlot];
		RHI::Buffer* decals = s.Instances[frameSlot].Rhi.Get();
		if (!entry.Set || entry.Decals != decals || entry.Depth.Get() != depth || entry.Normals.Get() != normals)
		{
			RHI::BindingSetDesc desc;
			desc.Bindings = { RHI::BindingSetItem::Buffer(0, decals), RHI::BindingSetItem::Texture(1, depth), RHI::BindingSetItem::Texture(2, normals) };
			entry.Set = RHI::GetDevice()->CreateBindingSet(desc, s.DrawLayout.Get());
			entry.Decals = decals;
			entry.Depth = depth;
			entry.Normals = normals;
		}
		if (!entry.Set)
		{
			return;
		}

		EnvMapVulkanProfiler::Scope decalsScope(RHI::Vulkan::GetVkCommandBuffer(commandList), "Decals", "The decals (bullet holes, stains, paint): "
			"one instanced draw of boxes per texture; each pixel reads the scene's depth back to the world and, inside a box, "
			"multiplies the decal into the color, or lights it and paints it over.");
		commandList->SetResourceStatesForBindingSet(entry.Set.Get());
		EnvMapVulkanRHI::BeginAfterScenePass(commandList, color, depth, "Decals");
		const uint32_t width = color->GetDesc().Width, height = color->GetDesc().Height;
		EnvMapVulkanProfiler::CountRenderPass(width, height);
		EnvMapVulkanRHI::DrawState state;
		state.CommandList = commandList;
		state.Reset(width, height);

		DrawPush push;
		push.InverseViewProjection = glm::inverse(viewProjection);
		push.ViewSize = glm::vec4((float)width, (float)height, 1.0f / (float)width, 1.0f / (float)height);
		for (const Group& group : s.FrameGroups)
		{
			RHI::BindingSet* textureSet = GetTextureSet(group.Texture);
			RHI::GraphicsPipeline* pipeline = group.Blend == BlendMode::Paint ? s.PaintPipeline.Get() : s.DarkenPipeline.Get();
			if (!textureSet || !state.Set(pipeline, { frameSet, entry.Set.Get(), textureSet }, nullptr, nullptr))
			{
				continue;
			}
			commandList->SetDrawConstants(&push, sizeof(push));
			RHI::DrawArguments args;
			args.VertexCount = 36;
			args.InstanceCount = group.Count;
			args.StartInstanceLocation = group.First;
			commandList->Draw(args);
			EnvMapVulkanProfiler::CountDraw(12 * group.Count);
		}
		EnvMapVulkanRHI::EndAfterScenePass(commandList, color);
	}

	bool HasDecals()
	{
		return !s.FrameDecals.empty();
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
