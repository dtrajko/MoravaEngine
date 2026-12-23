// The engine's parts together in a browser: its pack reader and cooked models (its own sources), Jolt, miniaudio and WebGPU,
// and a mesh turned by a C# script. Nothing may block here: what WebGPU answers comes later, so the test goes on in the frame loop.
#include "Spike.h"

#include "Assets/AssetFiles.h"
#include "Assets/ModelCook.h"
#include "Core/Log.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <miniaudio.h>
#include <webgpu/webgpu_cpp.h>

#include <emscripten.h>
#include <emscripten/heap.h>
#include <emscripten/html5.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

extern "C" void* SpikeScriptCreateSpinner();
extern "C" void SpikeScriptUpdate(void* script, float dt, float rotation[4]);

namespace
{
	constexpr int BoxCount = 200, DrawCount = 2000, FramesPerMode = 120, WarmUpFrames = 30;
	constexpr uint32_t ConstantsSize = 128, ConstantsStride = 256, ParticleCount = 100000;

	double Now() { return emscripten_get_now(); }

	// ---- Physics: 200 boxes on a floor, one thread

	namespace Layers { constexpr JPH::ObjectLayer Static = 0, Moving = 1; }
	struct BroadPhase final : JPH::BroadPhaseLayerInterface
	{
		JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
		JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override { return JPH::BroadPhaseLayer((JPH::BroadPhaseLayer::Type)layer); }
	} s_BroadPhase;
	struct ObjectVsBroadPhase final : JPH::ObjectVsBroadPhaseLayerFilter
	{
		bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override { return a == Layers::Moving || b == JPH::BroadPhaseLayer(1); }
	} s_ObjectVsBroadPhase;
	struct ObjectPairs final : JPH::ObjectLayerPairFilter
	{
		bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override { return a == Layers::Moving || b == Layers::Moving; }
	} s_ObjectPairs;

	std::unique_ptr<JPH::PhysicsSystem> s_Physics;
	std::unique_ptr<JPH::TempAllocatorImpl> s_TempAllocator;
	std::unique_ptr<JPH::JobSystemSingleThreaded> s_Jobs;
	std::vector<JPH::BodyID> s_Boxes;
	double s_PhysicsMs = 0.0, s_PhysicsWorst = 0.0;
	int s_PhysicsSteps = 0;

	void StartPhysics()
	{
		JPH::RegisterDefaultAllocator();
		JPH::Factory::sInstance = new JPH::Factory();
		JPH::RegisterTypes();
		s_TempAllocator = std::make_unique<JPH::TempAllocatorImpl>(16 * 1024 * 1024);
		s_Jobs = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
		s_Physics = std::make_unique<JPH::PhysicsSystem>();
		s_Physics->Init(1024, 0, 4096, 4096, s_BroadPhase, s_ObjectVsBroadPhase, s_ObjectPairs);
		JPH::BodyInterface& bodies = s_Physics->GetBodyInterface();
		bodies.CreateAndAddBody(JPH::BodyCreationSettings(new JPH::BoxShape(JPH::Vec3(50, 1, 50)), JPH::RVec3(0, -1, 0), JPH::Quat::sIdentity(),
			JPH::EMotionType::Static, Layers::Static), JPH::EActivation::DontActivate);
		for (int i = 0; i < BoxCount; i++)
			s_Boxes.push_back(bodies.CreateAndAddBody(JPH::BodyCreationSettings(new JPH::BoxShape(JPH::Vec3::sReplicate(0.5f)),
				JPH::RVec3((i % 5) * 1.1f - 2.2f + 0.05f * (i % 3), 1.0f + (i / 25) * 1.3f, ((i / 5) % 5) * 1.1f - 2.2f), JPH::Quat::sIdentity(),
				JPH::EMotionType::Dynamic, Layers::Moving), JPH::EActivation::Activate));
	}

	void StepPhysics()
	{
		double start = Now();
		s_Physics->Update(1.0f / 60.0f, 1, s_TempAllocator.get(), s_Jobs.get());
		double ms = Now() - start;
		s_PhysicsMs += ms;
		s_PhysicsWorst = std::max(s_PhysicsWorst, ms);
		s_PhysicsSteps++;
	}

	// ---- Sound: miniaudio's engine on Web Audio, a sound of the pack

	ma_engine s_Audio;
	ma_decoder s_Decoder;
	ma_sound s_Sound;
	std::vector<uint8_t> s_SoundBytes;
	bool s_AudioStarted = false;

	void StartAudio()
	{
		for (const AssetPack::Entry& entry : AssetFiles::GetPack()->GetEntries())
			if (entry.Path.size() > 4 && (entry.Path.ends_with(".ogg") || entry.Path.ends_with(".wav")) && entry.Size > 200000)
			{
				AssetFiles::Read(entry.Path, s_SoundBytes);
				SpikeLog("  sound: %s, %zu KB", entry.Path.c_str(), s_SoundBytes.size() / 1024);
				break;
			}
		s_AudioStarted = !s_SoundBytes.empty() && ma_engine_init(nullptr, &s_Audio) == MA_SUCCESS &&
			ma_decoder_init_memory(s_SoundBytes.data(), s_SoundBytes.size(), nullptr, &s_Decoder) == MA_SUCCESS &&
			ma_sound_init_from_data_source(&s_Audio, &s_Decoder, 0, nullptr, &s_Sound) == MA_SUCCESS && ma_sound_start(&s_Sound) == MA_SUCCESS;
		SpikeCheck("miniaudio starts on Web Audio", s_AudioStarted);
	}

	// ---- The GPU

	wgpu::Instance s_Instance;
	wgpu::Adapter s_Adapter;
	wgpu::Device s_Device;
	wgpu::Surface s_Surface;
	wgpu::Queue s_Queue;
	wgpu::TextureFormat s_Format = wgpu::TextureFormat::BGRA8Unorm;
	wgpu::Buffer s_Vertices, s_Indices, s_Constants, s_Particles, s_Readback;
	wgpu::RenderPipeline s_RingPipeline, s_IndexedPipeline;
	wgpu::ComputePipeline s_ParticlePipeline;
	wgpu::BindGroup s_RingGroup, s_IndexedGroup, s_ParticleGroup;
	wgpu::TextureView s_Depth;
	int s_GpuErrors = 0;

	ModelData s_Model;
	uint32_t s_VertexCount = 0;
	glm::vec3 s_ModelScale{ 1.0f };
	glm::vec3 s_ModelCenter{ 0.0f };
	void* s_Spinner = nullptr;

	// The engine's size of draw constants: a matrix and what else a mesh needs
	struct DrawData { glm::mat4 Transform; glm::vec4 Color; glm::vec4 Unused[3]; };
	static_assert(sizeof(DrawData) == ConstantsSize);
	std::vector<uint8_t> s_ConstantsData;

	const char* MeshShader = R"(
struct Draw { transform: mat4x4f, color: vec4f, unused: array<vec4f, 3> };
@group(0) @binding(0) var<uniform> draw: Draw;
struct Out { @builtin(position) position: vec4f, @location(0) normal: vec3f, @location(1) color: vec3f };
@vertex fn vs(@location(0) position: vec3f, @location(1) normal: vec3f) -> Out {
	return Out(draw.transform * vec4f(position, 1.0), normal, draw.color.rgb);
}
@fragment fn fs(in: Out) -> @location(0) vec4f {
	let light = 0.25 + 0.75 * max(dot(normalize(in.normal), normalize(vec3f(0.4, 0.8, 0.5))), 0.0);
	return vec4f(in.color * light, 1.0);
}
)";
	// All draws' constants in one storage buffer, each draw finds its own by its instance index: nothing is bound per draw
	const char* IndexedShader = R"(
struct Draw { transform: mat4x4f, color: vec4f, unused: array<vec4f, 7> };
@group(0) @binding(0) var<storage, read> draws: array<Draw>;
struct Out { @builtin(position) position: vec4f, @location(0) normal: vec3f, @location(1) color: vec3f };
@vertex fn vs(@location(0) position: vec3f, @location(1) normal: vec3f, @builtin(instance_index) index: u32) -> Out {
	return Out(draws[index].transform * vec4f(position, 1.0), normal, draws[index].color.rgb);
}
@fragment fn fs(in: Out) -> @location(0) vec4f {
	let light = 0.25 + 0.75 * max(dot(normalize(in.normal), normalize(vec3f(0.4, 0.8, 0.5))), 0.0);
	return vec4f(in.color * light, 1.0);
}
)";
	const char* ParticleShader = R"(
struct Particle { position: vec3f, age: f32, velocity: vec3f, life: f32 };
@group(0) @binding(0) var<storage, read_write> particles: array<Particle>;
@compute @workgroup_size(64) fn cs(@builtin(global_invocation_id) id: vec3u) {
	if (id.x >= arrayLength(&particles)) { return; }
	particles[id.x].velocity.y -= 9.81 / 60.0;
	particles[id.x].position += particles[id.x].velocity / 60.0;
	particles[id.x].age += 1.0;
}
)";

	wgpu::ShaderModule MakeShader(const char* code)
	{
		wgpu::ShaderSourceWGSL wgsl;
		wgsl.code = code;
		wgpu::ShaderModuleDescriptor descriptor;
		descriptor.nextInChain = &wgsl;
		return s_Device.CreateShaderModule(&descriptor);
	}

	wgpu::Buffer MakeBuffer(uint64_t size, wgpu::BufferUsage usage, const void* data = nullptr)
	{
		wgpu::BufferDescriptor descriptor;
		descriptor.size = (size + 3) & ~3ull;
		descriptor.usage = usage | wgpu::BufferUsage::CopyDst;
		wgpu::Buffer buffer = s_Device.CreateBuffer(&descriptor);
		if (data) s_Queue.WriteBuffer(buffer, 0, data, descriptor.size);
		return buffer;
	}

	wgpu::RenderPipeline MakePipeline(const char* code, const wgpu::PipelineLayout& layout)
	{
		wgpu::ShaderModule module = MakeShader(code);
		wgpu::VertexAttribute attributes[2];
		attributes[0].format = wgpu::VertexFormat::Float32x3;
		attributes[0].offset = 0;
		attributes[0].shaderLocation = 0;
		attributes[1].format = wgpu::VertexFormat::Float32x3;
		attributes[1].offset = 12;
		attributes[1].shaderLocation = 1;
		wgpu::VertexBufferLayout vertices;
		vertices.arrayStride = sizeof(Vertex);
		vertices.stepMode = wgpu::VertexStepMode::Vertex;
		vertices.attributeCount = 2;
		vertices.attributes = attributes;
		wgpu::ColorTargetState target;
		target.format = s_Format;
		wgpu::FragmentState fragment;
		fragment.module = module;
		fragment.entryPoint = "fs";
		fragment.targetCount = 1;
		fragment.targets = &target;
		wgpu::DepthStencilState depth;
		depth.format = wgpu::TextureFormat::Depth32Float;
		depth.depthWriteEnabled = wgpu::OptionalBool::True;
		depth.depthCompare = wgpu::CompareFunction::Less;
		wgpu::RenderPipelineDescriptor descriptor;
		descriptor.layout = layout;
		descriptor.vertex.module = module;
		descriptor.vertex.entryPoint = "vs";
		descriptor.vertex.bufferCount = 1;
		descriptor.vertex.buffers = &vertices;
		descriptor.fragment = &fragment;
		descriptor.depthStencil = &depth;
		return s_Device.CreateRenderPipeline(&descriptor);
	}

	void CreateResources()
	{
		s_Queue = s_Device.GetQueue();
		wgpu::EmscriptenSurfaceSourceCanvasHTMLSelector canvas;
		canvas.selector = "#canvas";
		wgpu::SurfaceDescriptor surface;
		surface.nextInChain = &canvas;
		s_Surface = s_Instance.CreateSurface(&surface);
		wgpu::SurfaceConfiguration configuration;
		configuration.device = s_Device;
		configuration.format = s_Format;
		configuration.width = 960;
		configuration.height = 540;
		s_Surface.Configure(&configuration);
		wgpu::TextureDescriptor depth;
		depth.size = { 960, 540, 1 };
		depth.format = wgpu::TextureFormat::Depth32Float;
		depth.usage = wgpu::TextureUsage::RenderAttachment;
		s_Depth = s_Device.CreateTexture(&depth).CreateView();

		s_Vertices = MakeBuffer((uint64_t)s_VertexCount * sizeof(Vertex), wgpu::BufferUsage::Vertex, s_Model.StaticVertices.data());
		s_Indices = MakeBuffer(s_Model.Indices.size() * sizeof(Index), wgpu::BufferUsage::Index, s_Model.Indices.data());
		s_Constants = MakeBuffer(DrawCount * ConstantsStride, wgpu::BufferUsage::Uniform | wgpu::BufferUsage::Storage);
		s_ConstantsData.resize(DrawCount * ConstantsStride);

		wgpu::BindGroupLayoutEntry entry;
		entry.binding = 0;
		entry.visibility = wgpu::ShaderStage::Vertex;
		entry.buffer.type = wgpu::BufferBindingType::Uniform;
		entry.buffer.hasDynamicOffset = true;
		entry.buffer.minBindingSize = ConstantsSize;
		wgpu::BindGroupLayoutDescriptor groupLayout;
		groupLayout.entryCount = 1;
		groupLayout.entries = &entry;
		wgpu::BindGroupLayout ringLayout = s_Device.CreateBindGroupLayout(&groupLayout);
		wgpu::PipelineLayoutDescriptor layout;
		layout.bindGroupLayoutCount = 1;
		layout.bindGroupLayouts = &ringLayout;
		s_RingPipeline = MakePipeline(MeshShader, s_Device.CreatePipelineLayout(&layout));
		wgpu::BindGroupEntry bound;
		bound.binding = 0;
		bound.buffer = s_Constants;
		bound.size = ConstantsSize;
		wgpu::BindGroupDescriptor group;
		group.layout = ringLayout;
		group.entryCount = 1;
		group.entries = &bound;
		s_RingGroup = s_Device.CreateBindGroup(&group);
		s_IndexedPipeline = MakePipeline(IndexedShader, nullptr);
		bound.size = DrawCount * ConstantsStride;
		group.layout = s_IndexedPipeline.GetBindGroupLayout(0);
		s_IndexedGroup = s_Device.CreateBindGroup(&group);

		std::vector<glm::vec4> particles(ParticleCount * 2, glm::vec4(0.0f));
		for (uint32_t i = 0; i < ParticleCount; i++)
			particles[i * 2 + 1] = glm::vec4((float)(i % 7), 10.0f, 0.0f, 5.0f);
		s_Particles = MakeBuffer(ParticleCount * 32, wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopySrc, particles.data());
		s_Readback = MakeBuffer(ParticleCount * 32, wgpu::BufferUsage::MapRead);
		wgpu::ComputePipelineDescriptor compute;
		compute.compute.module = MakeShader(ParticleShader);
		compute.compute.entryPoint = "cs";
		s_ParticlePipeline = s_Device.CreateComputePipeline(&compute);
		bound.buffer = s_Particles;
		bound.size = ParticleCount * 32;
		group.layout = s_ParticlePipeline.GetBindGroupLayout(0);
		s_ParticleGroup = s_Device.CreateBindGroup(&group);
	}

	// ---- The frame loop

	int s_Frame = 0;
	double s_Encode[2] = {}, s_Start[2] = {}, s_End[2] = {};
	enum class Stage { Loading, Running, Reading, Done } s_Stage = Stage::Loading;

	void Draw(int mode, float dt)
	{
		float rotation[4];
		SpikeScriptUpdate(s_Spinner, dt, rotation);
		StepPhysics();

		wgpu::SurfaceTexture target;
		s_Surface.GetCurrentTexture(&target);
		const glm::mat4 view = glm::perspectiveRH_ZO(glm::radians(50.0f), 960.0f / 540.0f, 0.1f, 200.0f) *
			glm::lookAt(glm::vec3(11.0f, 9.0f, 17.0f), glm::vec3(0.0f, 2.5f, 0.0f), glm::vec3(0, 1, 0));
		const glm::mat4 fit = glm::scale(glm::mat4(1.0f), s_ModelScale) * glm::translate(glm::mat4(1.0f), -s_ModelCenter);
		const JPH::BodyInterface& bodies = s_Physics->GetBodyInterface();

		double start = Now();
		for (int i = 0; i < DrawCount; i++)
		{
			glm::mat4 world;
			if (i == 0) // the C# script's mesh
				world = glm::translate(glm::mat4(1.0f), glm::vec3(-7.0f, 3.0f, 4.0f)) *
					glm::mat4_cast(glm::quat(rotation[3], rotation[0], rotation[1], rotation[2])) * glm::scale(glm::mat4(1.0f), glm::vec3(2.5f));
			else if (i <= BoxCount)
			{
				JPH::Mat44 body = bodies.GetWorldTransform(s_Boxes[i - 1]);
				std::memcpy(&world, &body, sizeof(world));
			}
			else // the rest: a field behind
				world = glm::translate(glm::mat4(1.0f), glm::vec3((i % 60) - 30.0f, 0.5f, -8.0f - (i / 60) * 1.2f));
			DrawData data{ view * world * fit, i == 0 ? glm::vec4(1.0f, 0.75f, 0.2f, 1) : i <= BoxCount ? glm::vec4(0.4f + 0.05f * (i % 12), 0.5f, 0.6f, 1) : glm::vec4(0.35f, 0.5f, 0.35f, 1), {} };
			std::memcpy(&s_ConstantsData[i * ConstantsStride], &data, sizeof(data));
		}
		s_Queue.WriteBuffer(s_Constants, 0, s_ConstantsData.data(), s_ConstantsData.size());

		wgpu::CommandEncoder encoder = s_Device.CreateCommandEncoder();
		if (s_Frame <= 60)
		{
			wgpu::ComputePassEncoder pass = encoder.BeginComputePass();
			pass.SetPipeline(s_ParticlePipeline);
			pass.SetBindGroup(0, s_ParticleGroup);
			pass.DispatchWorkgroups((ParticleCount + 63) / 64);
			pass.End();
		}
		wgpu::RenderPassColorAttachment color;
		color.view = target.texture.CreateView();
		color.loadOp = wgpu::LoadOp::Clear;
		color.storeOp = wgpu::StoreOp::Store;
		color.clearValue = { 0.05, 0.07, 0.1, 1.0 };
		wgpu::RenderPassDepthStencilAttachment depth;
		depth.view = s_Depth;
		depth.depthLoadOp = wgpu::LoadOp::Clear;
		depth.depthStoreOp = wgpu::StoreOp::Discard;
		depth.depthClearValue = 1.0f;
		wgpu::RenderPassDescriptor descriptor;
		descriptor.colorAttachmentCount = 1;
		descriptor.colorAttachments = &color;
		descriptor.depthStencilAttachment = &depth;
		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&descriptor);
		pass.SetPipeline(mode == 0 ? s_RingPipeline : s_IndexedPipeline);
		pass.SetVertexBuffer(0, s_Vertices);
		pass.SetIndexBuffer(s_Indices, wgpu::IndexFormat::Uint32);
		const uint32_t indexCount = (uint32_t)s_Model.Indices.size() * 3;
		if (mode == 1)
			pass.SetBindGroup(0, s_IndexedGroup);
		for (int i = 0; i < DrawCount; i++)
		{
			if (mode == 0)
			{
				uint32_t offset = i * ConstantsStride;
				pass.SetBindGroup(0, s_RingGroup, 1, &offset);
			}
			pass.DrawIndexed(indexCount, 1, 0, 0, mode == 0 ? 0 : i);
		}
		pass.End();
		wgpu::CommandBuffer commands = encoder.Finish();
		s_Queue.Submit(1, &commands);
		if (s_Frame == FramesPerMode) // (now: after this task the canvas is given to the browser)
			EM_ASM({ document.getElementById('canvas').toBlob(b => fetch('/shot', { method: 'POST', body: b })); });
		if (s_Frame % (FramesPerMode + WarmUpFrames) >= WarmUpFrames)
			s_Encode[mode] += Now() - start;
	}

	void Finish()
	{
		const char* names[2] = { "a uniform buffer, bound per draw at its offset", "a storage buffer, found by the instance index" };
		for (int mode = 0; mode < 2; mode++)
			SpikeLog("  %d draws, %s: %.2f ms CPU a frame (%.2f us a draw), %.0f fps", DrawCount, names[mode], s_Encode[mode] / FramesPerMode,
				s_Encode[mode] / FramesPerMode / DrawCount * 1000.0, FramesPerMode / (s_End[mode] - s_Start[mode]) * 1000.0);
		SpikeLog("  physics, %d boxes on one thread: %.2f ms a step, the worst %.2f ms", BoxCount, s_PhysicsMs / s_PhysicsSteps, s_PhysicsWorst);
		float lowest = 1e9f;
		for (const JPH::BodyID& box : s_Boxes)
			lowest = std::min(lowest, (float)s_Physics->GetBodyInterface().GetCenterOfMassPosition(box).GetY());
		SpikeCheck("Jolt: the boxes fell and rest on the floor", lowest > 0.4f && lowest < 0.56f);
		if (s_AudioStarted)
		{
			float seconds = 0.0f;
			ma_sound_get_cursor_in_seconds(&s_Sound, &seconds);
			SpikeLog("  sound: played %.2f s", seconds);
			SpikeCheck("miniaudio plays (its cursor moves)", seconds > 0.5f || ma_sound_at_end(&s_Sound));
		}
		SpikeCheck("no WebGPU errors", s_GpuErrors == 0);
		SpikeLog("  heap: %zu MB of WebAssembly memory", emscripten_get_heap_size() / 1048576);
		SpikeLog("ENGINE DONE: %d failures", SpikeFailures());
		EM_ASM({ window.spikeDone(); });
	}

	void Frame()
	{
		s_Instance.ProcessEvents();
		if (s_Stage != Stage::Running)
			return;
		const int perMode = FramesPerMode + WarmUpFrames;
		const int mode = std::min(s_Frame / perMode, 1);
		if (s_Frame % perMode == WarmUpFrames)
			s_Start[mode] = Now();
		s_Frame++;
		Draw(mode, 1.0f / 60.0f);
		if (s_Frame % perMode == 0)
			s_End[mode] = Now();
		if (s_Frame == perMode * 2)
		{
			s_Stage = Stage::Reading;
			wgpu::CommandEncoder encoder = s_Device.CreateCommandEncoder();
			encoder.CopyBufferToBuffer(s_Particles, 0, s_Readback, 0, ParticleCount * 32);
			wgpu::CommandBuffer commands = encoder.Finish();
			s_Queue.Submit(1, &commands);
			s_Readback.MapAsync(wgpu::MapMode::Read, 0, ParticleCount * 32, wgpu::CallbackMode::AllowProcessEvents,
				[](wgpu::MapAsyncStatus status, wgpu::StringView)
				{
					const glm::vec4* particles = status == wgpu::MapAsyncStatus::Success ? (const glm::vec4*)s_Readback.GetConstMappedRange() : nullptr;
					bool right = particles != nullptr;
					for (uint32_t i = 0; right && i < ParticleCount; i += 997) // 60 steps of 1/60 s
						right = particles[i * 2].w == 60.0f && std::abs(particles[i * 2].x - (float)(i % 7)) < 0.001f &&
							std::abs(particles[i * 2 + 1].y - (10.0f - 9.81f)) < 0.001f;
					SpikeCheck("a compute pass: 100,000 particles, read back", right);
					s_Stage = Stage::Done;
					Finish();
				});
		}
	}

	void LoadContent()
	{
		Log::Init();
		std::string error;
		double start = Now();
		bool mounted = AssetFiles::MountPack("/Game.mpak", error);
		SpikeLog("  the pack: %zu entries, mounted in %.0f ms %s", mounted ? AssetFiles::GetPack()->GetEntries().size() : 0, Now() - start, error.c_str());
		SpikeCheck("the engine's AssetPack opens the game's pack", mounted);
		if (!mounted) return;
		int models = 0, failed = 0;
		bool found = false;
		std::string drawn;
		start = Now();
		for (const AssetPack::Entry& entry : AssetFiles::GetPack()->GetEntries())
		{
			if (entry.EntryKind != AssetPack::Kind::Model || entry.Size > 3000000)
				continue;
			ModelData data;
			ModelCook::LoadInfo info;
			if (!ModelCook::Load(entry.Path, data, info, error)) { failed++; continue; }
			models++;
			// Drawn: the ammo box; without one, any small model
			bool crate = entry.Path.find("AmmoBox") != std::string::npos;
			if (!data.Meshes.empty() && !data.IsAnimated && data.Indices.size() * 3 < 20000 && (s_Model.Meshes.empty() || (crate && !found)))
			{
				found = crate;
				drawn = entry.Path;
				s_Model = std::move(data);
			}
		}
		SpikeLog("  %d cooked models read in %.0f ms (%d failed %s)", models, Now() - start, failed, failed ? error.c_str() : "");
		SpikeCheck("the engine's ModelCook reads the cooked models", models > 0 && failed == 0 && !s_Model.Meshes.empty());
		if (s_Model.Meshes.empty()) return;
		s_VertexCount = (uint32_t)s_Model.StaticVertices.size();
		// All its meshes in one draw: their indices from the buffer's start
		for (const ModelMeshData& mesh : s_Model.Meshes)
			for (uint32_t i = mesh.BaseIndex / 3; i < (mesh.BaseIndex + mesh.IndexCount) / 3; i++)
			{
				s_Model.Indices[i].V1 += mesh.BaseVertex;
				s_Model.Indices[i].V2 += mesh.BaseVertex;
				s_Model.Indices[i].V3 += mesh.BaseVertex;
			}
		glm::vec3 low(1e9f), high(-1e9f);
		for (const Vertex& vertex : s_Model.StaticVertices)
		{
			low = glm::min(low, vertex.Position);
			high = glm::max(high, vertex.Position);
		}
		s_ModelCenter = (low + high) * 0.5f;
		s_ModelScale = glm::vec3(1.0f) / glm::max(high - low, glm::vec3(0.001f)); // to a box of 1 m, as the physics has it
		SpikeLog("  drawn: %s, %u vertices, %u indices", drawn.c_str(), s_VertexCount, (uint32_t)s_Model.Indices.size() * 3);
	}
}

extern "C" SPIKE_EXPORT int Spike_EngineTest()
{
	LoadContent();
	StartPhysics();
	if (AssetFiles::GetPack()) StartAudio();
	s_Spinner = SpikeScriptCreateSpinner();

	s_Instance = wgpu::CreateInstance();
	wgpu::RequestAdapterOptions options;
	options.powerPreference = wgpu::PowerPreference::HighPerformance;
	s_Instance.RequestAdapter(&options, wgpu::CallbackMode::AllowProcessEvents, [](wgpu::RequestAdapterStatus status, wgpu::Adapter adapter, wgpu::StringView message)
	{
		SpikeCheck("a WebGPU adapter", status == wgpu::RequestAdapterStatus::Success);
		if (status != wgpu::RequestAdapterStatus::Success) return;
		s_Adapter = std::move(adapter);
		wgpu::Limits limits;
		s_Adapter.GetLimits(&limits);
		SpikeLog("  immediates: %d bytes at most", (int)limits.maxImmediateSize);
		wgpu::DeviceDescriptor descriptor;
		descriptor.SetUncapturedErrorCallback([](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView text)
		{
			if (s_GpuErrors++ < 5) SpikeLog("  WebGPU error: %.*s", (int)std::min<size_t>(text.length, 600), text.data);
		});
		s_Adapter.RequestDevice(&descriptor, wgpu::CallbackMode::AllowProcessEvents, [](wgpu::RequestDeviceStatus deviceStatus, wgpu::Device device, wgpu::StringView)
		{
			SpikeCheck("a WebGPU device", deviceStatus == wgpu::RequestDeviceStatus::Success);
			if (deviceStatus != wgpu::RequestDeviceStatus::Success) return;
			s_Device = std::move(device);
			CreateResources();
			s_Stage = Stage::Running;
		});
	});
	emscripten_set_main_loop(Frame, 0, false);
	return SpikeFailures();
}
