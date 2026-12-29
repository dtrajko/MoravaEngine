#include "D3D12Tests.h"

#include "Core/Application.h"
#include "Core/Log.h"

#if defined(GRAPHICS_API_D3D12)
#include "RHIResourceTests.h"

#include "Assets/ShaderCompile.h"
#include "Platform/RHI/RHIShader.h"
#include "Renderer/ShaderSource.h"
#include "RHI/D3D12/D3D12RHI.h"
#include "RHI/RHIDevice.h"

#include <spirv_cross.hpp>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <map>
#include <thread>
#include <vector>
#endif


namespace D3D12Tests
{
	bool IsAsked(const ApplicationCommandLine& options)
	{
		return options.D3D12Test || options.D3D12Shaders || options.D3D12Resources;
	}

#if defined(GRAPHICS_API_D3D12)
	// ---- A pipeline from a shader's own stages

	static RHI::Format GetAttributeFormat(const spirv_cross::SPIRType& type)
	{
		using RHI::Format;
		static const Format floats[] = { Format::R32_FLOAT, Format::RG32_FLOAT, Format::RGB32_FLOAT, Format::RGBA32_FLOAT };
		static const Format ints[] = { Format::R32_SINT, Format::RG32_SINT, Format::RGB32_SINT, Format::RGBA32_SINT };
		const uint32_t index = std::clamp(type.vecsize, 1u, 4u) - 1;
		return type.basetype == spirv_cross::SPIRType::Int ? ints[index] : floats[index];
	}

	// What the engine's passes give a shader, read from its SPIR-V: the binding layouts, the vertex attributes, the targets.
	// Empty: DirectX 12 took it
	static std::string MakePipeline(RHI::Device* device, const std::string& path, const std::string& name, const std::map<RHI::ShaderType, std::string>& stages)
	{
		using namespace RHI;
		std::vector<uint8_t> cooked;
		std::string error;
		if (!RHIShader::Cook(path, cooked, error))
		{
			return error;
		}
		std::map<uint32_t, std::map<std::pair<bool, uint32_t>, BindingLayoutItem>> sets; // by slot, the samplers apart
		std::map<uint32_t, BindlessLayoutDesc> tables;
		uint32_t drawConstants = 0;
		std::vector<VertexAttributeDesc> attributes;
		std::map<uint32_t, Format> targets;
		size_t position = sizeof(uint32_t);
		while (position < cooked.size())
		{
			uint32_t header[2] = {}; // (the stage, the words)
			std::memcpy(header, cooked.data() + position, sizeof(header));
			std::vector<uint32_t> words(header[1]);
			std::memcpy(words.data(), cooked.data() + position + sizeof(header), words.size() * sizeof(uint32_t));
			position += sizeof(header) + words.size() * sizeof(uint32_t);

			const spirv_cross::Compiler compiler(std::move(words));
			const spirv_cross::ShaderResources resources = compiler.get_shader_resources();
			auto add = [&](const spirv_cross::SmallVector<spirv_cross::Resource>& declared, ResourceType type)
			{
				for (const spirv_cross::Resource& resource : declared)
				{
					const spirv_cross::SPIRType& declaredType = compiler.get_type(resource.type_id);
					const uint32_t size = declaredType.array.empty() ? 1 : declaredType.array[0];
					const uint32_t slot = compiler.get_decoration(resource.id, spv::DecorationBinding), set = compiler.get_decoration(resource.id, spv::DecorationDescriptorSet);
					if (size == 0) // (an array without a size)
					{
						BindlessLayoutDesc& table = tables[set];
						table.Type = type;
						table.FirstSlot = slot;
						table.RegisterSpace = set;
						table.MaxCapacity = 64;
						continue;
					}
					sets[set][{ type == ResourceType::Sampler, slot }] = BindingLayoutItem::Make(type, slot, size);
				}
			};
			add(resources.uniform_buffers, ResourceType::ConstantBuffer);
			add(resources.separate_images, ResourceType::Texture);
			add(resources.sampled_images, ResourceType::Texture);
			add(resources.sampled_images, ResourceType::Sampler);
			add(resources.separate_samplers, ResourceType::Sampler);
			add(resources.storage_images, ResourceType::StorageTexture);
			add(resources.storage_buffers, ResourceType::StorageBuffer);
			add(resources.acceleration_structures, ResourceType::AccelStruct);
			for (const spirv_cross::Resource& resource : resources.push_constant_buffers)
			{
				drawConstants = std::max(drawConstants, (uint32_t)compiler.get_declared_struct_size(compiler.get_type(resource.base_type_id)));
			}
			if (compiler.get_execution_model() == spv::ExecutionModelVertex)
			{
				for (const spirv_cross::Resource& resource : resources.stage_inputs)
				{
					const spirv_cross::SPIRType& type = compiler.get_type(resource.type_id);
					VertexAttributeDesc& attribute = attributes.emplace_back();
					attribute.Name = resource.name;
					attribute.Format = GetAttributeFormat(type);
					attribute.ArraySize = type.columns * (type.array.empty() ? 1 : type.array[0]);
					attribute.Location = compiler.get_decoration(resource.id, spv::DecorationLocation);
					attribute.ElementStride = 256;
				}
			}
			else if (compiler.get_execution_model() == spv::ExecutionModelFragment)
			{
				for (const spirv_cross::Resource& resource : resources.stage_outputs)
				{
					const spirv_cross::SPIRType& type = compiler.get_type(resource.type_id);
					const Format format = type.basetype == spirv_cross::SPIRType::Float ? (type.vecsize == 1 ? Format::R16_FLOAT : type.vecsize == 2 ? Format::RG16_FLOAT : Format::RGBA16_FLOAT) :
						type.basetype == spirv_cross::SPIRType::UInt ? Format::RGBA32_UINT : Format::RGBA32_SINT;
					const uint32_t count = type.array.empty() ? 1 : type.array[0];
					for (uint32_t i = 0; i < count; i++)
					{
						targets[compiler.get_decoration(resource.id, spv::DecorationLocation) + i] = format;
					}
				}
			}
		}
		std::vector<BindingLayoutHandle> layouts;
		if (drawConstants > 0 && sets.empty())
		{
			sets[0];
		}
		for (const auto& [set, items] : sets)
		{
			BindingLayoutDesc desc;
			desc.RegisterSpace = set;
			for (const auto& [slot, item] : items)
			{
				desc.Bindings.push_back(item);
			}
			if (drawConstants > 0 && layouts.empty())
			{
				desc.Bindings.push_back(BindingLayoutItem::Make(ResourceType::DrawConstants, 0, drawConstants));
			}
			layouts.push_back(device->CreateBindingLayout(desc));
		}
		for (const auto& [set, table] : tables)
		{
			layouts.push_back(device->CreateBindlessLayout(table));
		}
		std::map<ShaderType, ShaderHandle> shaders;
		for (const auto& [stage, dxil] : stages)
		{
			ShaderDesc desc;
			desc.ShaderType = stage;
			desc.DebugName = name;
			shaders[stage] = device->CreateShader(desc, dxil.data(), dxil.size());
			if (!shaders[stage])
			{
				return "no shader of its DXIL";
			}
		}
		if (shaders.count(ShaderType::Compute))
		{
			ComputePipelineDesc desc;
			desc.CS = shaders[ShaderType::Compute];
			desc.BindingLayouts = layouts;
			return device->CreateComputePipeline(desc) ? "" : "no compute pipeline";
		}
		GraphicsPipelineDesc desc;
		desc.VS = shaders[ShaderType::Vertex];
		desc.FS = shaders[ShaderType::Fragment];
		desc.BindingLayouts = layouts;
		desc.VertexInputLayout = device->CreateVertexInputLayout(attributes.data(), (uint32_t)attributes.size(), desc.VS.Get());
		FramebufferInfo framebuffer;
		framebuffer.DepthFormat = Format::D32;
		for (const auto& [location, format] : targets)
		{
			framebuffer.ColorFormats.resize(std::max<size_t>(framebuffer.ColorFormats.size(), location + 1), Format::RGBA16_FLOAT);
			framebuffer.ColorFormats[location] = format;
		}
		return device->CreateGraphicsPipeline(desc, framebuffer) ? "" : "no graphics pipeline";
	}

	static bool TestShaders(RHI::Device* device)
	{
		struct Item
		{
			std::string Path, Name, Error, NotFor;   // NotFor: why it isn't made for DirectX 12, which is no error
			bool TracesRays = false;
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
		std::atomic<size_t> next = 0;
		auto work = [&]
		{
			for (size_t i = next++; i < items.size(); i = next++)
			{
				Item& item = items[i];
				std::string all;
				ShaderSource::ReadTextFile(item.Path, all);
				for (const std::filesystem::path& include : ShaderSource::GetIncludes(item.Path))
				{
					std::string text;
					ShaderSource::ReadTextFile(include, text);
					all += text;
				}
				item.TracesRays = all.find("GL_EXT_ray_query") != std::string::npos;
				if (!RHIShader::GetDXIL(item.Path, item.Stages, item.Error) && !ShaderCompile::CompilesForVulkan(item.Path))
				{
					item.NotFor = "OpenGL only";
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
		for (Item& item : items)
		{
			if (item.NotFor.empty() && item.Error.empty())
			{
				const bool isPossible = !item.TracesRays || device->QueryFeatureSupport(RHI::Feature::RayQuery);
				const uint64_t errors = RHI::D3D12::GetErrorCount(device);
				const std::string error = isPossible ? MakePipeline(device, item.Path, item.Name, item.Stages) : std::string();
				if (!isPossible)
				{
					Log::GetLogger()->info("  its DXIL only: {0} (this GPU doesn't trace rays)", item.Name);
				}
				else if (!error.empty() || RHI::D3D12::GetErrorCount(device) > errors)
				{
					item.Error = error.empty() ? "the debug layer has something against its pipeline" : error;
				}
			}
			if (!item.NotFor.empty())
			{
				Log::GetLogger()->info("  not for DirectX 12: {0} ({1})", item.Name, item.NotFor);
				notFor++;
			}
			else if (!item.Error.empty())
			{
				Log::GetLogger()->error("  {0}: {1}", item.Name, item.Error);
				failed++;
			}
			else
			{
				good++;
				stages += (uint32_t)item.Stages.size();
			}
		}
		Log::GetLogger()->info("DirectX 12 shaders: {0} good ({1} stages), {2} failed, {3} not for DirectX 12", good, stages, failed, notFor);
		return failed == 0 && good > 0;
	}

	int Run(const ApplicationCommandLine& options)
	{
		RHI::DeviceDesc desc;
		desc.GraphicsAPI = RHI::GraphicsAPI::D3D12;
		desc.EnableValidation = options.Validation;
		RHI::Device* device = RHI::CreateDevice(desc);
		bool passed = device != nullptr;
		if (passed)
		{
			passed = options.D3D12Shaders ? TestShaders(device) : options.D3D12Resources ? RHIResourceTests::Run(device) : RHI::SelfTest();
			device->WaitForIdle();
			const uint64_t errors = RHI::D3D12::GetErrorCount(device);
			if (errors > 0)
			{
				Log::GetLogger()->error("DirectX 12: {0} errors", errors);
				passed = false;
			}
		}
		RHI::DestroyDevice(device);
		return passed ? 0 : 1;
	}
#else
	int Run(const ApplicationCommandLine&)
	{
		Log::GetLogger()->error("This build has no DirectX 12 (CMake: -DMORAVA_D3D12=ON)");
		return 1;
	}
#endif
}
