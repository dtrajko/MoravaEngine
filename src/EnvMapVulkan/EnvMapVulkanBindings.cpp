#include "EnvMapVulkanBindings.h"

#include "EnvMapVulkanRHIPass.h"

#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include "Core/Log.h"


namespace EnvMapVulkanBindings
{
	static RHI::BindingLayoutHandle s_FrameLayout, s_MaterialLayout, s_ObjectLayout, s_DrawLayout, s_TextureTableLayout, s_RayTracingLayout;
	static_assert(TextureTableCapacity == H2M::VulkanShaderH2M::BindlessArraySize, "the probes' trace has the reflected layout of set 2 until R4.3");

	// The type of each frame binding (None: a slot of no binding, or a shared sampler's)
	static RHI::ResourceType GetFrameBindingType(uint32_t binding)
	{
		switch (binding)
		{
		case Camera: case SceneData: case Lights: case Shadows: case ProbeVolume:
			return RHI::ResourceType::ConstantBuffer;
		case Materials: case LightGrid:
			return RHI::ResourceType::Buffer;
		case EnvironmentRadiance: case EnvironmentIrradiance: case BRDFLUT: case ShadowMap: case SpotShadowMaps: case PointShadowMaps:
		case Caustics: case ProbeIrradiance: case ProbeVisibility: case ProbeData: case AmbientOcclusion: case Reflections:
		case ShadowGlassDepth: case ShadowTransmittance: case SpotGlassDepth: case SpotTransmittance: case PointGlassDepth: case PointTransmittance:
			return RHI::ResourceType::Texture;
		default:
			return RHI::ResourceType::None;
		}
	}

	// The shared samplers of Include/Samplers.glslh, in a layout or a set
	template<typename Desc>
	static void AddFrameSamplers(Desc& desc)
	{
		using EnvMapVulkanRHI::SharedSampler;
		EnvMapVulkanRHI::AddSamplers(desc, { SharedSampler::LinearRepeat, SharedSampler::LinearClamp, SharedSampler::NearestClamp, SharedSampler::ShadowCompare });
	}

	void Declare()
	{
		RHI::Device* device = RHI::GetDevice();
		if (!device)
		{
			Log::GetLogger()->error("EnvMapVulkanBindings: no RHI device yet: the shaders' sets keep their reflected layouts");
			return;
		}

		// Read by the vertex, fragment and compute stages (the camera by the vertex stage, the rest by the fragment stage;
		// one visibility for all keeps the layout the same for every shader that declares the set)
		RHI::BindingLayoutDesc frame;
		frame.Visibility = RHI::ShaderType::All;
		frame.RegisterSpace = FrameSetIndex;
		for (uint32_t binding = 0; binding < FrameBindingEnd; binding++)
		{
			const RHI::ResourceType type = GetFrameBindingType(binding);
			if (type != RHI::ResourceType::None)
			{
				frame.Bindings.push_back(RHI::BindingLayoutItem::Make(type, binding));
			}
		}
		AddFrameSamplers(frame);
		s_FrameLayout = device->CreateBindingLayout(frame);

		RHI::BindingLayoutDesc material;
		material.Visibility = RHI::ShaderType::All;
		material.RegisterSpace = MaterialSetIndex;
		for (uint32_t map = 0; map < MaterialMapCount; map++)
		{
			material.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, map));
		}
		s_MaterialLayout = device->CreateBindingLayout(material);

		RHI::BindingLayoutDesc object;
		object.Visibility = RHI::ShaderType::All;
		object.RegisterSpace = ObjectSetIndex;
		object.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::ConstantBuffer, 0));
		s_ObjectLayout = device->CreateBindingLayout(object);

		RHI::BindingLayoutDesc draw;
		draw.Visibility = RHI::ShaderType::All;
		draw.RegisterSpace = DrawSetIndex;
		draw.Bindings.push_back(RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, RHI::MaxDrawConstantsSize));
		s_DrawLayout = device->CreateBindingLayout(draw);

		if (device->QueryFeatureSupport(RHI::Feature::RayQuery) && device->QueryFeatureSupport(RHI::Feature::BindlessResources))
		{
			// (The compute stage alone, as reflected from the shaders: the probes' trace, a Vulkan pass until R4.3, binds them too)
			RHI::BindlessLayoutDesc textures;
			textures.Visibility = RHI::ShaderType::Compute;
			textures.RegisterSpace = TextureTableSetIndex;
			textures.MaxCapacity = TextureTableCapacity;
			s_TextureTableLayout = device->CreateBindlessLayout(textures);

			RHI::BindingLayoutDesc rayTracing;
			rayTracing.Visibility = RHI::ShaderType::Compute;
			rayTracing.RegisterSpace = RayTracingSetIndex;
			rayTracing.Bindings = {
				RHI::BindingLayoutItem::Make(RHI::ResourceType::AccelStruct, 0),
				RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 1),
				RHI::BindingLayoutItem::Make(RHI::ResourceType::Buffer, 2),
				RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, RHI::MaxDrawConstantsSize),
			};
			s_RayTracingLayout = device->CreateBindingLayout(rayTracing);
		}

		H2M::VulkanShaderH2M::DeclareSetLayout(FrameSetIndex, s_FrameLayout.Get());
		H2M::VulkanShaderH2M::DeclareSetLayout(MaterialSetIndex, s_MaterialLayout.Get());
		H2M::VulkanShaderH2M::DeclareSetLayout(ObjectSetIndex, s_ObjectLayout.Get());
	}

	void Shutdown()
	{
		H2M::VulkanShaderH2M::ClearDeclaredLayouts();
		s_FrameLayout = s_MaterialLayout = s_ObjectLayout = s_DrawLayout = s_TextureTableLayout = s_RayTracingLayout = nullptr;
	}

	RHI::BindingLayout* GetFrameLayout() { return s_FrameLayout.Get(); }
	RHI::BindingLayout* GetMaterialLayout() { return s_MaterialLayout.Get(); }
	RHI::BindingLayout* GetObjectLayout() { return s_ObjectLayout.Get(); }
	RHI::BindingLayout* GetDrawLayout() { return s_DrawLayout.Get(); }
	RHI::BindingLayout* GetTextureTableLayout() { return s_TextureTableLayout.Get(); }
	RHI::BindingLayout* GetRayTracingLayout() { return s_RayTracingLayout.Get(); }

	RHI::BindingSet* FrameSet::Update(const FrameContents& contents)
	{
		if (m_Set && contents == m_Contents)
		{
			return m_Set.Get();
		}
		RHI::BindingSetDesc desc;
		for (uint32_t binding = 0; binding < FrameBindingEnd; binding++)
		{
			const RHI::ResourceType type = GetFrameBindingType(binding);
			if (type == RHI::ResourceType::None)
			{
				continue;
			}
			RHI::Resource* resource = contents.Resources[binding];
			if (!resource && (binding == PointShadowMaps || binding == PointGlassDepth || binding == PointTransmittance))
			{
				continue; // no point light shadows (a GPU without cube map arrays): left unwritten, as the shaders don't read them then
			}
			if (!resource)
			{
				if (!m_Reported)
				{
					Log::GetLogger()->error("EnvMapVulkanBindings: the frame set's binding {0} has no resource (the set before is kept)", binding);
					m_Reported = true;
				}
				return m_Set.Get();
			}
			switch (type)
			{
			case RHI::ResourceType::ConstantBuffer:
				desc.Bindings.push_back(RHI::BindingSetItem::ConstantBuffer(binding, static_cast<RHI::Buffer*>(resource)));
				break;
			case RHI::ResourceType::Buffer:
				desc.Bindings.push_back(RHI::BindingSetItem::Buffer(binding, static_cast<RHI::Buffer*>(resource)));
				break;
			default:
				desc.Bindings.push_back(RHI::BindingSetItem::Texture(binding, static_cast<RHI::Texture*>(resource)));
				break;
			}
		}
		AddFrameSamplers(desc);
		RHI::BindingSetHandle set = RHI::GetDevice()->CreateBindingSet(desc, s_FrameLayout.Get());
		if (!set)
		{
			return m_Set.Get();
		}

		m_Set = set; // the one before: freed after the frames in flight that use it
		m_Contents = contents;
		m_Reported = false;
		return m_Set.Get();
	}

	VkDescriptorSet FrameSet::GetVk() const
	{
		return RHI::Vulkan::GetVkDescriptorSet(m_Set.Get());
	}

	void FrameSet::Reset()
	{
		m_Set = nullptr;
		m_Contents = FrameContents();
	}

	RHI::BindingSetHandle CreateMaterialSet(const std::array<RHI::Texture*, MaterialMapCount>& maps)
	{
		RHI::BindingSetDesc desc;
		for (uint32_t map = 0; map < MaterialMapCount; map++)
		{
			if (!maps[map])
			{
				return nullptr;
			}
			desc.Bindings.push_back(RHI::BindingSetItem::Texture(map, maps[map]));
		}

		return RHI::GetDevice()->CreateBindingSet(desc, s_MaterialLayout.Get());
	}
}
