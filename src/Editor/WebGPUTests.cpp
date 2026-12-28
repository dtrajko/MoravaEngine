#include "WebGPUTests.h"

#include "RHIResourceTests.h"

#include "Core/Application.h"
#include "Core/Log.h"

#if defined(GRAPHICS_API_WEBGPU)
#include "Assets/ShaderCompile.h"
#include "Platform/RHI/RHIShader.h"
#include "RHI/RHIDevice.h"
#include "RHI/WebGPU/WebGPURHI.h"
#include "Renderer/ShaderSource.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <thread>
#include <vector>
#endif


namespace WebGPUTests
{
	bool IsAsked(const ApplicationCommandLine& options)
	{
		return !options.WebGPUTest.empty() || !options.WebGPUShaders.empty() || !options.WebGPUResources.empty() || !options.WebGPUWindow.empty();
	}

#if defined(GRAPHICS_API_WEBGPU)
	static RHI::Device* CreateDevice(const ApplicationCommandLine& options, const std::string& nativeAPI, GLFWwindow* window)
	{
		RHI::WebGPU::SetNativeAPI(nativeAPI);
		RHI::DeviceDesc desc;
		desc.GraphicsAPI = RHI::GraphicsAPI::WEBGPU;
		desc.EnableValidation = options.Validation;
		desc.WindowHandle = window;
		if (window)
		{
			int width = 0, height = 0;
			glfwGetFramebufferSize(window, &width, &height);
			desc.Swapchain.BackBufferWidth = (uint32_t)width;
			desc.Swapchain.BackBufferHeight = (uint32_t)height;
		}
		return RHI::CreateDevice(desc);
	}

	// ---- Every shader

	// The shaders not on WebGPU yet, with the phase that brings them: arrays of textures, which WGSL doesn't have
	static const char* s_LaterShaders[] = { "Renderer2D.glsl", "Renderer2D_Text.glsl" };

	static bool TestShaders(RHI::Device* device)
	{
		struct Item
		{
			std::string Path, Name, Error, NotFor;   // NotFor: why it isn't made for WebGPU, which is no error
			std::map<RHI::ShaderType, std::string> Stages;
		};
		std::vector<Item> items;
		for (const auto& entry : std::filesystem::directory_iterator("Resources/Shaders"))
		{
			if (entry.path().extension() == ".glsl")
			{
				Item& item = items.emplace_back();
				item.Path = entry.path().generic_string();
				item.Name = entry.path().filename().string();
			}
		}

		// Compiled on every processor; WebGPU's device is used by one thread
		std::atomic<size_t> next = 0;
		auto work = [&]
		{
			for (size_t i = next++; i < items.size(); i = next++)
			{
				Item& item = items[i];
				std::string source;
				ShaderSource::ReadTextFile(item.Path, source);
				std::string all = source; // (with its includes: they bring the extensions too)
				for (const std::filesystem::path& include : ShaderSource::GetIncludes(item.Path))
				{
					std::string text;
					ShaderSource::ReadTextFile(include, text);
					all += text;
				}
				if (all.find("GL_EXT_ray_query") != std::string::npos || item.Name == "RayTracingSkinning.glsl")
				{
					item.NotFor = "ray tracing";
				}
				else if (std::find(std::begin(s_LaterShaders), std::end(s_LaterShaders), item.Name) != std::end(s_LaterShaders))
				{
					item.NotFor = "an array of textures: with its pass, W2";
				}
				else if (!RHIShader::GetWGSL(item.Path, item.Stages, item.Error))
				{
					item.NotFor = ShaderCompile::CompilesForVulkan(item.Path) ? "" : "OpenGL only";
				}
				else if (source.find("DRAW_CONSTANTS") != std::string::npos)
				{
					const std::string difference = ShaderCompile::CompareDrawConstants(item.Path);
					item.Error = difference.empty() ? "" : "its draw constants are at other places than Vulkan's: " + difference;
				}
			}
		};
		std::vector<std::thread> threads(std::max(1u, std::thread::hardware_concurrency()));
		for (std::thread& thread : threads)
		{
			thread = std::thread(work);
		}
		for (std::thread& thread : threads)
		{
			thread.join();
		}

		uint32_t good = 0, stages = 0, failed = 0, notFor = 0;
		for (const Item& item : items)
		{
			if (!item.NotFor.empty())
			{
				Log::GetLogger()->info("  not for WebGPU: {0} ({1})", item.Name, item.NotFor);
				notFor++;
				continue;
			}
			std::string error = item.Error;
			for (const auto& [stage, wgsl] : item.Stages)
			{
				RHI::ShaderDesc desc;
				desc.ShaderType = stage;
				desc.DebugName = item.Name;
				if (error.empty() && !device->CreateShader(desc, wgsl.data(), wgsl.size()))
				{
					error = "WebGPU refused it";
				}
				stages++;
			}
			good += error.empty() ? 1 : 0;
			failed += error.empty() ? 0 : 1;
			if (!error.empty())
			{
				Log::GetLogger()->error("  {0}: {1}", item.Name, error);
			}
		}
		Log::GetLogger()->info("WebGPU shaders: {0} good ({1} stages), {2} failed, {3} not for WebGPU", good, stages, failed, notFor);
		return failed == 0 && good > 0;
	}

	// ---- The window

	static RHI::ShaderHandle LoadShader(RHI::Device* device, const std::string& name, RHI::ShaderType stage)
	{
		std::map<RHI::ShaderType, std::string> stages;
		std::string error;
		if (!RHIShader::GetWGSL("Resources/Shaders/" + name, stages, error) || stages.find(stage) == stages.end())
		{
			Log::GetLogger()->error("WebGPU window: shader '{0}': {1}", name, error.empty() ? "it has no such stage" : error);
			return nullptr;
		}
		RHI::ShaderDesc desc;
		desc.ShaderType = stage;
		desc.DebugName = name;
		return device->CreateShader(desc, stages[stage].data(), stages[stage].size());
	}

	/**
	 * The engine's sky by its own shaders: PreethamSky.glsl computes it into a cube map, Skybox.glsl draws that into an HDR
	 * image, ViewportComposite.glsl (the editor's last pass: exposure, tonemapping, gamma) into the window's back buffer.
	 */
	class SkyDrawing
	{
	public:
		bool Create(RHI::Device* device)
		{
			using namespace RHI;
			m_Device = device;
			TextureDesc cube;
			cube.Width = cube.Height = CubeSize;
			cube.ArraySize = 6;
			cube.Dimension = TextureDimension::TextureCube;
			cube.Format = Format::RGBA32_FLOAT;
			cube.IsStorage = true;
			cube.DebugName = "sky";
			m_Cube = device->CreateTexture(cube);
			TextureDesc black;
			black.Format = Format::RGBA8_UNORM;
			black.DebugName = "black";
			m_Black = device->CreateTexture(black);

			SamplerDesc sampler;
			m_LinearClamp = device->CreateSampler(sampler);
			sampler.AddressU = sampler.AddressV = sampler.AddressW = SamplerAddressMode::Wrap;
			m_LinearRepeat = device->CreateSampler(sampler);
			sampler = SamplerDesc();
			sampler.MinFilter = sampler.MagFilter = sampler.MipFilter = false;
			m_NearestClamp = device->CreateSampler(sampler);

			// A quad over the whole target: position and texture coordinates, as the renderer's
			static const float vertices[] = {
				-1, -1, 0, 0, 0,   1, -1, 0, 1, 0,   1, 1, 0, 1, 1,
				-1, -1, 0, 0, 0,   1, 1, 0, 1, 1,   -1, 1, 0, 0, 1 };
			BufferDesc buffer;
			buffer.ByteSize = sizeof(vertices);
			buffer.IsVertexBuffer = true;
			buffer.DebugName = "quad";
			m_Quad = device->CreateBuffer(buffer);
			buffer = BufferDesc();
			buffer.ByteSize = 2 * sizeof(glm::mat4);
			buffer.IsConstantBuffer = true;
			buffer.DebugName = "camera";
			m_Camera = device->CreateBuffer(buffer);
			if (!m_Cube || !m_Black || !m_LinearClamp || !m_LinearRepeat || !m_NearestClamp || !m_Quad || !m_Camera)
			{
				return false;
			}

			// The sky, once
			BindingLayoutDesc layout;
			layout.Visibility = ShaderType::Compute;
			layout.Bindings = { BindingLayoutItem::Make(ResourceType::StorageTexture, 0), BindingLayoutItem::Make(ResourceType::DrawConstants, 0, sizeof(glm::vec4)) };
			BindingLayoutHandle computeLayout = device->CreateBindingLayout(layout);
			BindingSetDesc set;
			set.Bindings = { BindingSetItem::StorageTexture(0, m_Cube.Get()), BindingSetItem::DrawConstants(0, sizeof(glm::vec4)) };
			BindingSetHandle computeSet = device->CreateBindingSet(set, computeLayout.Get());
			ComputePipelineDesc compute;
			compute.CS = LoadShader(device, "PreethamSky.glsl", ShaderType::Compute);
			compute.BindingLayouts = { computeLayout };
			ComputePipelineHandle computePipeline = compute.CS ? device->CreateComputePipeline(compute) : nullptr;
			if (!computePipeline)
			{
				return false;
			}
			CommandListHandle commands = device->CreateCommandList();
			commands->Open();
			commands->WriteBuffer(m_Quad.Get(), vertices, sizeof(vertices));
			commands->ClearTextureFloat(m_Black.Get(), AllSubresources, Color(0.0f, 0.0f, 0.0f, 0.0f));
			ComputeState computeState;
			computeState.Pipeline = computePipeline.Get();
			computeState.Bindings = { computeSet.Get() };
			commands->SetComputeState(computeState);
			const glm::vec4 sky(2.0f, 0.0f, 1.25f, 0.0f); // turbidity, the sun's azimuth and inclination (0: overhead)
			commands->SetDrawConstants(sky);
			commands->Dispatch(CubeSize / 32, CubeSize / 32, 6);
			commands->Close();
			device->ExecuteCommandList(commands.Get());

			m_SkyLayout = CreateLayout({ BindingLayoutItem::Make(ResourceType::ConstantBuffer, 0), BindingLayoutItem::Make(ResourceType::Texture, 1),
				BindingLayoutItem::Make(ResourceType::Sampler, 18), BindingLayoutItem::Make(ResourceType::DrawConstants, 0, sizeof(SkyConstants)) });
			set.Bindings = { BindingSetItem::ConstantBuffer(0, m_Camera.Get()), BindingSetItem::Texture(1, m_Cube.Get()),
				BindingSetItem::Sampler(18, m_LinearRepeat.Get()), BindingSetItem::DrawConstants(0, sizeof(SkyConstants)) };
			m_SkySet = device->CreateBindingSet(set, m_SkyLayout.Get());
			m_SkyPipeline = CreatePipeline("Skybox.glsl", m_SkyLayout.Get(), Format::RGBA16_FLOAT);

			std::vector<BindingLayoutItem> items;
			for (uint32_t slot = 0; slot < CompositeTextures; slot++)
			{
				items.push_back(BindingLayoutItem::Make(ResourceType::Texture, slot));
			}
			for (uint32_t slot : { 18u, 19u, 20u })
			{
				items.push_back(BindingLayoutItem::Make(ResourceType::Sampler, slot));
			}
			items.push_back(BindingLayoutItem::Make(ResourceType::DrawConstants, 0, sizeof(CompositeConstants)));
			m_CompositeLayout = CreateLayout(items);
			m_CompositePipeline = CreatePipeline("ViewportComposite.glsl", m_CompositeLayout.Get(), device->GetSwapchain()->GetDesc().BackBufferFormat);
			return m_SkySet && m_SkyPipeline && m_CompositePipeline;
		}

		// yaw: radians. readback: a copy of the back buffer (null: none)
		bool Draw(RHI::CommandList* commands, RHI::Texture* backBuffer, float yaw, RHI::StagingTexture* readback)
		{
			using namespace RHI;
			const uint32_t width = backBuffer->GetDesc().Width, height = backBuffer->GetDesc().Height;
			if (!m_Image || m_Image->GetDesc().Width != width || m_Image->GetDesc().Height != height)
			{
				TextureDesc desc;
				desc.Width = width;
				desc.Height = height;
				desc.Format = Format::RGBA16_FLOAT;
				desc.IsRenderTarget = true;
				desc.DebugName = "HDR image";
				m_Image = m_Device->CreateTexture(desc);
				if (!m_Image)
				{
					return false;
				}
				BindingSetDesc set;
				for (uint32_t slot = 0; slot < CompositeTextures; slot++)
				{
					set.Bindings.push_back(BindingSetItem::Texture(slot, slot == 0 ? m_Image.Get() : m_Black.Get()));
				}
				set.Bindings.push_back(BindingSetItem::Sampler(18, m_LinearRepeat.Get()));
				set.Bindings.push_back(BindingSetItem::Sampler(19, m_LinearClamp.Get()));
				set.Bindings.push_back(BindingSetItem::Sampler(20, m_NearestClamp.Get()));
				set.Bindings.push_back(BindingSetItem::DrawConstants(0, sizeof(CompositeConstants)));
				m_CompositeSet = m_Device->CreateBindingSet(set, m_CompositeLayout.Get());
			}

			const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(60.0f), (float)width / (float)height, 0.1f, 100.0f);
			const glm::vec3 forward(std::cos(yaw), 0.35f, std::sin(yaw));
			const glm::mat4 camera[2] = { projection * glm::lookAtRH(glm::vec3(0.0f), forward, glm::vec3(0.0f, 1.0f, 0.0f)), glm::inverse(projection * glm::lookAtRH(glm::vec3(0.0f), forward, glm::vec3(0.0f, 1.0f, 0.0f))) };
			commands->WriteBuffer(m_Camera.Get(), camera, sizeof(camera));

			// The scene's pass with Vulkan's flipped viewport (y up), the composite with a plain one: the two the engine uses
			SkyConstants sky;
			DrawQuad(commands, m_Image.Get(), m_SkyPipeline.Get(), m_SkySet.Get(), true, &sky, sizeof(sky));
			CompositeConstants composite;
			DrawQuad(commands, backBuffer, m_CompositePipeline.Get(), m_CompositeSet.Get(), false, &composite, sizeof(composite));
			if (readback)
			{
				commands->CopyTexture(readback, TextureRegion(), backBuffer, TextureRegion());
			}
			return true;
		}

	private:
		static constexpr uint32_t CubeSize = 512;

		struct SkyConstants
		{
			float TextureLod = 0.0f;
			float Rotation = 0.0f;
			float SunGlow = 1.0f;       // the sky as it is
			float SunDiscRadius = 0.0f;
			glm::vec4 SunDirection = glm::vec4(0.0f);
			glm::vec4 SunDisc = glm::vec4(0.0f);
		};

		static constexpr uint32_t CompositeTextures = 11; // ViewportComposite.glsl's bindings 0 to 10
		struct CompositeConstants
		{
			float Exposure = 1.0f;
			float BloomIntensity = 0.0f;
			float BloomDirtIntensity = 0.0f;
			float OutlineWidth = 0.0f;
			glm::vec4 OutlineColor = glm::vec4(0.0f);
			float HuePreservation = 0.0f;
			float RawScene = 0.0f;
			float DebugView = 0.0f;
			float Padding = 0.0f;
			glm::vec4 DebugParams = glm::vec4(0.0f);
		};

		RHI::BindingLayoutHandle CreateLayout(const std::vector<RHI::BindingLayoutItem>& items)
		{
			RHI::BindingLayoutDesc desc;
			desc.Bindings = items;
			return m_Device->CreateBindingLayout(desc);
		}

		RHI::GraphicsPipelineHandle CreatePipeline(const std::string& shader, RHI::BindingLayout* layout, RHI::Format target)
		{
			using namespace RHI;
			GraphicsPipelineDesc desc;
			desc.VS = LoadShader(m_Device, shader, ShaderType::Vertex);
			desc.FS = LoadShader(m_Device, shader, ShaderType::Fragment);
			if (!desc.VS || !desc.FS)
			{
				return nullptr;
			}
			VertexAttributeDesc attributes[2];
			attributes[0].Name = "a_Position";
			attributes[0].Format = Format::RGB32_FLOAT;
			attributes[1].Name = "a_TexCoord";
			attributes[1].Format = Format::RG32_FLOAT;
			attributes[1].Offset = 3 * sizeof(float);
			attributes[0].ElementStride = attributes[1].ElementStride = 5 * sizeof(float);
			desc.VertexInputLayout = m_Device->CreateVertexInputLayout(attributes, 2, desc.VS.Get());
			desc.RenderState.RasterState.CullMode = RasterCullMode::None;
			desc.RenderState.DepthStencilState.DepthTestEnable = false;
			desc.RenderState.DepthStencilState.DepthWriteEnable = false;
			desc.BindingLayouts = { BindingLayoutHandle(layout) };
			FramebufferInfo framebuffer;
			framebuffer.ColorFormats = { target };
			return m_Device->CreateGraphicsPipeline(desc, framebuffer);
		}

		void DrawQuad(RHI::CommandList* commands, RHI::Texture* target, RHI::GraphicsPipeline* pipeline, RHI::BindingSet* set, bool flipped, const void* constants, size_t size)
		{
			using namespace RHI;
			RenderPassDesc pass;
			pass.DebugName = "sky";
			pass.ColorTargets.resize(1);
			pass.ColorTargets[0].Attachment.Texture = target;
			commands->BeginRenderPass(pass);
			GraphicsState state;
			state.Pipeline = pipeline;
			state.Bindings = { set };
			state.VertexBuffers = { { m_Quad.Get(), 0, 0 } };
			Viewport viewport;
			viewport.MaxX = (float)target->GetDesc().Width;
			(flipped ? viewport.MinY : viewport.MaxY) = (float)target->GetDesc().Height;
			state.Viewport.Viewports = { viewport };
			Rect scissor;
			scissor.MaxX = (int32_t)target->GetDesc().Width;
			scissor.MaxY = (int32_t)target->GetDesc().Height;
			state.Viewport.ScissorRects = { scissor };
			commands->SetGraphicsState(state);
			commands->SetDrawConstants(constants, size);
			DrawArguments draw;
			draw.VertexCount = 6;
			commands->Draw(draw);
			commands->EndRenderPass();
		}

		RHI::Device* m_Device = nullptr;
		RHI::TextureHandle m_Cube, m_Black, m_Image;
		RHI::SamplerHandle m_LinearClamp, m_LinearRepeat, m_NearestClamp;
		RHI::BufferHandle m_Quad, m_Camera;
		RHI::BindingLayoutHandle m_SkyLayout, m_CompositeLayout;
		RHI::BindingSetHandle m_SkySet, m_CompositeSet;
		RHI::GraphicsPipelineHandle m_SkyPipeline, m_CompositePipeline;
	};

	// The first frame as it went to the window: the sky right way up is bluer high in the picture and brighter at the horizon
	static std::string CheckSky(RHI::Device* device, RHI::StagingTexture* readback)
	{
		size_t rowPitch = 0;
		const uint8_t* mapped = (const uint8_t*)device->MapStagingTexture(readback, RHI::TextureRegion(), RHI::CpuAccess::Read, &rowPitch);
		if (!mapped)
		{
			return "the back buffer can't be read";
		}
		const RHI::TextureDesc& desc = readback->GetDesc();
		const bool bgr = desc.Format == RHI::Format::BGRA8_UNORM;
		int color[2][3] = {};
		for (int i = 0; i < 2; i++)
		{
			const uint8_t* texel = mapped + (i == 0 ? desc.Height / 20 : desc.Height * 13 / 20) * rowPitch + (desc.Width / 4) * 4;
			color[i][0] = texel[bgr ? 2 : 0];
			color[i][1] = texel[1];
			color[i][2] = texel[bgr ? 0 : 2];
		}
		device->UnmapStagingTexture(readback);
		Log::GetLogger()->info("WebGPU window: high in the sky {0} {1} {2}, near the horizon {3} {4} {5}", color[0][0], color[0][1], color[0][2], color[1][0], color[1][1], color[1][2]);
		if (color[0][2] <= color[0][0] || color[1][0] + color[1][1] <= color[0][0] + color[0][1])
		{
			return "the picture isn't the sky, or is upside down";
		}
		return {};
	}

	static bool TestWindow(RHI::Device* device, GLFWwindow* window, float seconds)
	{
		SkyDrawing sky;
		if (!sky.Create(device))
		{
			Log::GetLogger()->error("WebGPU window: its resources or pipelines not made");
			return false;
		}
		RHI::Swapchain* swapchain = device->GetSwapchain();
		RHI::CommandListHandle commands = device->CreateCommandList();
		RHI::StagingTextureHandle readback;
		uint32_t frames = 0, skipped = 0;
		int step = 0;
		std::string error;
		const double start = glfwGetTime();
		while (!glfwWindowShouldClose(window) && glfwGetKey(window, GLFW_KEY_ESCAPE) != GLFW_PRESS && error.empty())
		{
			glfwPollEvents();
			const double time = glfwGetTime() - start;
			if (seconds > 0.0f)
			{
				// Unattended: another size, then without VSync
				if (time > seconds)
				{
					break;
				}
				if (step == 0 && time > seconds * 0.4f)
				{
					glfwRestoreWindow(window);
					glfwSetWindowSize(window, 900, 700);
					step = 1;
				}
				if (step == 1 && time > seconds * 0.7f)
				{
					swapchain->SetVSync(false);
					step = 2;
				}
			}
			int width = 0, height = 0;
			glfwGetFramebufferSize(window, &width, &height);
			swapchain->ResizeSwapchain((uint32_t)width, (uint32_t)height);
			if (!swapchain->BeginFrame())
			{
				skipped++;
				std::this_thread::sleep_for(std::chrono::milliseconds(10)); // (minimized)
				continue;
			}
			RHI::Texture* backBuffer = swapchain->GetBackBuffer(swapchain->GetCurrentBackBufferIndex());
			if (frames == 0)
			{
				readback = device->CreateStagingTexture(backBuffer->GetDesc(), RHI::CpuAccess::Read);
			}
			commands->Open();
			if (!sky.Draw(commands.Get(), backBuffer, (float)time * 0.2f + 0.6f, frames == 0 ? readback.Get() : nullptr))
			{
				error = "the frame's image not made";
			}
			commands->Close();
			device->ExecuteCommandList(commands.Get());
			swapchain->Present();
			device->RunGarbageCollection();
			device->WaitForFrameSlot();
			if (frames++ == 0 && error.empty())
			{
				device->WaitForIdle();
				error = readback ? CheckSky(device, readback.Get()) : "no readback";
			}
		}
		const double time = glfwGetTime() - start;
		if (!error.empty())
		{
			Log::GetLogger()->error("WebGPU window: {0}", error);
			return false;
		}
		Log::GetLogger()->info("WebGPU window: {0} frames in {1:.1f} s, {2} skipped; at the end {3} x {4}", frames, time, skipped,
			swapchain->GetDesc().BackBufferWidth, swapchain->GetDesc().BackBufferHeight);
		return frames > 0;
	}

	int Run(const ApplicationCommandLine& options)
	{
		GLFWwindow* window = nullptr;
		if (!options.WebGPUWindow.empty())
		{
			if (!glfwInit())
			{
				Log::GetLogger()->error("WebGPU window: GLFW doesn't start");
				return 1;
			}
			glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
			glfwWindowHint(GLFW_MAXIMIZED, GLFW_TRUE);
			window = glfwCreateWindow(1280, 720, ("MoravaEngine - WebGPU on " + options.WebGPUWindow).c_str(), nullptr, nullptr);
			if (!window)
			{
				Log::GetLogger()->error("WebGPU window: no window");
				glfwTerminate();
				return 1;
			}
		}
		const std::string& api = window ? options.WebGPUWindow : !options.WebGPUShaders.empty() ? options.WebGPUShaders : !options.WebGPUResources.empty() ? options.WebGPUResources : options.WebGPUTest;
		RHI::Device* device = CreateDevice(options, api, window);
		bool passed = device != nullptr;
		if (passed)
		{
			passed = window ? TestWindow(device, window, options.ExitAfterSeconds) : !options.WebGPUShaders.empty() ? TestShaders(device) : !options.WebGPUResources.empty() ? RHIResourceTests::Run(device) : RHI::SelfTest();
			const uint64_t errors = RHI::WebGPU::GetErrorCount(device);
			if (errors > 0)
			{
				Log::GetLogger()->error("WebGPU: {0} errors", errors);
				passed = false;
			}
		}
		RHI::DestroyDevice(device);
		if (window)
		{
			glfwDestroyWindow(window);
			glfwTerminate();
		}
		return passed ? 0 : 1;
	}
#else
	int Run(const ApplicationCommandLine&)
	{
		Log::GetLogger()->error("This build has no WebGPU (cmake -DMORAVA_WEBGPU=ON)");
		return 1;
	}
#endif
}
