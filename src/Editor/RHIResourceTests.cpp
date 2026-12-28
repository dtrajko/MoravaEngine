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

	static bool IsNear(const uint8_t* texel, const glm::ivec4& color, int tolerance = 1)
	{
		return std::abs(texel[0] - color.r) <= tolerance && std::abs(texel[1] - color.g) <= tolerance && std::abs(texel[2] - color.b) <= tolerance && std::abs(texel[3] - color.a) <= tolerance;
	}

	bool Run(RHI::Device* device)
	{
		ResourceChecks checks;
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
