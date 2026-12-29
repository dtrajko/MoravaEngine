#include "RHIResourceTests.h"

#if defined(GRAPHICS_API_WEBGPU) || defined(GRAPHICS_API_D3D12)
#include "Assets/TextureCook.h"
#include "Core/Log.h"
#include "Platform/RHI/RHIShader.h"
#include "Platform/RHI/RHITexture.h"
#include "Renderer/Resources/Framebuffer.h"
#include "Renderer/Resources/IndexBuffer.h"
#include "Renderer/Resources/ShaderMaterial.h"
#include "Renderer/Resources/VertexBuffer.h"
#include "Renderer/MaterialBuffer.h"
#include "Renderer/RayTracing.h"
#include "RHI/RHIDevice.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>


namespace RHIResourceTests
{
	// Logs what isn't as expected
	class ResourceChecks
	{
	public:
		void Expect(bool isGood, const std::string& what)
		{
			m_Count++;
			if (!isGood)
			{
				m_Failed++;
				Log::GetLogger()->error("  RHI resources: {0}", what);
			}
		}
		uint32_t GetCount() const { return m_Count; }
		uint32_t GetFailed() const { return m_Failed; }

	private:
		uint32_t m_Count = 0, m_Failed = 0;
	};

	// One level of one layer as the GPU has it, its rows packed (an empty list: not readable)
	static std::vector<uint8_t> ReadBack(RHI::Device* device, RHI::Texture* texture, uint32_t mip = 0, uint32_t slice = 0)
	{
		std::vector<uint8_t> bytes;
		if (!texture)
		{
			return bytes;
		}
		RHI::TextureDesc desc;
		desc.Width = std::max(texture->GetDesc().Width >> mip, 1u);
		desc.Height = std::max(texture->GetDesc().Height >> mip, 1u);
		desc.Format = texture->GetDesc().Format;
		desc.DebugName = "read back";
		RHI::StagingTextureHandle staging = device->CreateStagingTexture(desc, RHI::CpuAccess::Read);
		RHI::TextureRegion region;
		region.MipLevel = mip;
		region.ArraySlice = slice;
		RHI::CommandListHandle commands = device->CreateCommandList();
		commands->Open();
		commands->CopyTexture(staging.Get(), RHI::TextureRegion(), texture, region);
		commands->Close();
		device->ExecuteCommandList(commands.Get());
		device->WaitForIdle();
		size_t rowPitch = 0;
		const uint8_t* mapped = (const uint8_t*)device->MapStagingTexture(staging.Get(), RHI::TextureRegion(), RHI::CpuAccess::Read, &rowPitch);
		if (mapped)
		{
			const size_t rowBytes = (size_t)desc.Width * RHI::GetFormatInfo(desc.Format).BytesPerBlock;
			for (uint32_t row = 0; row < desc.Height; row++)
			{
				bytes.insert(bytes.end(), mapped + row * rowPitch, mapped + row * rowPitch + rowBytes);
			}
			device->UnmapStagingTexture(staging.Get());
		}
		return bytes;
	}

	// A texture drawn into a framebuffer: a quad of the renderer's vertex and index buffers, with the library's Texture.glsl
	class TextureDrawing
	{
	public:
		bool Create(RHI::Device* device, ResourceChecks& checks)
		{
			using namespace RHI;
			m_Device = device;
			m_Shader = ::Shader::Create("Resources/Shaders/Texture.glsl");
			float vertices[] = { -1, -1, 0, 0, 0,   1, -1, 0, 1, 0,   1, 1, 0, 1, 1,   -1, 1, 0, 0, 1 };
			uint32_t indices[] = { 0, 1, 2, 2, 3, 0 };
			m_Vertices = VertexBuffer::Create((uint32_t)sizeof(vertices)); // filled afterwards, the other way filled at once
			m_Vertices->SetData(vertices, sizeof(vertices));
			m_Indices = IndexBuffer::Create(indices, sizeof(indices));
			checks.Expect(m_Vertices->GetRHIBuffer() && m_Indices->GetRHIBuffer() && m_Indices->GetCount() == 6, "the quad's buffers");
			SamplerDesc sampler;
			sampler.AddressU = sampler.AddressV = sampler.AddressW = SamplerAddressMode::Wrap;
			m_Sampler = device->CreateSampler(sampler);
			BindingLayoutDesc layout;
			layout.Bindings = { BindingLayoutItem::Make(ResourceType::Texture, 0), BindingLayoutItem::Make(ResourceType::Sampler, 18) };
			m_Layout = device->CreateBindingLayout(layout);

			GraphicsPipelineDesc desc;
			ShaderHandle* stages[] = { &desc.VS, &desc.FS };
			for (ShaderType stage : { ShaderType::Vertex, ShaderType::Fragment })
			{
				const ShaderBinary binary = m_Shader->GetBinary(stage);
				ShaderDesc shader;
				shader.ShaderType = stage;
				shader.DebugName = m_Shader->GetName();
				*stages[stage == ShaderType::Vertex ? 0 : 1] = binary ? device->CreateShader(shader, binary.Data, binary.Size) : nullptr;
			}
			if (!desc.VS || !desc.FS)
			{
				return false;
			}
			VertexAttributeDesc attributes[2];
			attributes[0].Name = "a_Position";
			attributes[0].Format = Format::RGB32_FLOAT;
			attributes[1].Name = "a_TexCoord";
			attributes[1].Format = Format::RG32_FLOAT;
			attributes[1].Offset = 3 * sizeof(float);
			attributes[0].ElementStride = attributes[1].ElementStride = 5 * sizeof(float);
			desc.VertexInputLayout = device->CreateVertexInputLayout(attributes, 2, desc.VS.Get());
			desc.RenderState.RasterState.CullMode = RasterCullMode::None;
			desc.RenderState.DepthStencilState.DepthTestEnable = false;
			desc.RenderState.DepthStencilState.DepthWriteEnable = false;
			desc.BindingLayouts = { m_Layout };
			FramebufferInfo framebuffer;
			framebuffer.ColorFormats = { Format::RGBA8_UNORM };
			m_Pipeline = device->CreateGraphicsPipeline(desc, framebuffer);
			return m_Pipeline != nullptr;
		}

		// The picture, 4 bytes a pixel
		std::vector<uint8_t> Draw(RHI::Texture* texture, uint32_t width, uint32_t height)
		{
			using namespace RHI;
			if (!m_Framebuffer)
			{
				FramebufferSpecification specification;
				specification.Width = width;
				specification.Height = height;
				specification.DebugName = "resource test";
				m_Framebuffer = ::Framebuffer::Create(specification);
			}
			m_Framebuffer->Resize(width, height);
			BindingSetDesc set;
			set.Bindings = { BindingSetItem::Texture(0, texture), BindingSetItem::Sampler(18, m_Sampler.Get()) };
			BindingSetHandle bindings = m_Device->CreateBindingSet(set, m_Layout.Get());
			if (!texture || !bindings)
			{
				return {};
			}
			CommandListHandle commands = m_Device->CreateCommandList();
			commands->Open();
			RenderPassDesc pass;
			pass.DebugName = "resource test";
			pass.ColorTargets.resize(1);
			pass.ColorTargets[0].Attachment.Texture = m_Framebuffer->GetRHIColorTexture();
			commands->BeginRenderPass(pass);
			GraphicsState state;
			state.Pipeline = m_Pipeline.Get();
			state.Bindings = { bindings.Get() };
			state.VertexBuffers = { { m_Vertices->GetRHIBuffer(), 0, 0 } };
			state.IndexBuffer = { m_Indices->GetRHIBuffer(), Format::R32_UINT, 0 };
			Viewport viewport;
			viewport.MaxX = (float)width;
			viewport.MaxY = (float)height;
			state.Viewport.Viewports = { viewport };
			Rect scissor;
			scissor.MaxX = (int32_t)width;
			scissor.MaxY = (int32_t)height;
			state.Viewport.ScissorRects = { scissor };
			commands->SetGraphicsState(state);
			DrawArguments draw;
			draw.VertexCount = m_Indices->GetCount();
			commands->DrawIndexed(draw);
			commands->EndRenderPass();
			commands->Close();
			m_Device->ExecuteCommandList(commands.Get());
			return ReadBack(m_Device, m_Framebuffer->GetRHIColorTexture());
		}

		Ref<::Framebuffer> GetFramebuffer() { return m_Framebuffer; }

	private:
		RHI::Device* m_Device = nullptr;
		Ref<::Shader> m_Shader;
		Ref<VertexBuffer> m_Vertices;
		Ref<IndexBuffer> m_Indices;
		Ref<::Framebuffer> m_Framebuffer;
		RHI::SamplerHandle m_Sampler;
		RHI::BindingLayoutHandle m_Layout;
		RHI::GraphicsPipelineHandle m_Pipeline;
	};

	// Bytes written into a buffer the GPU still reads (CpuAccess::Write, by a command list of writes alone, as Upload::WriteBuffer
	// makes them in the middle of a frame): what was submitted before sees the old ones, what is submitted after the new ones, the
	// later of two writes on top. Many times, so that the GPU is still busy with the copies
	static void CheckKeptWrites(RHI::Device* device, ResourceChecks& checks)
	{
		using namespace RHI;
		constexpr uint32_t Count = 256 * 1024, Rounds = 24;
		BufferDesc desc;
		desc.ByteSize = Count * sizeof(uint32_t);
		desc.CpuAccess = CpuAccess::Write;
		desc.IsVertexBuffer = true;
		desc.DebugName = "written while it is read";
		BufferHandle source = device->CreateBuffer(desc);
		desc.CpuAccess = CpuAccess::Read;
		desc.IsVertexBuffer = false;
		desc.DebugName = "what each round saw";
		std::vector<BufferHandle> seen;
		CommandListHandle writes = device->CreateCommandList(), copies = device->CreateCommandList();
		std::vector<uint32_t> values(Count);
		for (uint32_t round = 0; round < Rounds; round++)
		{
			std::fill(values.begin(), values.end(), round);
			const uint32_t last = round + 1000;
			writes->Open();
			writes->WriteBuffer(source.Get(), values.data(), (size_t)desc.ByteSize, 0);
			writes->Close();
			device->ExecuteCommandList(writes.Get());
			writes->Open();
			writes->WriteBuffer(source.Get(), &last, sizeof(last), desc.ByteSize - sizeof(last));
			writes->Close();
			device->ExecuteCommandList(writes.Get());
			seen.push_back(device->CreateBuffer(desc));
			copies->Open();
			copies->CopyBuffer(seen.back().Get(), 0, source.Get(), 0, desc.ByteSize);
			copies->Close();
			device->ExecuteCommandList(copies.Get());
		}
		device->WaitForIdle();
		uint32_t wrong = 0;
		for (uint32_t round = 0; round < Rounds; round++)
		{
			const uint32_t* mapped = (const uint32_t*)device->MapBuffer(seen[round].Get(), CpuAccess::Read);
			const bool isGood = mapped && std::all_of(mapped, mapped + Count - 1, [round](uint32_t value) { return value == round; }) && mapped[Count - 1] == round + 1000;
			wrong += isGood ? 0 : 1;
			device->UnmapBuffer(seen[round].Get());
		}
		checks.Expect(wrong == 0, "writes into a buffer the GPU reads: " + std::to_string(wrong) + " of " + std::to_string(Rounds) + " rounds saw other bytes");
	}

	static bool IsNear(const uint8_t* texel, const glm::ivec4& color, int tolerance = 1)
	{
		return std::abs(texel[0] - color.r) <= tolerance && std::abs(texel[1] - color.g) <= tolerance && std::abs(texel[2] - color.b) <= tolerance && std::abs(texel[3] - color.a) <= tolerance;
	}

	// Rays against two quads side by side, with the shader of the ray-traced debug views: what a hit reads (the vertices and
	// indices by their addresses, the material, the array of all textures) and the structures' whole life: built, made smaller, refitted
	static void CheckRayTracing(RHI::Device* device, ResourceChecks& checks, RHI::Texture* quarters)
	{
		using namespace RHI;
		constexpr uint32_t Size = 32;
		Ref<::Shader> shader = ::Shader::Create("Resources/Shaders/RayTracingView.glsl");
		const ShaderBinary binary = shader->GetBinary(ShaderType::Compute);
		BindingLayoutDesc view, scene;
		view.Visibility = scene.Visibility = ShaderType::Compute;
		view.Bindings = { BindingLayoutItem::Make(ResourceType::StorageTexture, 0), BindingLayoutItem::Make(ResourceType::Sampler, 18) };
		scene.RegisterSpace = 3;
		scene.Bindings = { BindingLayoutItem::Make(ResourceType::AccelStruct, 0), BindingLayoutItem::Make(ResourceType::Buffer, 1), BindingLayoutItem::Make(ResourceType::Buffer, 2),
			BindingLayoutItem::Make(ResourceType::DrawConstants, 0, MaxDrawConstantsSize) };
		BindlessLayoutDesc textures;
		textures.Visibility = ShaderType::Compute;
		textures.RegisterSpace = 2;
		textures.MaxCapacity = 64;
		ComputePipelineDesc pipelineDesc;
		pipelineDesc.BindingLayouts = { device->CreateBindingLayout(view), device->CreateBindlessLayout(textures), device->CreateBindingLayout(scene) };
		ShaderDesc shaderDesc;
		shaderDesc.ShaderType = ShaderType::Compute;
		shaderDesc.DebugName = shader->GetName();
		pipelineDesc.CS = binary ? device->CreateShader(shaderDesc, binary.Data, binary.Size) : nullptr;
		ComputePipelineHandle pipeline = pipelineDesc.CS ? device->CreateComputePipeline(pipelineDesc) : nullptr;
		BindlessTableHandle table = device->CreateBindlessTable(pipelineDesc.BindingLayouts[1].Get());
		checks.Expect(pipeline && table, "ray tracing: its pipeline or its table of textures");
		if (!pipeline || !table)
		{
			return;
		}
		constexpr uint32_t TextureElement = 37;
		checks.Expect(device->WriteBindlessTable(table.Get(), BindingSetItem::Texture(TextureElement, quarters)), "ray tracing: a texture written into the table");

		// Both quads in the same buffers, the second after the first, as a model's meshes; their normals differ
		std::vector<Vertex> vertices;
		for (uint32_t quad = 0; quad < 2; quad++)
		{
			for (uint32_t corner = 0; corner < 4; corner++)
			{
				const glm::vec2 place(corner == 1 || corner == 2 ? 1.0f : 0.0f, corner >= 2 ? 1.0f : 0.0f);
				Vertex& vertex = vertices.emplace_back();
				vertex = {};
				vertex.Position = glm::vec3(place * 0.8f - 0.4f, 0.0f);
				vertex.Normal = quad == 0 ? glm::vec3(0.0f, 0.0f, -1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
				vertex.Texcoord = place;
			}
		}
		uint32_t indices[] = { 0, 1, 2, 2, 3, 0,   0, 1, 2, 2, 3, 0 };
		Ref<VertexBuffer> vertexBuffer = VertexBuffer::Create(vertices.data(), (uint32_t)(vertices.size() * sizeof(Vertex)));
		Ref<IndexBuffer> indexBuffer = IndexBuffer::Create(indices, sizeof(indices));
		rt::GeometryDesc quads[2];
		rt::AccelStructHandle structures[2];
		RayTracing::GPUInstance instances[2];
		for (uint32_t i = 0; i < 2; i++)
		{
			rt::GeometryTriangles& triangles = quads[i].Triangles;
			triangles.VertexBuffer = vertexBuffer->GetRHIBuffer();
			triangles.IndexBuffer = indexBuffer->GetRHIBuffer();
			triangles.VertexOffset = i * 4 * sizeof(Vertex);
			triangles.IndexOffset = i * 6 * sizeof(uint32_t);
			triangles.VertexCount = 4;
			triangles.VertexStride = sizeof(Vertex);
			triangles.IndexCount = 6;
			rt::AccelStructDesc desc;
			desc.BottomLevelGeometries = { quads[i] };
			desc.BuildFlags = i == 0 ? rt::AccelStructBuildFlags::PreferFastTrace | rt::AccelStructBuildFlags::AllowCompaction :
				rt::AccelStructBuildFlags::PreferFastBuild | rt::AccelStructBuildFlags::AllowUpdate;
			desc.DebugName = "a quad";
			structures[i] = device->CreateAccelStruct(desc);
			instances[i].VertexAddress = triangles.VertexBuffer->GetShaderAddress() + triangles.VertexOffset;
			instances[i].IndexAddress = triangles.IndexBuffer->GetShaderAddress() + triangles.IndexOffset;
			instances[i].MaterialIndex = i;
		}
		rt::AccelStructDesc topLevelDesc;
		topLevelDesc.IsTopLevel = true;
		topLevelDesc.TopLevelMaxInstances = 2;
		topLevelDesc.DebugName = "both quads";
		rt::AccelStructHandle topLevel = device->CreateAccelStruct(topLevelDesc);
		checks.Expect(structures[0] && structures[1] && topLevel, "ray tracing: acceleration structures");
		if (!structures[0] || !structures[1] || !topLevel)
		{
			return;
		}

		MaterialBuffer::GPUMaterial materials[2];
		materials[0].AlbedoMapIndex = TextureElement;
		materials[1].AlbedoColor = glm::vec4(1.0f, 0.0f, 1.0f, 1.0f);
		BufferDesc bufferDesc;
		bufferDesc.IsStorageBuffer = true;
		bufferDesc.ByteSize = sizeof(instances);
		BufferHandle instanceBuffer = device->CreateBuffer(bufferDesc);
		bufferDesc.ByteSize = sizeof(materials);
		BufferHandle materialBuffer = device->CreateBuffer(bufferDesc);
		TextureDesc pictureDesc;
		pictureDesc.Width = pictureDesc.Height = Size;
		pictureDesc.Format = Format::RGBA8_UNORM;
		pictureDesc.IsStorage = true;
		pictureDesc.DebugName = "ray traced";
		TextureHandle picture = device->CreateTexture(pictureDesc);
		SamplerHandle sampler = device->CreateSampler(SamplerDesc());
		BindingSetDesc set;
		set.Bindings = { BindingSetItem::StorageTexture(0, picture.Get()), BindingSetItem::Sampler(18, sampler.Get()) };
		BindingSetHandle viewSet = device->CreateBindingSet(set, pipelineDesc.BindingLayouts[0].Get());
		set.Bindings = { BindingSetItem::AccelStruct(0, topLevel.Get()), BindingSetItem::Buffer(1, instanceBuffer.Get()), BindingSetItem::Buffer(2, materialBuffer.Get()) };
		BindingSetHandle sceneSet = device->CreateBindingSet(set, pipelineDesc.BindingLayouts[2].Get());

		// The quads left and right of the middle; the camera's rays go straight along z, one a pixel
		auto trace = [&](CommandList* commands, RayTracing::View what)
		{
			rt::InstanceDesc places[2];
			for (uint32_t i = 0; i < 2; i++)
			{
				places[i].Transform[0] = places[i].Transform[5] = places[i].Transform[10] = 1.0f;
				places[i].Transform[3] = i == 0 ? -0.5f : 0.5f;
				places[i].Transform[11] = 0.5f;
				places[i].InstanceID = i;
				places[i].InstanceMask = RayTracing::MaskOpaqueStatic;
				places[i].Flags = rt::InstanceFlags::TriangleCullDisable;
				places[i].BottomLevelAS = structures[i].Get();
			}
			commands->BuildTopLevelAccelStruct(topLevel.Get(), places, 2);
			ComputeState state;
			state.Pipeline = pipeline.Get();
			state.Bindings = { viewSet.Get(), table.Get(), sceneSet.Get() };
			commands->SetComputeState(state);
			RayTracing::ViewPush push;
			push.InverseViewProjection = glm::mat4(1.0f);
			push.Params = glm::ivec4((int)what, (int)RayTracing::MaskOpaque, 0, 0);
			commands->SetDrawConstants(push);
			commands->Dispatch((Size + 7) / 8, (Size + 7) / 8);
			commands->Close();
			device->ExecuteCommandList(commands);
			return ReadBack(device, picture.Get());
		};
		// The picture at a place of -1 to 1
		auto isColor = [&](const std::vector<uint8_t>& pixels, float x, float y, const glm::ivec4& color)
		{
			const uint32_t column = (uint32_t)((x + 1.0f) / 2.0f * Size), row = (uint32_t)((y + 1.0f) / 2.0f * Size);
			return pixels.size() == Size * Size * 4 && IsNear(&pixels[(row * Size + column) * 4], color, 2);
		};
		const glm::ivec4 nothing(0, 0, 0, 255);

		CommandListParameters parameters;
		parameters.DebugName = "ray tracing test";
		CommandListHandle commands = device->CreateCommandList(parameters);
		commands->Open();
		commands->SetEnableAutomaticBarriers(true);
		commands->WriteBuffer(instanceBuffer.Get(), instances, sizeof(instances));
		commands->WriteBuffer(materialBuffer.Get(), materials, sizeof(materials));
		const rt::BottomLevelBuildDesc builds[2] = { { structures[0].Get(), quads[0] }, { structures[1].Get(), quads[1] } };
		commands->BuildBottomLevelAccelStructs(builds, 2);
		std::vector<uint8_t> pixels = trace(commands.Get(), RayTracing::View::Albedo);
		checks.Expect(isColor(pixels, -0.7f, -0.2f, { 255, 0, 0, 255 }) && isColor(pixels, -0.3f, -0.2f, { 0, 255, 0, 255 }) && isColor(pixels, -0.7f, 0.2f, { 0, 0, 255, 255 }) &&
			isColor(pixels, -0.3f, 0.2f, { 186, 186, 186, 255 }), "ray tracing: a hit's texture"); // (half gray to display: 186)
		checks.Expect(isColor(pixels, 0.5f, 0.0f, { 255, 0, 255, 255 }), "ray tracing: a hit's material");
		checks.Expect(isColor(pixels, 0.0f, 0.0f, nothing) && isColor(pixels, 0.5f, 0.7f, nothing), "ray tracing: a ray that hits nothing");

		// Later: the first structure made smaller, the second refitted to vertices moved up by 0.5
		const uint64_t builtSize = structures[0]->GetByteSize();
		for (uint32_t i = 4; i < 8; i++)
		{
			vertices[i].Position.y += 0.5f;
		}
		commands->Open();
		commands->SetEnableAutomaticBarriers(true);
		commands->CompactBottomLevelAccelStructs();
		commands->WriteBuffer(vertexBuffer->GetRHIBuffer(), &vertices[4], 4 * sizeof(Vertex), 4 * sizeof(Vertex));
		const rt::BottomLevelBuildDesc refit = { structures[1].Get(), quads[1], rt::AccelStructBuildFlags::PerformUpdate };
		commands->BuildBottomLevelAccelStructs(&refit, 1);
		pixels = trace(commands.Get(), RayTracing::View::Normals);
		checks.Expect(structures[0]->IsCompacted() && structures[0]->GetByteSize() <= builtSize && !structures[1]->IsCompacted(), "ray tracing: a structure made smaller");
		checks.Expect(isColor(pixels, -0.5f, 0.0f, { 128, 128, 0, 255 }), "ray tracing: the smaller structure, or a hit's normal");
		checks.Expect(isColor(pixels, 0.5f, 0.7f, { 128, 255, 128, 255 }) && isColor(pixels, 0.5f, -0.2f, nothing), "ray tracing: a structure refitted to moved vertices");
	}

	bool Run(RHI::Device* device)
	{
		ResourceChecks checks;
		CheckKeptWrites(device, checks);
		{
			TextureDrawing drawing;
			if (!drawing.Create(device, checks))
			{
				Log::GetLogger()->error("RHI resources: the shader or its pipeline not made");
				return false;
			}

			// Four quarters: red, green, blue, half gray; drawn from each kind of pixels
			const glm::ivec4 quarters[4] = { { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 }, { 128, 128, 128, 255 } };
			std::vector<uint8_t> bytes;
			std::vector<float> floats;
			for (uint32_t i = 0; i < 16; i++)
			{
				const glm::ivec4& color = quarters[(i / 4) / 2 * 2 + (i % 4) / 2];
				for (int c = 0; c < 4; c++)
				{
					bytes.push_back((uint8_t)color[c]);
					floats.push_back((float)color[c] / 255.0f);
				}
			}
			auto checkQuarters = [&](const Ref<Texture2D>& texture, int gray, const std::string& name)
			{
				const std::vector<uint8_t> picture = drawing.Draw(texture->GetRHITexture(), 32, 32);
				bool isGood = picture.size() == 32 * 32 * 4;
				for (uint32_t i = 0; i < 4 && isGood; i++)
				{
					const glm::ivec4 color = i == 3 ? glm::ivec4(gray, gray, gray, 255) : quarters[i];
					isGood = IsNear(&picture[((i / 2 * 16 + 8) * 32 + i % 2 * 16 + 8) * 4], color);
				}
				checks.Expect(isGood, name + ": drawn wrong");
			};
			Ref<Texture2D> rgba = Texture2D::Create(ImageFormat::RGBA, 4, 4, bytes.data());
			checkQuarters(rgba, 128, "a texture of 8-bit pixels");
			checkQuarters(Texture2D::Create(ImageFormat::SRGB, 4, 4, bytes.data()), 55, "an sRGB texture"); // (128 in sRGB is 0.216)
			checkQuarters(Texture2D::Create(ImageFormat::RGBA32F, 4, 4, floats.data()), 128, "a texture of 32-bit floats");
			checks.Expect(rgba->GetMipLevelCount() == 3 && rgba->GetMipSize(1).first == 2, "a texture's mip levels");
			const std::vector<uint8_t> smallest = ReadBack(device, rgba->GetRHITexture(), 2);
			checks.Expect(smallest.size() == 4 && IsNear(smallest.data(), { 96, 96, 96, 255 }, 2), "a texture's smallest mip level isn't its average");
			checks.Expect(rgba->GetWriteableBuffer().Size == bytes.size() && std::memcmp(rgba->GetWriteableBuffer().Data, bytes.data(), bytes.size()) == 0, "a texture's kept pixels");

			if (RayTracing::IsSupported())
			{
				CheckRayTracing(device, checks, rgba->GetRHITexture());
			}
			else
			{
				Log::GetLogger()->info("  RHI resources: no ray tracing on this device");
			}

			// A file, at its own size: every pixel as it was read. And one of floats
			Ref<Texture2D> file = Texture2D::Create("Textures/crate.png", false);
			const std::vector<uint8_t> picture = drawing.Draw(file->GetRHITexture(), file->GetWidth(), file->GetHeight());
			const uint8_t* pixels = (const uint8_t*)file->GetWriteableBuffer().Data;
			uint32_t different = picture.size() == file->GetWriteableBuffer().Size ? 0 : 1;
			for (size_t i = 0; i < picture.size() && different == 0; i++)
			{
				different += std::abs(picture[i] - pixels[i]) > 1 ? 1 : 0;
			}
			checks.Expect(different == 0, "a texture from a file: its picture isn't the file's");
			Ref<Texture2D> hdr = Texture2D::Create("Textures/HDR/greenwich_park_02_1k.hdr", false);
			checks.Expect(hdr->GetFormat() == ImageFormat::RGBA32F && hdr->GetRHITexture() && hdr->GetMipLevelCount() > 1, "an HDR texture from a file");

			// Compressed blocks: BC5 of one color, 8 x 8 with all its levels
			TextureCook::CookedTexture cooked;
			cooked.Format = TextureCook::BlockFormat::BC5;
			cooked.Width = cooked.Height = 8;
			cooked.Average = glm::vec4(0.25f);
			for (uint32_t size : { 8u, 4u, 2u, 1u })
			{
				const uint32_t blocks = (size + 3) / 4 * ((size + 3) / 4);
				cooked.Levels.push_back({ size, size, cooked.Bytes.size(), blocks * 16 });
				for (uint32_t i = 0; i < blocks; i++)
				{
					const uint8_t block[16] = { 200, 200, 0, 0, 0, 0, 0, 0, 50, 50 };
					cooked.Bytes.insert(cooked.Bytes.end(), std::begin(block), std::end(block));
				}
			}
			if (RHITexture2D::IsSupported(cooked))
			{
				Ref<RHITexture2D> compressed = Ref<RHITexture2D>::Create("cooked", cooked);
				const std::vector<uint8_t> blocks = drawing.Draw(compressed->GetRHITexture(), 2, 2); // (from a smaller level)
				glm::vec4 average(0.0f);
				checks.Expect(blocks.size() == 16 && IsNear(blocks.data(), { 200, 50, 0, 255 }), "a cooked texture: drawn wrong");
				checks.Expect(compressed->GetCookedAverageColor(average) && average.x == 0.25f && compressed->GetMipLevelCount() == 4, "a cooked texture's average and levels");
				cooked.Width = 6;
				checks.Expect(!RHITexture2D::IsSupported(cooked), "a cooked texture of 6 x 8 should be decoded");
			}
			else
			{
				Log::GetLogger()->info("  RHI resources: no compressed textures on this device");
			}

			// A cube of one color a face
			std::vector<uint32_t> faces;
			for (uint32_t face = 0; face < 6; face++)
			{
				faces.insert(faces.end(), 4, 0xff000000u | (face + 1) * 40);
			}
			Ref<TextureCube> cube = TextureCube::Create(ImageFormat::RGBA, 2, 2, faces.data());
			for (uint32_t face = 0; face < 6; face++)
			{
				const std::vector<uint8_t> texels = ReadBack(device, cube->GetRHITexture(), 0, face);
				checks.Expect(texels.size() == 16 && IsNear(&texels[12], { (int)(face + 1) * 40, 0, 0, 255 }, 0), "a cube map's face " + std::to_string(face));
			}

			// The framebuffers, as the scene's: HDR, its depth sampled
			FramebufferSpecification specification;
			specification.Width = 64;
			specification.Height = 32;
			specification.CopySource = true;
			specification.Attachments = { ImageFormat::RGBA32F, ImageFormat::Depth };
			Ref<::Framebuffer> framebuffer = ::Framebuffer::Create(specification);
			int resized = 0;
			framebuffer->AddResizeCallback([&resized](Ref<::Framebuffer>) { resized++; });
			framebuffer->Resize(0, 10);
			framebuffer->Resize(64, 32);
			framebuffer->Resize(20, 10);
			checks.Expect(resized == 1 && framebuffer->GetWidth() == 20 && framebuffer->GetRHIColorTexture() && framebuffer->GetRHIColorTexture()->GetDesc().Width == 20, "a framebuffer's new size");
			checks.Expect(framebuffer->GetRHIDepthTexture() && RHI::GetFormatInfo(framebuffer->GetRHIDepthTexture()->GetDesc().Format).HasDepth, "a framebuffer's depth");

			// Shaders and materials: the mesh shaders'
			Ref<Shader> mesh = Shader::Create("Resources/Shaders/HazelPBR_Static.glsl"), skinned = Shader::Create("Resources/Shaders/HazelPBR_Anim.glsl");
			checks.Expect(mesh->GetBinary(RHI::ShaderType::Vertex) && mesh->GetBinary(RHI::ShaderType::Fragment) && !mesh->GetBinary(RHI::ShaderType::Compute), "the mesh shader's stages");
			checks.Expect(!mesh->HasSet(2) && skinned->HasSet(2) && skinned->GetConstantBufferSize(0, 2) >= 128 * sizeof(glm::mat4), "the skinned shader's bone matrices");
			Ref<ShaderMaterial> material = ShaderMaterial::Create(mesh, "test");
			material->Set("u_MaterialUniforms.Roughness", 0.25f);
			checks.Expect(material->GetFloat("u_MaterialUniforms.Roughness") == 0.25f && material->Value<float>("u_MaterialUniforms.Metalness") == 0.0f, "a material's values");
			material->Set("u_AlbedoTexture", rgba);
			checks.Expect(material->TryGetTexture2D("u_AlbedoTexture") == rgba && !material->TryGetTexture2D("u_NormalTexture"), "a material's textures");
		}
		// (kept by the engine's lists until it ends: released while the device is there)
		FramebufferPool::GetGlobal()->GetAll().clear();
		Shader::s_AllShaders.clear();
		device->WaitForIdle();
		device->RunGarbageCollection();
		device->WaitForFrameSlot();
		Log::GetLogger()->info("RHI resources: {0} checks, {1} failed", checks.GetCount(), checks.GetFailed());
		return checks.GetFailed() == 0;
	}
}

#endif
