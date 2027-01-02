#include "RHI/GpuFeatures.h"

#include "Core/Log.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <sstream>


namespace RHI
{
	const std::vector<FeatureInfo>& GetFeatureTable()
	{
		static const std::vector<FeatureInfo> s_Table = {
			{ { Feature::TextureCubeArray }, "cube-arrays", "cube map arrays", FeatureNeed::NormalLevel,
				"the shadows of point lights", "the Basic level" },
			{ { Feature::RayQuery, Feature::RayTracingAccelStruct, Feature::BindlessResources, Feature::BufferDeviceAddress }, "ray-tracing", "ray tracing", FeatureNeed::Optional,
				"reflections, ambient occlusion and light probes with rays, the path tracer",
				"reflections and ambient occlusion from what is on the screen, light probes that draw the scene into cubes; no path tracer" },
			{ { Feature::TextureCompressionBC }, "texture-compression", "BC texture compression", FeatureNeed::Optional,
				"material maps at a quarter of the memory", "the maps without compression: more memory, the same picture" },
			{ { Feature::TextureCompressionASTC }, "astc-textures", "ASTC texture compression", FeatureNeed::Optional,
				"a phone's material maps at a ninth of the memory", "the maps without compression: more memory, the same picture" },
			{ { Feature::StorageTextureReadWrite }, "read-write-textures", "textures read and written in one pass", FeatureNeed::Optional,
				"the light probes' update", "the light probes keep the environment's light" },
			{ { Feature::Float32Filter }, "float32-filter", "32-bit float images filtered and blended", FeatureNeed::Optional,
				"the scene's image and an environment map's file with 32 bits a channel", "16 bits a channel" },
			{ { Feature::DepthClamp }, "depth-clamp", "depth clamping", FeatureNeed::Optional,
				"a map camera shows the terrain whole, also above its cut", "the terrain is cut as everything else" },
			{ { Feature::WireframeFill }, "wireframe", "triangles drawn as wires", FeatureNeed::Optional,
				"the wireframe views", "the meshes' edges as lines, from an index buffer of their own" },
			{ { Feature::WideLines }, "wide-lines", "lines wider than a pixel", FeatureNeed::Optional,
				"the editor's overlays with wide lines", "lines of one pixel" },
			{ { Feature::TimerQueries }, "timers", "timer queries", FeatureNeed::Optional,
				"the GPU times in the debug overlay and the Renderer Stats panel", "no GPU times" },
			{ { Feature::PipelineStatistics }, "statistics", "pipeline statistics", FeatureNeed::Optional,
				"the Renderer Stats panel's counts of vertices, triangles and pixels", "no such counts" },
			{ { Feature::DrawConstants }, "", "native draw constants", FeatureNeed::NotUsed,
				"", "the backend has them in a constant buffer where the graphics API has none (WebGPU)" },
			{ { Feature::MultiDrawIndirect }, "", "many draws from one buffer", FeatureNeed::NotUsed, "", "" },
			{ { Feature::ComputeQueue }, "", "a queue for compute passes", FeatureNeed::NotUsed, "", "" },
			{ { Feature::CopyQueue }, "", "a queue for copies", FeatureNeed::NotUsed, "", "" },
		};
		return s_Table;
	}

	const std::vector<LimitInfo>& GetLimitTable()
	{
		static const std::vector<LimitInfo> s_Table = {
			{ "textures in a shader", &Limits::MaxSampledTexturesPerStage, 26, 16, "the mesh shaders: 6 maps of the material, 18 of the scene; glass: 2 more, what is behind it. At the Basic level 8 of the scene" },
			{ "samplers in a shader", &Limits::MaxSamplersPerStage, 4, 4, "the shared samplers" },
			{ "storage buffers in a shader", &Limits::MaxStorageBuffersPerStage, 4, 4, "the light on particles, decals" },
			{ "writable textures in a shader", &Limits::MaxStorageTexturesPerStage, 3, 3, "the light probes' first fill" },
			{ "constant buffers in a shader", &Limits::MaxConstantBuffersPerStage, 6, 6, "the light probes' capture" },
			{ "binding layouts", &Limits::MaxBindingLayouts, 4, 4, "the frame, the material, the object, the draw" },
			{ "images drawn into at once", &Limits::MaxRenderTargets, 2, 2, "the G-buffer, the light probes' capture" },
			{ "threads in a thread group", &Limits::MaxComputeThreadsPerGroup, 256, 256, "ambient occlusion, light culling" },
			{ "threads in a row of a thread group", &Limits::MaxComputeThreadGroupSizeX, 64, 64, "the passes over lists" },
			{ "bytes a thread group shares", &Limits::MaxComputeSharedMemorySize, 8192, 8192, "light culling" },
			{ "texture width and height", &Limits::MaxTextureDimension2D, 4096, 4096, "the shadow maps of the Ultra level, 4K images" },
			{ "texture array layers", &Limits::MaxTextureArrayLayers, 192, 192, "the light probes' cubes" },
		};
		return s_Table;
	}

	const std::vector<FormatNeed>& GetFormatTable()
	{
		using S = FormatSupport;
		static const S Drawn = S::RenderTarget | S::Blendable | S::ShaderSample;
		static const std::vector<FormatNeed> s_Table = {
			{ Format::RGBA8_UNORM, Drawn | S::ShaderStorageStore, "the finished picture, the UI" },
			{ Format::RGBA16_FLOAT, Drawn | S::ShaderStorageStore, "the scene, the bloom, the filters" },
			{ Format::RGBA32_FLOAT, S::ShaderLoad | S::ShaderStorageStore, "the environment maps, the light probes" },
			{ Format::R16_FLOAT, S::RenderTarget | S::ShaderSample, "the light probes' captured distances, the water's depth" },
			{ Format::RG16_FLOAT, S::RenderTarget | S::ShaderSample | S::ShaderStorageStore, "the motion of each pixel, the reflections' table" },
			{ Format::R32_FLOAT, S::RenderTarget | S::ShaderLoad | S::ShaderStorageStore, "the depth's copies" },
			{ Format::R8_UNORM, S::ShaderSample | S::ShaderStorageStore, "ambient occlusion" },
			{ Format::D32, S::DepthStencil | S::ShaderLoad, "the shadow maps" },
		};
		return s_Table;
	}

	std::vector<std::string> FindMissing(const GpuAbilities& gpu, RendererLevel level)
	{
		std::vector<std::string> missing;
		for (const FeatureInfo& info : GetFeatureTable())
		{
			if (level == RendererLevel::Normal && info.Need == FeatureNeed::NormalLevel && !std::all_of(info.Features.begin(), info.Features.end(), gpu.HasFeature))
			{
				missing.push_back(std::string("it lacks ") + info.Name);
			}
		}
		for (const LimitInfo& info : GetLimitTable())
		{
			const uint32_t least = info.GetLeast(level);
			if (gpu.Limits.*info.Value < least)
			{
				missing.push_back(std::string("it allows ") + std::to_string(gpu.Limits.*info.Value) + " " + info.Name + ", and " + std::to_string(least) + " are needed");
			}
		}
		for (const FormatNeed& need : GetFormatTable())
		{
			if ((gpu.GetFormatSupport(need.Format) & need.Support) != need.Support)
			{
				missing.push_back(std::string("it can't use images of the format ") + GetFormatInfo(need.Format).Name + " as needed");
			}
		}
		return missing;
	}

	Limits GetNoLimits()
	{
		Limits none;
		for (const LimitInfo& info : GetLimitTable())
		{
			none.*info.Value = 0;
		}
		return none;
	}

	bool CheckShaderNeeds(const std::string& name, const Limits& needs)
	{
		bool isInTable = true;
		for (const LimitInfo& info : GetLimitTable())
		{
			const uint32_t least = info.GetLeast(GetRendererLevel());
			if (needs.*info.Value > least)
			{
				Log::GetLogger()->error("Shader '{0}' needs {1} {2}, but the table of what the renderer needs (RHI/GpuFeatures.cpp) says {3}: a GPU it lets through may not run this shader",
					name, needs.*info.Value, info.Name, least);
				isInTable = false;
			}
		}
		return isInTable;
	}

	// ---- The level

	static RendererLevel s_Level = RendererLevel::Normal;
	static std::string s_BasicReason;

	RendererLevel GetRendererLevel() { return s_Level; }
	const std::string& GetBasicReason() { return s_BasicReason; }

	static bool s_KeepsNormalLevel = false;
	void KeepNormalLevel() { s_KeepsNormalLevel = true; }
	bool KeepsNormalLevel() { return s_KeepsNormalLevel; }

	void UseBasicLevel(const std::string& reason)
	{
		s_Level = RendererLevel::Basic;
		s_BasicReason = s_BasicReason.empty() ? reason : s_BasicReason;
	}

	bool IsLeftOutAtBasicLevel(Feature feature)
	{
		switch (feature)
		{
		case Feature::TextureCubeArray:
		case Feature::RayQuery: case Feature::RayTracingAccelStruct: case Feature::BindlessResources: case Feature::BufferDeviceAddress:
			return true;
		default:
			return false;
		}
	}

	// ---- Pretending to be a weaker GPU

	static std::set<Feature> s_SwitchedOff;

	void SwitchOffFeatures(const std::string& options)
	{
		std::stringstream list(options);
		for (std::string option; std::getline(list, option, ',');)
		{
			bool isKnown = false;
			std::string known = "all";
			for (const FeatureInfo& info : GetFeatureTable())
			{
				if (info.Need != FeatureNeed::Optional)
				{
					continue;
				}
				known += std::string(", ") + info.Option;
				if (option == "all" || option == info.Option)
				{
					s_SwitchedOff.insert(info.Features.begin(), info.Features.end());
					isKnown = true;
				}
			}
			if (!isKnown)
			{
				Log::GetLogger()->error("--without: '{0}' is no optional feature. There are: {1}", option, known);
			}
		}
	}

	bool IsSwitchedOff(Feature feature) { return s_SwitchedOff.count(feature) > 0 || (IsBasicLevel() && IsLeftOutAtBasicLevel(feature)); }

	std::string DescribeSwitchedOff()
	{
		const size_t shown = 3; // (a row of the debug overlay: it grows as wide as its text)
		std::string text;
		size_t count = 0, optional = 0;
		for (const FeatureInfo& info : GetFeatureTable())
		{
			optional += info.Need == FeatureNeed::Optional ? 1 : 0;
			if (s_SwitchedOff.count(info.Features[0]) > 0 && count++ < shown) // (only by --without: the level has a row of its own)
			{
				text += (text.empty() ? "" : ", ") + std::string(info.Option);
			}
		}
		return count == optional ? "every optional feature" : count > shown ? text + " and " + std::to_string(count - shown) + " more" : text;
	}

	// ---- The device's own checks and switches

	bool Device::QueryFeatureSupport(Feature feature) const
	{
		return !IsSwitchedOff(feature) && HasFeature(feature);
	}

	FormatSupport Device::QueryFormatSupport(Format format) const
	{
		const FormatSupport support = GetFormatSupport(format);
		uint32_t bits = (uint32_t)support;
		const FormatInfo& info = GetFormatInfo(format);
		const bool isASTC = format == Format::ASTC_4x4_UNORM || format == Format::ASTC_6x6_UNORM || format == Format::ASTC_6x6_UNORM_SRGB;
		if (info.BlockSize > 1 && IsSwitchedOff(isASTC ? Feature::TextureCompressionASTC : Feature::TextureCompressionBC))
		{
			bits = 0;
		}
		if (IsSwitchedOff(Feature::StorageTextureReadWrite) && format != Format::R32_UINT && format != Format::R32_SINT && format != Format::R32_FLOAT)
		{
			bits &= ~(uint32_t)FormatSupport::ShaderStorageLoad; // (these three: read and written on every GPU)
		}
		if (IsSwitchedOff(Feature::Float32Filter) && (format == Format::R32_FLOAT || format == Format::RG32_FLOAT || format == Format::RGBA32_FLOAT))
		{
			bits &= ~(uint32_t)(FormatSupport::ShaderSample | FormatSupport::Blendable);
		}
		return (FormatSupport)bits;
	}

	void LogFeatures(const Device& device)
	{
		if (IsBasicLevel())
		{
			Log::GetLogger()->warn("Renderer: the Basic level ({0}): no ambient occlusion, no reflections but the environment's, no caustics, no shadows of point lights and tinted glass",
				GetBasicReason());
		}
		std::string has, hasNot;
		for (const FeatureInfo& info : GetFeatureTable())
		{
			if (info.Need == FeatureNeed::Optional)
			{
				const bool isThere = std::all_of(info.Features.begin(), info.Features.end(), [&](Feature feature)
					{ return feature == Feature::BufferDeviceAddress || device.QueryFeatureSupport(feature); }); // (Vulkan's part of ray tracing)
				// (a desktop GPU has BC, a phone's ASTC, and neither misses the other's)
				if (!isThere && ((info.Features[0] == Feature::TextureCompressionASTC && device.QueryFeatureSupport(Feature::TextureCompressionBC)) ||
					(info.Features[0] == Feature::TextureCompressionBC && device.QueryFeatureSupport(Feature::TextureCompressionASTC))))
				{
					continue;
				}
				std::string& list = isThere ? has : hasNot;
				list += (list.empty() ? "" : ", ") + std::string(info.Name) + (IsSwitchedOff(info.Features[0]) ? " (switched off)" : "");
			}
		}
		Log::GetLogger()->info("GPU features: {0}", has.empty() ? "none of the optional ones" : has);
		if (!hasNot.empty())
		{
			Log::GetLogger()->info("GPU features not here, replaced or left out: {0}", hasNot);
		}
		GpuAbilities gpu;
		gpu.HasFeature = [&](Feature feature) { return device.QueryFeatureSupport(feature); };
		gpu.Limits = device.GetLimits();
		gpu.GetFormatSupport = [&](Format format) { return device.QueryFormatSupport(format); };
		for (const std::string& missing : FindMissing(gpu, GetRendererLevel()))
		{
			Log::GetLogger()->error("GPU: {0} doesn't have all the renderer needs: {1}", device.GetDeviceInfo().Name, missing);
		}
	}

	// ---- The test

	bool SelfTestFeatures()
	{
		bool passed = true;
		const auto expect = [&](bool isRight, const char* what)
		{
			if (!isRight)
			{
				Log::GetLogger()->error("GPU features self-test failed: {0}", what);
				passed = false;
			}
		};
		// Every feature of the RHI is in the table, once
		std::set<Feature> features;
		size_t count = 0;
		for (const FeatureInfo& info : GetFeatureTable())
		{
			features.insert(info.Features.begin(), info.Features.end());
			count += info.Features.size();
			expect(info.Need == FeatureNeed::NotUsed || info.Option[0] != 0, "a feature without a name for --without");
			expect(info.Need != FeatureNeed::Optional || info.Without[0] != 0, "an optional feature without what replaces it");
		}
		expect(count == (size_t)Feature::COUNT && features.size() == count, "a feature is missing in the table, or there twice");

		// A GPU with what the normal level needs and no more; then without one of each kind
		constexpr RendererLevel Normal = RendererLevel::Normal, Basic = RendererLevel::Basic;
		const auto isNeeded = [](Feature feature)
		{
			const std::vector<FeatureInfo>& table = GetFeatureTable();
			return std::any_of(table.begin(), table.end(), [&](const FeatureInfo& info)
				{ return info.Need == FeatureNeed::NormalLevel && std::find(info.Features.begin(), info.Features.end(), feature) != info.Features.end(); });
		};
		GpuAbilities least;
		least.HasFeature = isNeeded;
		for (const LimitInfo& info : GetLimitTable())
		{
			least.Limits.*info.Value = info.Least;
			expect(info.LeastBasic <= info.Least, "the Basic level needs more of something than the normal one");
		}
		least.GetFormatSupport = [](Format format)
		{
			for (const FormatNeed& need : GetFormatTable())
			{
				if (need.Format == format)
				{
					return need.Support;
				}
			}
			return FormatSupport::None;
		};
		expect(FindMissing(least, Normal).empty() && FindMissing(least, Basic).empty(), "a GPU with all that is needed is refused");
		GpuAbilities gpu = least;
		gpu.HasFeature = [](Feature) { return false; };
		expect(FindMissing(gpu, Normal) == std::vector<std::string>{ "it lacks cube map arrays" }, "a GPU without a needed feature");
		expect(FindMissing(gpu, Basic).empty(), "a GPU without cube map arrays can't draw at the Basic level");
		gpu = least;
		gpu.Limits.MaxSampledTexturesPerStage = 16;
		expect(FindMissing(gpu, Normal) == std::vector<std::string>{ "it allows 16 textures in a shader, and 26 are needed" }, "a GPU with too low a limit");
		expect(FindMissing(gpu, Basic).empty(), "a GPU with 16 textures can't draw at the Basic level");
		gpu.Limits.MaxSampledTexturesPerStage = 15;
		expect(FindMissing(gpu, Basic) == std::vector<std::string>{ "it allows 15 textures in a shader, and 16 are needed" }, "a GPU with too low a limit for the Basic level");
		// WebGPU's guaranteed minimum (the defaults of Limits) is enough for the Basic level: any GPU a browser draws with
		gpu.Limits = Limits();
		expect(FindMissing(gpu, Basic).empty(), "the Basic level needs more than WebGPU's minimum");
		gpu = least;
		gpu.GetFormatSupport = [&](Format format) { return format == Format::R8_UNORM ? FormatSupport::ShaderSample : least.GetFormatSupport(format); };
		expect(FindMissing(gpu, Basic) == std::vector<std::string>{ "it can't use images of the format R8_UNORM as needed" }, "a GPU without a format");
		if (passed)
		{
			Log::GetLogger()->info("GPU features self-test passed ({0} features, {1} limits, {2} formats)", GetFeatureTable().size(), GetLimitTable().size(), GetFormatTable().size());
		}
		return passed;
	}
}
