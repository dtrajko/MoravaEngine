#include "GpuSpeedTest.h"

#include "Core/EnginePaths.h"
#include "Core/Log.h"

#include "Platform/RHI/RHIShader.h"
#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>


namespace GpuSpeedTest
{
	using Clock = std::chrono::steady_clock;

	static constexpr double TestSeconds = 0.15;    // for each of the two tests
	static constexpr double BatchSeconds = 0.002;  // long enough for exact times, short enough for a slow GPU to answer
	static constexpr uint32_t ResultSize = 512;    // pixels along each side
	static constexpr uint32_t MapSize = 2048;      // 16 MB: more than the caches hold
	static constexpr int MaxRounds = 4096;

	// Millions of rounds and of rays a second of the reference, the RTX 3070 Ti: speed 100
	static constexpr double ReferenceRounds = 6200.0;
	static constexpr double ReferenceRays = 3350.0;

	struct Push
	{
		glm::ivec4 Counts;
	};

	static double GetSeconds(Clock::time_point since)
	{
		return std::chrono::duration<double>(Clock::now() - since).count();
	}

	static RHI::ComputePipelineHandle CreatePipeline(const char* shaderName, const RHI::BindingLayoutHandle& layout)
	{
		RHIShader shader(std::string(RESOURCE_SHADERS_DIR "/") + shaderName + ".glsl");
		const ShaderBinary binary = shader.GetBinary(RHI::ShaderType::Compute);
		if (!binary)
		{
			Log::GetLogger()->warn("GPU speed: no shader {0}", shaderName);
			return nullptr;
		}
		RHI::ShaderDesc desc;
		desc.ShaderType = RHI::ShaderType::Compute;
		desc.DebugName = shaderName;
		RHI::ComputePipelineDesc pipeline;
		pipeline.CS = RHI::GetDevice()->CreateShader(desc, binary.Data, binary.Size);
		pipeline.BindingLayouts = { layout };
		return pipeline.CS && layout ? RHI::GetDevice()->CreateComputePipeline(pipeline) : nullptr;
	}

	// Batches of the pipeline's work for TestSeconds: the best batch's pixels times rounds a second, in millions (0: no time came)
	static double Run(RHI::CommandList* commandList, RHI::ComputePipeline* pipeline, RHI::BindingSet* set)
	{
		RHI::Device* device = RHI::GetDevice();
		const RHI::TimerQueryHandle timer = device->CreateTimerQuery();
		if (!timer)
		{
			return 0.0;
		}
		double best = 0.0;
		Push push = {};
		push.Counts.x = 1;
		const Clock::time_point start = Clock::now();
		while (GetSeconds(start) < TestSeconds)
		{
			push.Counts.y++;
			commandList->Open();
			commandList->BeginTimerQuery(timer.Get());
			RHI::ComputeState state;
			state.Pipeline = pipeline;
			state.Bindings = { set };
			commandList->SetComputeState(state);
			commandList->SetDrawConstants(&push, sizeof(push));
			commandList->Dispatch(ResultSize / 8, ResultSize / 8);
			commandList->EndTimerQuery(timer.Get());
			commandList->Close();
			device->ExecuteCommandList(commandList);
			device->WaitForIdle();
			bool isDone = device->PollTimerQuery(timer.Get());
			for (const Clock::time_point waited = Clock::now(); !isDone && GetSeconds(waited) < TestSeconds; isDone = device->PollTimerQuery(timer.Get()))
			{
			}
			if (!isDone)
			{
				return best;
			}
			const double seconds = device->GetTimerQueryTime(timer.Get());
			device->ResetTimerQuery(timer.Get());
			if (seconds >= BatchSeconds * 0.5)
			{
				best = std::max(best, (double)ResultSize * ResultSize * push.Counts.x / seconds * 1e-6);
			}
			// The next batch as long as it should be; not more than eight times this one, which may have been too short to say
			const double factor = std::clamp(seconds > 0.0 ? BatchSeconds / seconds : 8.0, 0.125, 8.0);
			push.Counts.x = std::clamp((int)std::lround(push.Counts.x * factor), 1, MaxRounds);
		}
		return best;
	}

	// Noise in all channels, with one smaller level
	static RHI::TextureHandle CreateMap(RHI::CommandList* commandList)
	{
		RHI::TextureDesc desc;
		desc.Width = desc.Height = MapSize;
		desc.MipLevels = 2;
		desc.Format = RHI::Format::RGBA8_UNORM;
		desc.InitialState = RHI::ResourceStates::ShaderResource;
		desc.KeepInitialState = true;
		desc.DebugName = "GPU speed test map";
		const RHI::TextureHandle map = RHI::GetDevice()->CreateTexture(desc);
		if (!map)
		{
			return nullptr;
		}
		std::vector<uint32_t> texels((size_t)MapSize * MapSize);
		uint32_t value = 2463534242u;
		for (uint32_t& texel : texels)
		{
			value ^= value << 13;
			value ^= value >> 17;
			value ^= value << 5;
			texel = value;
		}
		commandList->Open();
		for (uint32_t mip = 0; mip < desc.MipLevels; mip++)
		{
			commandList->WriteTexture(map.Get(), 0, mip, texels.data(), (size_t)(MapSize >> mip) * 4);
		}
		commandList->Close();
		RHI::GetDevice()->ExecuteCommandList(commandList);
		return map;
	}

	// The field of hills the rays are traced in: one mesh, a grid of 96 x 96 squares, 64 times side by side, each turned another way
	struct Hills
	{
		RHI::BufferHandle Vertices, Indices;
		RHI::rt::AccelStructHandle Mesh, Field;
	};

	static bool CreateHills(RHI::CommandList* commandList, Hills& hills)
	{
		constexpr uint32_t Squares = 96;
		constexpr int FieldSize = 8;
		RHI::Device* device = RHI::GetDevice();
		std::vector<glm::vec3> vertices;
		std::vector<uint32_t> indices;
		for (uint32_t z = 0; z <= Squares; z++)
		{
			for (uint32_t x = 0; x <= Squares; x++)
			{
				const glm::vec2 place = glm::vec2(x, z) / (float)Squares;
				const float height = 0.25f + 0.2f * std::sin(place.x * 19.0f) * std::cos(place.y * 23.0f) + 0.05f * std::sin(place.x * 97.0f + place.y * 71.0f);
				vertices.push_back(glm::vec3(place.x - 0.5f, height, place.y - 0.5f));
				if (x < Squares && z < Squares)
				{
					const uint32_t first = z * (Squares + 1) + x;
					indices.insert(indices.end(), { first, first + Squares + 1, first + 1, first + 1, first + Squares + 1, first + Squares + 2 });
				}
			}
		}
		const auto createBuffer = [&](const void* data, size_t size, bool isIndex, const char* name)
		{
			RHI::BufferDesc desc;
			desc.ByteSize = size;
			desc.IsVertexBuffer = !isIndex;
			desc.IsIndexBuffer = isIndex;
			desc.IsAccelStructBuildInput = true;
			desc.DebugName = name;
			const RHI::BufferHandle buffer = device->CreateBuffer(desc);
			if (buffer)
			{
				commandList->BeginTrackingBufferState(buffer.Get(), RHI::ResourceStates::Common);
				commandList->WriteBuffer(buffer.Get(), data, size);
				commandList->SetBufferState(buffer.Get(), RHI::ResourceStates::AccelStructBuildInput);
			}
			return buffer;
		};
		commandList->Open();
		hills.Vertices = createBuffer(vertices.data(), vertices.size() * sizeof(glm::vec3), false, "GPU speed test vertices");
		hills.Indices = createBuffer(indices.data(), indices.size() * sizeof(uint32_t), true, "GPU speed test indices");
		commandList->CommitBarriers();

		RHI::rt::GeometryDesc geometry;
		geometry.Triangles.VertexBuffer = hills.Vertices.Get();
		geometry.Triangles.IndexBuffer = hills.Indices.Get();
		geometry.Triangles.VertexCount = (uint32_t)vertices.size();
		geometry.Triangles.VertexStride = sizeof(glm::vec3);
		geometry.Triangles.IndexCount = (uint32_t)indices.size();
		RHI::rt::AccelStructDesc mesh;
		mesh.BottomLevelGeometries = { geometry };
		mesh.BuildFlags = RHI::rt::AccelStructBuildFlags::PreferFastTrace;
		mesh.DebugName = "GPU speed test hills (BLAS)";
		RHI::rt::AccelStructDesc field;
		field.IsTopLevel = true;
		field.TopLevelMaxInstances = FieldSize * FieldSize;
		field.BuildFlags = RHI::rt::AccelStructBuildFlags::PreferFastTrace;
		field.DebugName = "GPU speed test field (TLAS)";
		if (hills.Vertices && hills.Indices)
		{
			hills.Mesh = device->CreateAccelStruct(mesh);
			hills.Field = device->CreateAccelStruct(field);
		}
		const bool isMade = hills.Mesh && hills.Field;
		if (isMade)
		{
			const RHI::rt::BottomLevelBuildDesc build = { hills.Mesh.Get(), geometry, RHI::rt::AccelStructBuildFlags::None };
			commandList->BuildBottomLevelAccelStructs(&build, 1);
			std::vector<RHI::rt::InstanceDesc> instances;
			for (int i = 0; i < FieldSize * FieldSize; i++)
			{
				const int x = i % FieldSize, z = i / FieldSize;
				const float angle = (float)i * 2.4f;
				const float cosine = std::cos(angle) * 1.2f, sine = std::sin(angle) * 1.2f; // (larger than its place: they overlap)
				RHI::rt::InstanceDesc& instance = instances.emplace_back();
				const float rows[12] = {
					cosine, 0.0f, sine, (float)x - FieldSize * 0.5f + 0.5f,
					0.0f, 1.0f, 0.0f, 0.0f,
					-sine, 0.0f, cosine, (float)z - FieldSize * 0.5f + 0.5f };
				std::copy(std::begin(rows), std::end(rows), instance.Transform);
				instance.InstanceID = (uint32_t)i;
				instance.Flags = RHI::rt::InstanceFlags::TriangleCullDisable;
				instance.BottomLevelAS = hills.Mesh.Get();
			}
			commandList->BuildTopLevelAccelStruct(hills.Field.Get(), instances.data(), instances.size());
			commandList->SetAccelStructState(hills.Field.Get(), RHI::ResourceStates::AccelStructRead);
			commandList->CommitBarriers();
		}
		commandList->Close();
		device->ExecuteCommandList(commandList);
		return isMade;
	}

	std::optional<RHI::GpuSpeed> Measure()
	{
		RHI::Device* device = RHI::GetDevice();
		if (!device || !device->QueryFeatureSupport(RHI::Feature::TimerQueries))
		{
			Log::GetLogger()->info("GPU speed: not measured, there are no GPU timers");
			return std::nullopt;
		}
		device->WaitForIdle();
		const Clock::time_point start = Clock::now();

		RHI::CommandListParameters params;
		params.DebugName = "GPU speed test";
		params.UploadChunkSize = (uint64_t)MapSize * MapSize * 4;
		const RHI::CommandListHandle commandList = device->CreateCommandList(params);
		commandList->SetEnableAutomaticBarriers(true);

		RHI::TextureDesc resultDesc;
		resultDesc.Width = resultDesc.Height = ResultSize;
		resultDesc.Format = RHI::Format::RGBA16_FLOAT;
		resultDesc.IsStorage = true;
		resultDesc.InitialState = RHI::ResourceStates::ShaderResource;
		resultDesc.KeepInitialState = true;
		resultDesc.DebugName = "GPU speed test result";
		const RHI::TextureHandle result = device->CreateTexture(resultDesc);
		const RHI::TextureHandle map = CreateMap(commandList.Get());
		RHI::SamplerDesc samplerDesc;
		samplerDesc.AddressU = samplerDesc.AddressV = RHI::SamplerAddressMode::Wrap;
		const RHI::SamplerHandle sampler = device->CreateSampler(samplerDesc);

		constexpr uint32_t SamplerSlot = 18; // Include/Samplers.glslh's s_LinearRepeat
		RHI::BindingLayoutDesc layoutDesc;
		layoutDesc.Visibility = RHI::ShaderType::Compute;
		layoutDesc.Bindings = {
			RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0),
			RHI::BindingLayoutItem::Make(RHI::ResourceType::StorageTexture, 1),
			RHI::BindingLayoutItem::Make(RHI::ResourceType::Sampler, SamplerSlot),
			RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, sizeof(Push)) };
		const RHI::BindingLayoutHandle layout = device->CreateBindingLayout(layoutDesc);
		const RHI::ComputePipelineHandle pipeline = CreatePipeline("GpuSpeedTest", layout);
		if (!result || !map || !sampler || !pipeline)
		{
			Log::GetLogger()->warn("GPU speed: not measured, its textures or its pipeline weren't made");
			return std::nullopt;
		}
		RHI::BindingSetDesc setDesc;
		setDesc.Bindings = { RHI::BindingSetItem::Texture(0, map.Get()), RHI::BindingSetItem::StorageTexture(1, result.Get()),
			RHI::BindingSetItem::Sampler(SamplerSlot, sampler.Get()), RHI::BindingSetItem::DrawConstants(0, sizeof(Push)) };
		const RHI::BindingSetHandle set = device->CreateBindingSet(setDesc, layout.Get());
		const double rounds = set ? Run(commandList.Get(), pipeline.Get(), set.Get()) : 0.0;
		if (rounds <= 0.0)
		{
			Log::GetLogger()->warn("GPU speed: not measured, its timers gave no time");
			return std::nullopt;
		}

		double rays = 0.0;
		Hills hills;
		if (device->QueryFeatureSupport(RHI::Feature::RayQuery) && CreateHills(commandList.Get(), hills))
		{
			layoutDesc.Bindings = {
				RHI::BindingLayoutItem::Make(RHI::ResourceType::AccelStruct, 0),
				RHI::BindingLayoutItem::Make(RHI::ResourceType::StorageTexture, 1),
				RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, sizeof(Push)) };
			const RHI::BindingLayoutHandle raysLayout = device->CreateBindingLayout(layoutDesc);
			const RHI::ComputePipelineHandle raysPipeline = CreatePipeline("GpuSpeedTestRays", raysLayout);
			setDesc.Bindings = { RHI::BindingSetItem::AccelStruct(0, hills.Field.Get()), RHI::BindingSetItem::StorageTexture(1, result.Get()),
				RHI::BindingSetItem::DrawConstants(0, sizeof(Push)) };
			const RHI::BindingSetHandle raysSet = raysPipeline ? device->CreateBindingSet(setDesc, raysLayout.Get()) : nullptr;
			rays = raysSet ? Run(commandList.Get(), raysPipeline.Get(), raysSet.Get()) : 0.0;
		}
		device->WaitForIdle();

		RHI::GpuSpeed speed;
		speed.Speed = (float)(rounds / ReferenceRounds * 100.0);
		speed.RayTracingSpeed = (float)(rays / ReferenceRays * 100.0);
		Log::GetLogger()->info("GPU speed: {0:.1f}, ray tracing {1:.1f} (an RTX 3070 Ti has 100): {2:.0f} million rounds and {3:.0f} million rays a second, measured in {4:.2f} s",
			speed.Speed, speed.RayTracingSpeed, rounds, rays, GetSeconds(start));
		return speed;
	}

	RHI::GpuSpeed GetOrMeasure()
	{
		const int used = RHI::GetGpuChoice().Index;
		if (used < 0 || used >= (int)RHI::GetGpus().size() || RHI::GetGpus()[used].Kind == RHI::GpuKind::Software)
		{
			return {};
		}
		const RHI::GpuDescription& gpu = RHI::GetGpus()[used];
		if (const std::optional<RHI::GpuSpeed> kept = RHI::FindGpuSpeed(gpu))
		{
			return *kept;
		}
		// As failed until it is done: should the driver crash in the test, the next start goes on without it
		RHI::GpuSpeed failed;
		failed.Failed = true;
		RHI::KeepGpuSpeed(gpu, failed);
		const std::optional<RHI::GpuSpeed> measured = Measure();
		if (measured)
		{
			RHI::KeepGpuSpeed(gpu, *measured);
		}
		else
		{
			RHI::ForgetGpuSpeed(gpu);
		}
		return measured.value_or(RHI::GpuSpeed());
	}
}
