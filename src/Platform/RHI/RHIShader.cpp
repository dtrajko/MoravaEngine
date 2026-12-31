// Before the engine's headers: SPIRV-Cross brings namespace spv into its own, and with the engine's ImageFormat declared
// already, its ImageFormat would be ambiguous
#include <spirv_glsl.hpp>

#include "RHIShader.h"

#include "Assets/AssetFiles.h"
#include "Core/Assertions.h"
#include "Core/Log.h"
#include "Renderer/ShaderSource.h"
#include "RHI/GpuFeatures.h"
#include "RHI/RHIDevice.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>


static RHIShader::SPIRVCompiler s_SPIRVCompiler = nullptr;
static RHIShader::TextCompiler s_WGSLCompiler = nullptr;
static RHIShader::TextCompiler s_DXILCompiler = nullptr;
static std::map<uint32_t, std::vector<RHI::BindingLayoutHandle>> s_DeclaredLayouts; // by set number

static const char* GetStageName(RHI::ShaderType stage)
{
	return stage == RHI::ShaderType::Vertex ? "vertex" : stage == RHI::ShaderType::Fragment ? "fragment" : "compute";
}

// A stage's part of its cached file's name
static const char* GetCacheExtension(RHI::ShaderType stage)
{
	return stage == RHI::ShaderType::Vertex ? ".vert" : stage == RHI::ShaderType::Fragment ? ".frag" : ".comp";
}

RHIShader::RHIShader(const std::string& path, bool forceCompile)
	: m_Path(path), m_Name(std::filesystem::path(path).stem().string())
{
	Reload(forceCompile);
}

size_t RHIShader::GetHash() const
{
	return std::hash<std::string>{}(m_Path);
}

const std::unordered_map<std::string, ShaderResourceDeclaration>& RHIShader::GetResources() const
{
	static const std::unordered_map<std::string, ShaderResourceDeclaration> s_None;
	return s_None;
}

void RHIShader::Reload(bool forceCompile)
{
	StageWords stages;
	std::string error;
	bool isLoaded = false;
	if (AssetFiles::IsPackMounted())
	{
		std::vector<uint8_t> bytes;
		isLoaded = ReadPacked(m_Path, bytes) && ReadCooked(bytes, stages);
		if (!isLoaded)
		{
			error = "it isn't in the pack, or its entry is damaged";
			AssetFiles::NoteFailedFile(m_Path);
		}
	}
	else
	{
		isLoaded = GetSPIRV(m_Path, stages, forceCompile, RHI::GetRendererLevel(), error);
	}
	if (!isLoaded)
	{
		Log::GetLogger()->error("Shader '{0}' could not be loaded: {1}", m_Path, error);
		MORAVA_CORE_ASSERT(false);
		return;
	}

	m_SPIRV = std::move(stages);
	m_Compiled.clear();
	m_IsCompiled = false;
	m_Sets.clear();
	m_DeclaredLayouts.clear();
	m_Buffers.clear();
	for (const auto& [stage, words] : m_SPIRV)
	{
		Reflect(stage, words);
	}
	for (const auto& [set, bindings] : m_Sets)
	{
		MORAVA_CORE_INFO("Descriptor set layout {0} of {1}: {2}", set, m_Name, Describe(bindings));
		if (RHI::BindingLayoutHandle layout = FindDeclaredLayout(set, bindings))
		{
			m_DeclaredLayouts[set] = layout;
		}
	}
}

// ---- The binaries

ShaderBinary RHIShader::GetBinary(RHI::ShaderType stage) const
{
	const RHI::Device* device = RHI::GetDevice();
	if (!device || device->GetGraphicsAPI() == RHI::GraphicsAPI::VULKAN)
	{
		auto words = m_SPIRV.find(stage);
		return words != m_SPIRV.end() ? ShaderBinary{ words->second.data(), words->second.size() * sizeof(uint32_t) } : ShaderBinary();
	}
	if (!m_IsCompiled)
	{
		m_IsCompiled = true;
		const bool isWebGPU = device->GetGraphicsAPI() == RHI::GraphicsAPI::WEBGPU;
		std::string error;
		if (!(isWebGPU ? GetWGSL(m_Path, m_Compiled, error) : GetDXIL(m_Path, m_Compiled, error)))
		{
			m_Compiled.clear();
			Log::GetLogger()->error("Shader '{0}' isn't available on {1}: {2}", m_Path, isWebGPU ? "WebGPU" : "DirectX 12", error);
		}
	}
	auto stageText = m_Compiled.find(stage);
	return stageText != m_Compiled.end() ? ShaderBinary{ stageText->second.data(), stageText->second.size() } : ShaderBinary();
}

void RHIShader::SetCompilers(SPIRVCompiler spirv, TextCompiler wgsl, TextCompiler dxil)
{
	s_SPIRVCompiler = spirv;
	s_WGSLCompiler = wgsl;
	s_DXILCompiler = dxil;
}

bool RHIShader::HasBasicVariant(const std::string& path)
{
	return ShaderSource::Mentions(path, "RENDERER_BASIC");
}

bool RHIShader::NeedsVulkan12(const std::string& path)
{
	return ShaderSource::Mentions(path, "GL_EXT_ray_query") || ShaderSource::Mentions(path, "GL_EXT_scalar_block_layout");
}

// SPIR-V of a newer version than the shader is compiled to: made before the renderer ran on Vulkan 1.1
static bool IsForNewerVulkan(const std::string& path, const std::string& bytes)
{
	constexpr uint32_t SpirV13 = 0x00010300; // Vulkan 1.1's
	uint32_t header[2] = {}; // the magic number, the version
	if (bytes.size() < sizeof(header))
	{
		return false;
	}
	std::memcpy(header, bytes.data(), sizeof(header));
	return header[1] > SpirV13 && !RHIShader::NeedsVulkan12(path);
}

std::string RHIShader::GetBasicPackName(const std::string& path)
{
	return path + ".basic";
}

bool RHIShader::ReadPacked(const std::string& path, std::vector<uint8_t>& bytes)
{
	return (RHI::IsBasicLevel() && AssetFiles::ReadCooked(GetBasicPackName(path), AssetPack::Kind::Shader, bytes)) ||
		AssetFiles::ReadCooked(path, AssetPack::Kind::Shader, bytes);
}

// The Basic level's cached files are beside the normal ones ("..._basic"); most shaders are the same at both and have one
static std::string GetCacheName(const std::string& cachedAs, const std::string& path, RHI::RendererLevel& level)
{
	level = level == RHI::RendererLevel::Basic && RHIShader::HasBasicVariant(path) ? level : RHI::RendererLevel::Normal;
	return level == RHI::RendererLevel::Basic ? cachedAs + "_basic" : cachedAs;
}

// Each stage from the cache beside the shader, or compiled and put there
bool RHIShader::GetSPIRV(const std::string& path, StageWords& stages, bool forceCompile, RHI::RendererLevel level, std::string& error)
{
	const std::string cachedAs = GetCacheName("cached_vulkan", path, level);
	std::string source;
	if (!ShaderSource::ReadTextFile(path, source))
	{
		error = "it can't be read";
		return false;
	}
	const std::filesystem::path file = path;
	for (const auto& [stage, text] : ShaderSource::SplitStages(source))
	{
		const std::filesystem::path cached = file.parent_path() / "cached" / (file.filename().string() + "." + cachedAs + GetCacheExtension(stage));
		std::vector<uint32_t>& words = stages[stage];

		// A cached file older than the shader or a file it includes is ignored, so shader edits take effect; so is one for a
		// newer Vulkan, by whoever can compile it again
		std::string bytes;
		if (!forceCompile && !ShaderSource::IsOlderThanSource(cached, file) && ShaderSource::ReadTextFile(cached, bytes) && !bytes.empty() &&
			bytes.size() % sizeof(uint32_t) == 0 && !(s_SPIRVCompiler && IsForNewerVulkan(path, bytes)))
		{
			words.resize(bytes.size() / sizeof(uint32_t));
			std::memcpy(words.data(), bytes.data(), bytes.size());
			continue;
		}
		if (!s_SPIRVCompiler)
		{
			error = "the shader cache has no current '" + cached.string() + "', and a player doesn't compile shaders (build a pack, or run the editor once)";
			return false;
		}
		if (!s_SPIRVCompiler(text, stage, path, level, words, error))
		{
			return false;
		}
		std::error_code folderError; // (the cache folder is in .gitignore: a fresh clone has none)
		std::filesystem::create_directories(cached.parent_path(), folderError);
		std::ofstream out(cached, std::ios::binary);
		out.write(reinterpret_cast<const char*>(words.data()), (std::streamsize)(words.size() * sizeof(uint32_t)));
		if (!out)
		{
			Log::GetLogger()->warn("Shader cache file '{0}' can't be written; the shader is compiled again next time", cached.string());
		}
	}
	if (stages.empty())
	{
		error = "it has no stages (#type)";
	}
	return !stages.empty();
}

// In a cached WGSL file's first line: another number when what the compiler makes of a shader changes, so older files are made again
static const std::string s_WGSLVersion = "// WGSL 1\n";
static const std::string s_DXILVersion = "// DXIL 2\n"; // (the DXIL follows it)

bool RHIShader::GetWGSL(const std::string& path, std::map<RHI::ShaderType, std::string>& stages, std::string& error, RHI::RendererLevel level)
{
	stages.clear();
	if (AssetFiles::IsPackMounted())
	{
		return GetPacked(path, stages, "WGSL", error);
	}
	return GetCompiled(path, stages, s_WGSLCompiler, "cached_webgpu", "wgsl", s_WGSLVersion, "webgpu", level, error);
}

bool RHIShader::GetDXIL(const std::string& path, std::map<RHI::ShaderType, std::string>& stages, std::string& error, RHI::RendererLevel level)
{
	stages.clear();
	if (AssetFiles::IsPackMounted())
	{
		return GetPacked(path, stages, "DXIL", error);
	}
	if (!GetCompiled(path, stages, s_DXILCompiler, "cached_d3d12", "dxil", s_DXILVersion, "d3d12", level, error))
	{
		return false;
	}
	for (auto& [stage, dxil] : stages)
	{
		dxil.erase(0, s_DXILVersion.size());
	}
	return true;
}

// What CookCompiled put into the pack (the project's Build.GraphicsAPI says which of the two it is)
bool RHIShader::GetPacked(const std::string& path, std::map<RHI::ShaderType, std::string>& stages, const char* what, std::string& error)
{
	std::vector<uint8_t> bytes;
	StageWords spirv;
	if (!ReadPacked(path, bytes) || !ReadCooked(bytes, spirv, &stages) || stages.empty())
	{
		stages.clear();
		error = std::string("the pack has no ") + what + " of it";
		return false;
	}
	return true;
}

bool RHIShader::GetCompiled(const std::string& path, std::map<RHI::ShaderType, std::string>& stages, TextCompiler compiler, const std::string& cachedAs,
	const std::string& extension, const std::string& version, const std::string& rhi, RHI::RendererLevel level, std::string& error)
{
	const std::string cacheName = GetCacheName(cachedAs, path, level);
	std::string source;
	if (!ShaderSource::ReadTextFile(path, source))
	{
		error = "it can't be read";
		return false;
	}
	const std::filesystem::path file = path;
	for (const auto& [stage, text] : ShaderSource::SplitStages(source))
	{
		const std::filesystem::path cached = file.parent_path() / "cached" / (file.filename().string() + "." + cacheName + GetCacheExtension(stage) + "." + extension);
		std::string& result = stages[stage];
		if (!ShaderSource::IsOlderThanSource(cached, file) && ShaderSource::ReadTextFile(cached, result) && result.compare(0, version.size(), version) == 0)
		{
			continue;
		}
		if (!compiler)
		{
			error = "the shader cache has no current '" + cached.string() + "', and a player doesn't compile shaders (run the editor once with --rhi " + rhi + ")";
			return false;
		}
		std::string compiled;
		if (!compiler(text, stage, path, level, compiled, error))
		{
			return false;
		}
		result = version + compiled;
		std::error_code folderError; // (the cache isn't in the repository: a fresh clone has none)
		std::filesystem::create_directories(cached.parent_path(), folderError);
		std::ofstream(cached, std::ios::binary) << result; // (not written: made again next time)
	}
	if (stages.empty())
	{
		error = "it has no stages (#type)";
	}
	return !stages.empty();
}

// ---- A pack's shader entry: the number of stages, then per stage its flag (Vulkan's), its number of words and the words. In a
// game on WebGPU or DirectX 12 the same again with WGSL or DXIL: the number of stages, then per stage its flag, its number of bytes
// and the bytes

static const std::pair<RHI::ShaderType, uint32_t> s_CookedStageFlags[] = { { RHI::ShaderType::Vertex, 0x1 }, { RHI::ShaderType::Fragment, 0x10 }, { RHI::ShaderType::Compute, 0x20 } };

bool RHIShader::Cook(const std::string& path, std::vector<uint8_t>& bytes, std::string& error, RHI::RendererLevel level)
{
	StageWords stages;
	if (!GetSPIRV(path, stages, false, level, error))
	{
		return false;
	}
	bytes.clear();
	auto append = [&bytes](const void* data, size_t size)
	{
		const uint8_t* first = static_cast<const uint8_t*>(data);
		bytes.insert(bytes.end(), first, first + size);
	};
	const uint32_t stageCount = (uint32_t)stages.size();
	append(&stageCount, sizeof(stageCount));
	for (const auto& [stage, flag] : s_CookedStageFlags) // (in this order: the same shader makes the same bytes)
	{
		auto words = stages.find(stage);
		if (words != stages.end())
		{
			const uint32_t header[2] = { flag, (uint32_t)words->second.size() };
			append(header, sizeof(header));
			append(words->second.data(), words->second.size() * sizeof(uint32_t));
		}
	}
	return true;
}

void RHIShader::CookCompiled(const std::map<RHI::ShaderType, std::string>& stages, std::vector<uint8_t>& bytes)
{
	auto append = [&bytes](const void* data, size_t size)
	{
		const uint8_t* first = static_cast<const uint8_t*>(data);
		bytes.insert(bytes.end(), first, first + size);
	};
	const uint32_t stageCount = (uint32_t)stages.size();
	append(&stageCount, sizeof(stageCount));
	for (const auto& [stage, flag] : s_CookedStageFlags)
	{
		auto text = stages.find(stage);
		if (text != stages.end())
		{
			const uint32_t header[2] = { flag, (uint32_t)text->second.size() };
			append(header, sizeof(header));
			append(text->second.data(), text->second.size());
		}
	}
}

bool RHIShader::ReadCooked(const std::vector<uint8_t>& bytes, StageWords& stages, std::map<RHI::ShaderType, std::string>* compiled)
{
	size_t position = 0;
	auto take = [&](void* data, size_t size)
	{
		if (bytes.size() - position < size)
		{
			return false;
		}
		std::memcpy(data, bytes.data() + position, size);
		position += size;
		return true;
	};
	uint32_t stageCount = 0;
	// The next stage's type and its size; false at a damaged entry
	auto takeHeader = [&](RHI::ShaderType& type, uint32_t header[2])
	{
		if (!take(header, 2 * sizeof(uint32_t)))
		{
			return false;
		}
		auto known = std::find_if(std::begin(s_CookedStageFlags), std::end(s_CookedStageFlags), [&](const auto& stage) { return stage.second == header[0]; });
		if (known == std::end(s_CookedStageFlags))
		{
			return false;
		}
		type = known->first;
		return true;
	};
	if (!take(&stageCount, sizeof(stageCount)))
	{
		return false;
	}
	for (uint32_t i = 0; i < stageCount; i++)
	{
		uint32_t header[2] = {};
		RHI::ShaderType type = RHI::ShaderType::Vertex;
		if (!takeHeader(type, header) || header[1] > bytes.size() / sizeof(uint32_t))
		{
			return false;
		}
		std::vector<uint32_t>& words = stages[type];
		words.resize(header[1]);
		if (!take(words.data(), words.size() * sizeof(uint32_t)))
		{
			return false;
		}
	}
	uint32_t textCount = 0;
	if (compiled && position < bytes.size() && !take(&textCount, sizeof(textCount)))
	{
		return false;
	}
	for (uint32_t i = 0; i < textCount; i++)
	{
		uint32_t header[2] = {};
		RHI::ShaderType type = RHI::ShaderType::Vertex;
		if (!takeHeader(type, header) || header[1] > bytes.size())
		{
			return false;
		}
		std::string& text = (*compiled)[type];
		text.resize(header[1]);
		if (!take(text.data(), text.size()))
		{
			return false;
		}
	}
	return stageCount > 0;
}

// ---- The bindings

static ShaderUniformType GetUniformType(const spirv_cross::SPIRType& type)
{
	switch (type.basetype)
	{
		case spirv_cross::SPIRType::Boolean: return ShaderUniformType::Bool;
		case spirv_cross::SPIRType::Int:
		case spirv_cross::SPIRType::UInt: // (its vectors as IVec: the type is only a label, the size comes from the SPIR-V)
			switch (type.vecsize)
			{
				case 1: return type.basetype == spirv_cross::SPIRType::UInt ? ShaderUniformType::UInt : ShaderUniformType::Int;
				case 2: return ShaderUniformType::IVec2;
				case 3: return ShaderUniformType::IVec3;
				default: return ShaderUniformType::IVec4;
			}
		case spirv_cross::SPIRType::Float:
			if (type.columns == 3) return ShaderUniformType::Mat3;
			if (type.columns == 4) return ShaderUniformType::Mat4;
			switch (type.vecsize)
			{
				case 1: return ShaderUniformType::Float;
				case 2: return ShaderUniformType::Vec2;
				case 3: return ShaderUniformType::Vec3;
				default: return ShaderUniformType::Vec4;
			}
		default: return ShaderUniformType::None;
	}
}

// Whether the table of what the renderer needs of a GPU (RHI/GpuFeatures.h) knows what this stage needs
static void CheckNeeds(const spirv_cross::Compiler& compiler, const spirv_cross::ShaderResources& resources, const std::string& name, RHI::ShaderType stage)
{
	bool tracesRays = false;
	for (spv::Capability capability : compiler.get_declared_capabilities())
	{
		tracesRays = tracesRays || capability == spv::CapabilityRayQueryKHR;
	}
	if (tracesRays)
	{
		return; // (only GPUs with ray tracing get these, and they allow far more)
	}
	for (spv::Capability capability : compiler.get_declared_capabilities())
	{
		// What every GPU has, cube map arrays, writable images of one and two channels, and the size of an image: anything else needs a
		// feature of the device
		if (capability != spv::CapabilityShader && capability != spv::CapabilitySampledCubeArray && capability != spv::CapabilityStorageImageExtendedFormats &&
			capability != spv::CapabilityImageQuery)
		{
			Log::GetLogger()->error("Shader '{0}', {1} stage: it uses SPIR-V capability {2}, which the table of what the renderer needs (RHI/GpuFeatures.cpp) doesn't know",
				name, GetStageName(stage), (int)capability);
		}
	}
	RHI::Limits needs = RHI::GetNoLimits();
	needs.MaxSampledTexturesPerStage = (uint32_t)(resources.sampled_images.size() + resources.separate_images.size());
	needs.MaxSamplersPerStage = (uint32_t)(resources.sampled_images.size() + resources.separate_samplers.size());
	needs.MaxStorageBuffersPerStage = (uint32_t)resources.storage_buffers.size();
	needs.MaxStorageTexturesPerStage = (uint32_t)resources.storage_images.size();
	needs.MaxConstantBuffersPerStage = (uint32_t)(resources.uniform_buffers.size() + resources.push_constant_buffers.size()); // (WebGPU: the draw constants too)
	for (const auto* declared : { &resources.uniform_buffers, &resources.storage_buffers, &resources.sampled_images, &resources.separate_images, &resources.separate_samplers, &resources.storage_images })
	{
		for (const spirv_cross::Resource& resource : *declared)
		{
			needs.MaxBindingLayouts = std::max(needs.MaxBindingLayouts, compiler.get_decoration(resource.id, spv::DecorationDescriptorSet) + 1);
		}
	}
	if (stage == RHI::ShaderType::Fragment)
	{
		needs.MaxRenderTargets = (uint32_t)resources.stage_outputs.size();
	}
	if (stage == RHI::ShaderType::Compute)
	{
		const uint32_t x = compiler.get_execution_mode_argument(spv::ExecutionModeLocalSize, 0), y = compiler.get_execution_mode_argument(spv::ExecutionModeLocalSize, 1);
		needs.MaxComputeThreadGroupSizeX = std::max(x, y);
		needs.MaxComputeThreadsPerGroup = x * y * compiler.get_execution_mode_argument(spv::ExecutionModeLocalSize, 2);
	}
	RHI::CheckShaderNeeds(name, needs);
}

void RHIShader::Reflect(RHI::ShaderType stage, const std::vector<uint32_t>& words)
{
	const spirv_cross::Compiler compiler(words);
	const spirv_cross::ShaderResources resources = compiler.get_shader_resources();

	// A binding that several stages declare is one, seen by all of them
	auto add = [&](const spirv_cross::SmallVector<spirv_cross::Resource>& declared, BindingKind kind)
	{
		for (const spirv_cross::Resource& resource : declared)
		{
			const uint32_t set = compiler.get_decoration(resource.id, spv::DecorationDescriptorSet);
			const uint32_t slot = compiler.get_decoration(resource.id, spv::DecorationBinding);
			Binding binding;
			binding.Kind = kind;
			const spirv_cross::SPIRType& type = compiler.get_type(resource.type_id);
			if (!type.array.empty()) // "[]" (no size: SPIRV-Cross gives it the literal size 0)
			{
				binding.IsBindless = type.array_size_literal[0] && type.array[0] == 0;
				binding.ArraySize = binding.IsBindless ? BindlessArraySize : std::max(1u, (uint32_t)type.array[0]);
			}
			if (kind == BindingKind::ConstantBuffer)
			{
				binding.ByteSize = (uint32_t)compiler.get_declared_struct_size(compiler.get_type(resource.base_type_id));
			}
			auto [existing, isNew] = m_Sets[set].emplace(slot, binding);
			if (!isNew && (existing->second.Kind != kind || existing->second.ByteSize != binding.ByteSize))
			{
				Log::GetLogger()->error("Shader '{0}': binding {1} of set {2} ('{3}') is declared differently in its stages", m_Name, slot, set, resource.name);
			}
			MORAVA_CORE_TRACE("Shader {0}, {1} stage: {2} (set {3}, binding {4})", m_Name, GetStageName(stage), resource.name, set, slot);
		}
	};
	add(resources.uniform_buffers, BindingKind::ConstantBuffer);
	add(resources.storage_buffers, BindingKind::StorageBuffer);
	add(resources.sampled_images, BindingKind::CombinedTexture);
	add(resources.separate_images, BindingKind::Texture);
	add(resources.separate_samplers, BindingKind::Sampler);
	add(resources.storage_images, BindingKind::StorageTexture);
	add(resources.acceleration_structures, BindingKind::AccelStruct);
	CheckNeeds(compiler, resources, m_Name, stage);

	for (const spirv_cross::Resource& resource : resources.push_constant_buffers)
	{
		const spirv_cross::SPIRType& type = compiler.get_type(resource.base_type_id);
		const uint32_t memberCount = (uint32_t)type.member_types.size();
		if (resource.name.empty() || memberCount == 0) // (without a name: for the renderer only)
		{
			continue;
		}
		// The block starts at its first member (e.g. "layout(offset = 64)" in the fragment stage's Material block, after the
		// vertex stage's 64-byte transform): the members' places are from there
		const uint32_t start = compiler.type_struct_member_offset(type, 0);
		ShaderBuffer& buffer = m_Buffers[resource.name];
		buffer.Name = resource.name;
		buffer.Size = (uint32_t)compiler.get_declared_struct_size(type) - start;
		for (uint32_t i = 0; i < memberCount; i++)
		{
			const std::string name = resource.name + "." + compiler.get_member_name(type.self, i);
			buffer.Uniforms[name] = ShaderUniform(name, GetUniformType(compiler.get_type(type.member_types[i])), (uint32_t)compiler.get_declared_struct_member_size(type, i),
				compiler.type_struct_member_offset(type, i) - start);
		}
	}
}

uint32_t RHIShader::GetConstantBufferSize(uint32_t slot, uint32_t set) const
{
	auto bindings = m_Sets.find(set);
	if (bindings == m_Sets.end())
	{
		return 0;
	}
	auto binding = bindings->second.find(slot);
	return binding != bindings->second.end() ? binding->second.ByteSize : 0;
}

// For the log: "5 uniform buffers (0-1, 5-7), 18 textures (2-4, 6, 8-12)", an array with its size: "1 texture (0 [2048])"
std::string RHIShader::Describe(const BindingSetBindings& bindings)
{
	static const std::pair<const char*, std::vector<BindingKind>> s_Kinds[] = {
		{ "uniform buffer", { BindingKind::ConstantBuffer } },
		{ "texture", { BindingKind::Texture, BindingKind::CombinedTexture } },
		{ "sampler", { BindingKind::Sampler } },
		{ "storage buffer", { BindingKind::StorageBuffer } },
		{ "storage image", { BindingKind::StorageTexture } },
		{ "acceleration structure", { BindingKind::AccelStruct } },
	};
	std::string text;
	for (const auto& [name, kinds] : s_Kinds)
	{
		std::vector<std::pair<uint32_t, uint32_t>> found; // the slots with their array sizes
		for (const auto& [slot, binding] : bindings)
		{
			if (std::find(kinds.begin(), kinds.end(), binding.Kind) != kinds.end())
			{
				found.push_back({ slot, binding.ArraySize });
			}
		}
		if (found.empty())
		{
			continue;
		}
		std::string numbers;
		for (size_t first = 0; first < found.size();)
		{
			// A run of single bindings that follow each other: "2-4"
			size_t last = first;
			while (found[first].second == 1 && last + 1 < found.size() && found[last + 1].second == 1 && found[last + 1].first == found[last].first + 1)
			{
				last++;
			}
			numbers += (numbers.empty() ? "" : ", ") + std::to_string(found[first].first);
			numbers += last != first ? "-" + std::to_string(found[last].first) : "";
			numbers += found[first].second > 1 ? " [" + std::to_string(found[first].second) + "]" : "";
			first = last + 1;
		}
		text += (text.empty() ? "" : ", ") + std::to_string(found.size()) + " " + name + (found.size() == 1 ? "" : "s") + " (" + numbers + ")";
	}
	return text;
}

// ---- The declared layouts

void RHIShader::DeclareSetLayout(uint32_t set, RHI::BindingLayout* layout)
{
	if (layout && layout->GetDesc())
	{
		s_DeclaredLayouts[set].push_back(RHI::BindingLayoutHandle(layout));
	}
}

void RHIShader::ClearDeclaredLayouts()
{
	s_DeclaredLayouts.clear(); // (the shaders keep theirs until they go)
}

RHI::BindingLayout* RHIShader::GetDeclaredLayout(uint32_t set) const
{
	auto found = m_DeclaredLayouts.find(set);
	return found != m_DeclaredLayouts.end() ? found->second.Get() : nullptr;
}

// A declared layout with exactly these bindings: their slots, kinds and counts. The stages aren't compared: a declared
// layout's are all that may read it
RHI::BindingLayoutHandle RHIShader::FindDeclaredLayout(uint32_t set, const BindingSetBindings& bindings)
{
	auto matches = [&bindings](const RHI::BindingLayoutDesc& desc)
	{
		size_t count = 0;
		for (const RHI::BindingLayoutItem& item : desc.Bindings)
		{
			BindingKind kind;
			switch (item.Type)
			{
				case RHI::ResourceType::Texture:        kind = BindingKind::Texture; break;
				case RHI::ResourceType::StorageTexture: kind = BindingKind::StorageTexture; break;
				case RHI::ResourceType::Buffer:
				case RHI::ResourceType::StorageBuffer:  kind = BindingKind::StorageBuffer; break;
				case RHI::ResourceType::ConstantBuffer: kind = BindingKind::ConstantBuffer; break;
				case RHI::ResourceType::Sampler:        kind = BindingKind::Sampler; break;
				case RHI::ResourceType::AccelStruct:    kind = BindingKind::AccelStruct; break;
				default: continue; // (the draw constants are no binding)
			}
			auto binding = bindings.find(item.Slot);
			if (binding == bindings.end() || binding->second.Kind != kind || binding->second.IsBindless || binding->second.ArraySize != std::max(item.Size, 1u))
			{
				return false;
			}
			count++;
		}
		return count == bindings.size();
	};
	auto declared = s_DeclaredLayouts.find(set);
	if (declared != s_DeclaredLayouts.end())
	{
		for (const RHI::BindingLayoutHandle& layout : declared->second)
		{
			if (matches(*layout->GetDesc()))
			{
				return layout;
			}
		}
	}
	return nullptr;
}
