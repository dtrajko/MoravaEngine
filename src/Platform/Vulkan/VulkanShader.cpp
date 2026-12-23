/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

// Before the engine's headers: SPIRV-Cross brings namespace spv into its own, and with the engine's ImageFormat declared
// already, its ImageFormat would be ambiguous
#include <spirv_glsl.hpp>

#include "VulkanShader.h"
#include "VulkanFrameSync.h"
#include "RHI/Vulkan/VulkanRHI.h"

#include "Core/Assertions.h"
#include "Platform/Vulkan/VulkanContext.h"
#include "Platform/Vulkan/VulkanTexture.h"
#include "Renderer/Resources/RenderServices.h"

#include "Assets/AssetFiles.h"
#include "Core/Log.h"


#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <type_traits>


static bool ReadTextFile(const std::filesystem::path& path, std::string& text)
{
	std::ifstream in(path, std::ios::in | std::ios::binary);
	if (!in)
	{
		return false;
	}
	std::stringstream buffer;
	buffer << in.rdbuf();
	text = buffer.str();
	return true;
}

// The files a shader includes, directly or through other includes (so editing one recompiles the shaders using it)
static void CollectShaderIncludes(const std::filesystem::path& file, std::set<std::filesystem::path>& includes)
{
	std::string text;
	if (!ReadTextFile(file, text))
	{
		return;
	}
	static const std::regex s_IncludePattern("^[ \\t]*#[ \\t]*include[ \\t]+\"([^\"]+)\"");
	std::istringstream lines(text);
	std::string line;
	std::smatch match;
	while (std::getline(lines, line))
	{
		if (std::regex_search(line, match, s_IncludePattern))
		{
			std::filesystem::path include = (file.parent_path() / match[1].str()).lexically_normal();
			if (includes.insert(include).second)
			{
				CollectShaderIncludes(include, includes);
			}
		}
	}
}

static ShaderUniformType SPIRTypeToShaderUniformType(spirv_cross::SPIRType type)
{
	switch (type.basetype)
	{
		case spirv_cross::SPIRType::Boolean:  return ShaderUniformType::Bool;
		// Signed and unsigned (uint, uvec4: the particles' and trails' push constants), the vectors as IVec (the size
		// comes from SPIR-V; the type is only its label)
		case spirv_cross::SPIRType::Int:
		case spirv_cross::SPIRType::UInt:
			if (type.vecsize == 1)            return type.basetype == spirv_cross::SPIRType::UInt ? ShaderUniformType::UInt : ShaderUniformType::Int;
			if (type.vecsize == 2)            return ShaderUniformType::IVec2;
			if (type.vecsize == 3)            return ShaderUniformType::IVec3;
			if (type.vecsize == 4)            return ShaderUniformType::IVec4;
			break;
		case spirv_cross::SPIRType::Float:
			if (type.vecsize == 1)            return ShaderUniformType::Float;
			if (type.vecsize == 2)            return ShaderUniformType::Vec2;
			if (type.vecsize == 3)            return ShaderUniformType::Vec3;
			if (type.vecsize == 4)            return ShaderUniformType::Vec4;

			if (type.columns == 3)            return ShaderUniformType::Mat3;
			if (type.columns == 4)            return ShaderUniformType::Mat4;
			break;
		default: break;
	}
	MORAVA_CORE_ASSERT(false, "Unknown type!");
	return ShaderUniformType::None;
}

// Number of descriptors in a binding: 32 for "sampler2D u_Textures[32]", 1 for a non-array binding.
// (resource.type_id includes the array dimensions; base_type_id does not)
static uint32_t GetDescriptorArraySize(const spirv_cross::Compiler& compiler, const spirv_cross::Resource& resource)
{
	const spirv_cross::SPIRType& type = compiler.get_type(resource.type_id);
	return type.array.empty() ? 1 : std::max(1u, (uint32_t)type.array[0]);
}

// "sampler2D u_Textures[]": an array without a size (SPIRV-Cross gives it the literal size 0)
static bool IsRuntimeDescriptorArray(const spirv_cross::Compiler& compiler, const spirv_cross::Resource& resource)
{
	const spirv_cross::SPIRType& type = compiler.get_type(resource.type_id);
	return !type.array.empty() && type.array_size_literal[0] && type.array[0] == 0;
}

// Total number of descriptors needed for a set of image bindings (arrays count every element)
// The descriptors of one type in the bindings (textures with and without a sampler share ImageSamplers)
static uint32_t GetDescriptorCount(const std::unordered_map<uint32_t, VulkanShader::ImageSampler>& imageSamplers, VkDescriptorType type)
{
	uint32_t count = 0;
	for (const auto& [binding, imageSampler] : imageSamplers)
	{
		if (imageSampler.DescriptorType == type)
			count += imageSampler.ArraySize;
	}
	return count;
}

// The bindings of one kind in a set, for the log: "18 textures (2-4, 6, 8-12)", an array with its size: "1 texture (0 [2048])".
// Added to the text after a comma; nothing for a kind the set doesn't have
template<typename Binding>
static void DescribeBindings(std::string& text, const char* kind, const std::unordered_map<uint32_t, Binding>& bindings)
{
	if (bindings.empty())
	{
		return;
	}
	std::map<uint32_t, uint32_t> arraySizes; // by binding number, in its order
	for (const auto& [number, binding] : bindings)
	{
		uint32_t arraySize = 1;
		if constexpr (std::is_same_v<Binding, VulkanShader::ImageSampler>)
		{
			arraySize = binding.ArraySize;
		}
		arraySizes[number] = arraySize;
	}

	std::string numbers;
	for (auto first = arraySizes.begin(); first != arraySizes.end();)
	{
		// A run of single bindings that follow each other: "2-4"
		auto last = first;
		auto next = std::next(first);
		while (first->second == 1 && next != arraySizes.end() && next->second == 1 && next->first == last->first + 1)
		{
			last = next++;
		}
		numbers += (numbers.empty() ? "" : ", ") + std::to_string(first->first);
		if (last != first)
		{
			numbers += "-" + std::to_string(last->first);
		}
		if (first->second > 1)
		{
			numbers += " [" + std::to_string(first->second) + "]";
		}
		first = next;
	}
	text += (text.empty() ? "" : ", ") + std::to_string(bindings.size()) + " " + kind + (bindings.size() == 1 ? "" : "s") + " (" + numbers + ")";
}

// Pool sizes of a set's textures and samplers, numberOfSets times
static void AddImagePoolSizes(std::vector<VkDescriptorPoolSize>& poolSizes, const std::unordered_map<uint32_t, VulkanShader::ImageSampler>& imageSamplers,
	uint32_t numberOfSets)
{
	for (VkDescriptorType type : { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLER })
	{
		uint32_t count = GetDescriptorCount(imageSamplers, type);
		if (count)
			poolSizes.push_back({ type, count * numberOfSets });
	}
}

// The shared samplers (GetSharedSampler), made on first use. The settings are those the textures read with them had
// as their own samplers: one sampler per kind of texture instead of one per texture.
static std::unordered_map<std::string, VkSampler> s_SharedSamplers;

VkSampler VulkanShader::GetSharedSampler(const std::string& name)
{
	auto existing = s_SharedSamplers.find(name);
	if (existing != s_SharedSamplers.end())
		return existing->second;

	RHI::SamplerDesc desc;
	desc.MaxLod = 1000.0f; // all mips
	desc.BorderColor = RHI::Color(1.0f, 1.0f, 1.0f, 1.0f);
	desc.DebugName = name;
	if (name == "s_LinearRepeat") // material maps, environment cube maps, the BRDF LUT (as Texture2D / TextureCube)
	{
		desc.AddressU = desc.AddressV = desc.AddressW = RHI::SamplerAddressMode::Wrap;
	}
	else if (name == "s_LinearClamp") // the probe atlases, the caustics map
	{
	}
	else if (name == "s_NearestClamp") // single texels: the probes' data, the ambient occlusion and reflection images
	{
		desc.MinFilter = desc.MagFilter = desc.MipFilter = false;
	}
	else if (name == "s_ShadowCompare") // the shadow maps (sampler2DArrayShadow...): 1 lit, 0 shadow; outside the map: lit
	{
		desc.MipFilter = false;
		desc.AddressU = desc.AddressV = desc.AddressW = RHI::SamplerAddressMode::Border;
		desc.ReductionType = RHI::SamplerReductionType::Comparison;
		desc.ComparisonFunc = RHI::ComparisonFunc::LessOrEqual; // lit when the fragment's depth <= the depth in the map
		desc.MaxLod = 0.0f;
	}
	else
	{
		MORAVA_CORE_ERROR("VulkanShader: no shared sampler '{0}' (see Include/Samplers.glslh)", name);
		return VK_NULL_HANDLE;
	}

	const VkSampler sampler = GetSampler(desc);
	s_SharedSamplers[name] = sampler;
	return sampler;
}

// The samplers by their settings (GetSampler): every field of the description but its name, as 32-bit words
using SamplerKey = std::array<uint32_t, 16>;
static std::map<SamplerKey, RHI::SamplerHandle> s_SamplersBySettings;

VkSampler VulkanShader::GetSampler(const RHI::SamplerDesc& desc)
{
	const auto bits = [](float value) { uint32_t word; std::memcpy(&word, &value, sizeof(word)); return word; };
	const SamplerKey key = { bits(desc.BorderColor.R), bits(desc.BorderColor.G), bits(desc.BorderColor.B), bits(desc.BorderColor.A),
		bits(desc.MaxAnisotropy), bits(desc.MipBias), bits(desc.MinLod), bits(desc.MaxLod),
		(uint32_t)desc.MinFilter | (uint32_t)desc.MagFilter << 1 | (uint32_t)desc.MipFilter << 2,
		(uint32_t)desc.AddressU, (uint32_t)desc.AddressV, (uint32_t)desc.AddressW, (uint32_t)desc.ReductionType, (uint32_t)desc.ComparisonFunc, 0, 0 };
	auto existing = s_SamplersBySettings.find(key);
	if (existing != s_SamplersBySettings.end())
	{
		return RHI::Vulkan::GetVkSampler(existing->second.Get());
	}
	RHI::SamplerHandle sampler = RHI::GetDevice()->CreateSampler(desc);
	s_SamplersBySettings[key] = sampler;
	return RHI::Vulkan::GetVkSampler(sampler.Get());
}

void VulkanShader::DestroySharedSamplers()
{
	// (the RHI samplers are freed after the frames in flight that use them)
	s_SharedSamplers.clear();
	s_SamplersBySettings.clear();
}

// The declared layouts by set number (DeclareSetLayout)
static std::unordered_map<uint32_t, std::vector<RHI::BindingLayoutHandle>> s_DeclaredLayouts;

void VulkanShader::DeclareSetLayout(uint32_t set, RHI::BindingLayout* layout)
{
	if (layout && layout->GetDesc())
	{
		s_DeclaredLayouts[set].push_back(RHI::BindingLayoutHandle(layout));
	}
}

void VulkanShader::ClearDeclaredLayouts()
{
	s_DeclaredLayouts.clear(); // (the shaders keep theirs until they go)
}

RHI::BindingLayout* VulkanShader::GetDeclaredLayout(uint32_t set) const
{
	auto found = m_DeclaredLayouts.find(set);
	return found != m_DeclaredLayouts.end() ? found->second.Get() : nullptr;
}

// A declared layout of the set with exactly the reflected bindings (their slots, descriptor types and counts), or null.
// Stage flags aren't compared: a declared layout's are those of every stage that may read it
static RHI::BindingLayout* FindDeclaredLayout(uint32_t set, const std::vector<VkDescriptorSetLayoutBinding>& bindings, bool updateAfterBind)
{
	auto declared = s_DeclaredLayouts.find(set);
	if (declared == s_DeclaredLayouts.end() || updateAfterBind)
	{
		return nullptr;
	}
	for (const RHI::BindingLayoutHandle& layout : declared->second)
	{
		std::map<uint32_t, std::pair<VkDescriptorType, uint32_t>> expected;
		for (const RHI::BindingLayoutItem& item : layout->GetDesc()->Bindings)
		{
			const VkDescriptorType type = RHI::Vulkan::GetDescriptorType(item.Type);
			if (type != VK_DESCRIPTOR_TYPE_MAX_ENUM)
			{
				expected[item.Slot] = { type, std::max(item.Size, 1u) };
			}
		}
		bool same = expected.size() == bindings.size();
		for (size_t i = 0; i < bindings.size() && same; i++)
		{
			auto found = expected.find(bindings[i].binding);
			same = found != expected.end() && found->second.first == bindings[i].descriptorType && found->second.second == bindings[i].descriptorCount;
		}
		if (same)
		{
			return layout.Get();
		}
	}
	return nullptr;
}

static std::unordered_map<uint32_t, std::unordered_map<uint32_t, VulkanShader::UniformBuffer*>> s_UniformBuffers; // set -> binding point -> buffer

// Very temporary attribute in Vulkan Week Day 5 Part 1
// Hazel::Ref<Hazel::HazelTexture2D> VulkanShader::s_AlbedoTexture;
// Hazel::Ref<Hazel::HazelTexture2D> VulkanShader::s_NormalTexture;

static bool ReadCookedShader(const std::vector<uint8_t>& bytes, std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>>& stages);

VulkanShader::VulkanShader(const std::string& path, bool forceCompile)
	: m_AssetPath(path)
{
	// TODO: This should be more "general"
	size_t found = path.find_last_of("/\\");
	m_Name = found != std::string::npos ? path.substr(found + 1) : path;
	found = m_Name.find_last_of(".");
	m_Name = found != std::string::npos ? m_Name.substr(0, found) : m_Name;

	Reload();
}

VulkanShader::~VulkanShader() {}

static std::string ReadShaderFromFile(const std::string& filepath)
{
	std::string result;
	std::ifstream in(filepath, std::ios::in | std::ios::binary);
	if (in)
	{
		in.seekg(0, std::ios::end);
		result.resize(in.tellg());
		in.seekg(0, std::ios::beg);
		in.read(&result[0], result.size());
	}
	else
	{
		MORAVA_CORE_ASSERT(false, "Could not load shader!");
	}
	in.close();
	return result;
}

void VulkanShader::Reload(bool forceCompile)
{
	// Ref<VulkanShader> instance = this;
	// HazelRenderer::Submit([instance]() mutable
	// {
	// });
	{
		// Vertex and Fragment for now
		std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>> shaderData;
		std::string error;
		bool ok = false;
		if (AssetFiles::IsPackMounted())
		{
			std::vector<uint8_t> bytes;
			ok = AssetFiles::ReadCooked(m_AssetPath, AssetPack::Kind::Shader, bytes) && ReadCookedShader(bytes, shaderData);
			error = "it isn't in the pack, or its entry is damaged";
			if (!ok)
			{
				AssetFiles::NoteFailedFile(m_AssetPath);
			}
		}
		else
		{
			std::string source = ReadShaderFromFile(m_AssetPath);
			m_ShaderSource = PreProcess(source);
			ok = CompileOrGetVulkanBinary(m_AssetPath, m_ShaderSource, shaderData, forceCompile, error);
		}
		if (!ok)
		{
			Log::GetLogger()->error("Shader '{0}' could not be loaded: {1}", m_AssetPath, error);
			MORAVA_CORE_ERROR(error);
			MORAVA_CORE_ASSERT(false);
			return;
		}
		LoadAndCreateShaders(shaderData);
		ReflectAllShaderStages(shaderData);
		CreateDescriptors();
		m_SPIRV = std::move(shaderData);
	}
}

void VulkanShader::LoadAndCreateShaders(const std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>>& shaderData)
{
	VkDevice device = VulkanContext::GetCurrentDevice()->GetVulkanDevice();

	m_PipelineShaderStageCreateInfos.clear();

	for (auto [stage, data] : shaderData)
	{
		MORAVA_CORE_ASSERT(data.size());

		// Create a new shader module that will be used for pipeline creation
		VkShaderModuleCreateInfo moduleCreateInfo{};
		moduleCreateInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		moduleCreateInfo.codeSize = data.size() * sizeof(uint32_t);
		moduleCreateInfo.pCode = data.data();

		VkShaderModule shaderModule;
		VK_CHECK_RESULT(vkCreateShaderModule(device, &moduleCreateInfo, NULL, &shaderModule));

		VkPipelineShaderStageCreateInfo& shaderStage = m_PipelineShaderStageCreateInfos.emplace_back();
		shaderStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		shaderStage.stage = stage;
		shaderStage.module = shaderModule;
		shaderStage.pName = "main";
	}
}

void VulkanShader::ReflectAllShaderStages(const std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>>& shaderData)
{
	for (auto [stage, data] : shaderData)
	{
		Reflect(stage, data);
	}
}

void VulkanShader::Reflect(VkShaderStageFlagBits shaderStage, const std::vector<uint32_t>& shaderData)
{
	VkDevice device = VulkanContext::GetCurrentDevice()->GetVulkanDevice();

	std::string shaderStageName = "UNKNOWN";
	switch (shaderStage)
	{
		case VK_SHADER_STAGE_VERTEX_BIT:   shaderStageName = "VERTEX";   break;
		case VK_SHADER_STAGE_FRAGMENT_BIT: shaderStageName = "FRAGMENT"; break;
		case VK_SHADER_STAGE_COMPUTE_BIT:  shaderStageName = "COMPUTE";  break;
		default: break;
	}

	MORAVA_CORE_TRACE("==========================");
	MORAVA_CORE_TRACE(" Vulkan Shader Reflection (Stage: " + shaderStageName  + ")");
	MORAVA_CORE_TRACE(" {0}", m_AssetPath);
	MORAVA_CORE_TRACE("==========================");

	// Vertex Shader
	spirv_cross::Compiler compiler(shaderData);
	spirv_cross::ShaderResources resources = compiler.get_shader_resources();

	MORAVA_CORE_TRACE("Uniform Buffers:");
	for (const spirv_cross::Resource& resource : resources.uniform_buffers)
	{
		const auto& name = resource.name;
		auto& bufferType = compiler.get_type(resource.base_type_id);
		int memberCount = static_cast<uint32_t>(bufferType.member_types.size());
		uint32_t binding = compiler.get_decoration(resource.id, spv::DecorationBinding);
		uint32_t descriptorSet = compiler.get_decoration(resource.id, spv::DecorationDescriptorSet);
		uint32_t size = static_cast<uint32_t>(compiler.get_declared_struct_size(bufferType));

		ShaderDescriptorSet& shaderDescriptorSet = m_ShaderDescriptorSets[descriptorSet];
		// A block declared in several stages (e.g. the water settings in the vertex and the fragment stage) is one
		// binding, visible to all of them
		auto existingBuffer = shaderDescriptorSet.UniformBuffers.find(binding);
		if (existingBuffer != shaderDescriptorSet.UniformBuffers.end())
		{
			MORAVA_CORE_ASSERT(existingBuffer->second.Size == size, "A uniform block shared by several stages must be declared identically");
			existingBuffer->second.ShaderStage = (VkShaderStageFlagBits)(existingBuffer->second.ShaderStage | shaderStage);
			continue;
		}

		// UniformBuffer& buffer = shaderDescriptorSet.UniformBuffers[bindingPoint];
		UniformBuffer& buffer = shaderDescriptorSet.UniformBuffers[binding];
		// UniformBuffer buffer;
		buffer.BindingPoint = binding;
		buffer.DescriptorSet = descriptorSet;
		buffer.Size = size;
		// AllocateUniformBuffer(buffer);
		buffer.Name = name;
		buffer.ShaderStage = shaderStage;
		// m_UniformBuffers.insert(std::pair(bindingPoint, buffer));

		MORAVA_CORE_TRACE("    {0} ({1}, {2})", name, descriptorSet, binding);

		MORAVA_CORE_TRACE("  Name: {0}", name);
		MORAVA_CORE_TRACE("  Member Count: {0}", memberCount);
		MORAVA_CORE_TRACE("  Descriptor Set: {0}", descriptorSet);
		MORAVA_CORE_TRACE("  Binding Point: {0}", binding);
		MORAVA_CORE_TRACE("  Size: {0}", size);
		MORAVA_CORE_TRACE("--------------------------");
	}

	// Storage buffers ("buffer" blocks): only the binding is reflected. The buffer itself belongs to whoever fills it
	// and is written into the descriptor set by name (GetDescriptorSet), like an image.
	MORAVA_CORE_TRACE("Storage Buffers:");
	for (const spirv_cross::Resource& resource : resources.storage_buffers)
	{
		uint32_t binding = compiler.get_decoration(resource.id, spv::DecorationBinding);
		uint32_t descriptorSet = compiler.get_decoration(resource.id, spv::DecorationDescriptorSet);

		ShaderDescriptorSet& shaderDescriptorSet = m_ShaderDescriptorSets[descriptorSet];
		auto existingBuffer = shaderDescriptorSet.StorageBuffers.find(binding);
		if (existingBuffer != shaderDescriptorSet.StorageBuffers.end())
		{
			// Declared in several stages: one binding, visible to all of them
			existingBuffer->second.ShaderStage = (VkShaderStageFlagBits)(existingBuffer->second.ShaderStage | shaderStage);
			continue;
		}
		StorageBuffer& buffer = shaderDescriptorSet.StorageBuffers[binding];
		buffer.BindingPoint = binding;
		buffer.Name = resource.name;
		buffer.ShaderStage = shaderStage;

		MORAVA_CORE_TRACE("    {0} ({1}, {2})", resource.name, descriptorSet, binding);
	}

	MORAVA_CORE_TRACE("Push Constant Buffers:");
	for (const auto& resource : resources.push_constant_buffers)
	{
		const auto& bufferName = resource.name;
		auto& bufferType = compiler.get_type(resource.base_type_id);
		auto bufferSize = compiler.get_declared_struct_size(bufferType);
		int memberCount = static_cast<int>(bufferType.member_types.size());

		// The block's range starts at its first member's offset (e.g. "layout(offset = 64)" in the fragment
		// Material block, after the vertex stage's 64-byte transform). Taking it from the SPIR-V instead of
		// "end of the previous range" keeps it correct whatever order the stages are reflected in.
		uint32_t bufferOffset = memberCount > 0 ? compiler.type_struct_member_offset(bufferType, 0) : 0;

		auto& pushConstantRange = m_PushConstantRanges.emplace_back();
		pushConstantRange.ShaderStage = shaderStage;
		pushConstantRange.Size = static_cast<uint32_t>(bufferSize - bufferOffset);
		pushConstantRange.Offset = bufferOffset;

		// Skip empty push constant buffers - these are for the renderer only
		if (bufferName.empty())
		{
			continue;
		}

		ShaderBuffer& buffer = m_Buffers[bufferName];
		buffer.Name = bufferName;
		buffer.Size = static_cast<uint32_t>(bufferSize - bufferOffset);

		// MORAVA_CORE_TRACE("    {0} ({1}, {2})", name, descriptorSet, binding);

		MORAVA_CORE_TRACE("  Name: {0}", bufferName);
		MORAVA_CORE_TRACE("  Member Count: {0}", memberCount);
		// MORAVA_CORE_TRACE("  Binding Point: {0}", bindingPoint);
		MORAVA_CORE_TRACE("  Buffer size: {0}", bufferSize);
		MORAVA_CORE_TRACE("--------------------------");

		for (int i = 0; i < memberCount; i++)
		{
			auto type = compiler.get_type(bufferType.member_types[i]);
			const auto& memberName = compiler.get_member_name(bufferType.self, i);
			auto size = compiler.get_declared_struct_member_size(bufferType, i);
			auto offset = compiler.type_struct_member_offset(bufferType, i) - bufferOffset;

			std::string uniformName = bufferName + "." + memberName;
			buffer.Uniforms[uniformName] = ShaderUniform(uniformName, SPIRTypeToShaderUniformType(type), static_cast<uint32_t>(size), offset);
		}
	}

	MORAVA_CORE_TRACE("Sampled Images:");
	// Textures with their own sampler ("sampler2D u_X") and without one ("texture2D u_X", read with a shared sampler)
	for (VkDescriptorType textureType : { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE })
	for (const auto& resource : textureType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ? resources.sampled_images : resources.separate_images)
	{
		const auto& name = resource.name;
		auto& type = compiler.get_type(resource.base_type_id);
		uint32_t binding = compiler.get_decoration(resource.id, spv::DecorationBinding);
		uint32_t descriptorSet = compiler.get_decoration(resource.id, spv::DecorationDescriptorSet);
		uint32_t dimension = type.image.dim;

		ShaderDescriptorSet& shaderDescriptorSet = m_ShaderDescriptorSets[descriptorSet];
		auto existingSampler = shaderDescriptorSet.ImageSamplers.find(binding);
		if (existingSampler != shaderDescriptorSet.ImageSamplers.end())
		{
			existingSampler->second.ShaderStage = (VkShaderStageFlagBits)(existingSampler->second.ShaderStage | shaderStage); // as uniform blocks
			continue;
		}

		auto& imageSampler = shaderDescriptorSet.ImageSamplers[binding];
		// ImageSampler imageSampler;
		imageSampler.BindingPoint = binding;
		imageSampler.DescriptorSet = descriptorSet;
		imageSampler.ArraySize = GetDescriptorArraySize(compiler, resource);
		imageSampler.Bindless = IsRuntimeDescriptorArray(compiler, resource);
		if (imageSampler.Bindless)
		{
			imageSampler.ArraySize = BindlessArraySize;
			shaderDescriptorSet.UpdateAfterBind = true;
		}
		imageSampler.Name = name;
		imageSampler.ShaderStage = shaderStage;
		imageSampler.DescriptorType = textureType;
		// m_ImageSamplers.insert(std::pair(bindingPoint, imageSampler));

		MORAVA_CORE_TRACE("    {0} ({1}, {2})", name, descriptorSet, binding);

		MORAVA_CORE_TRACE("  Name: {0}", name);
		// MORAVA_CORE_TRACE("  Member Count: {0}", memberCount);
		MORAVA_CORE_TRACE("  Descriptor Set: {0}", descriptorSet);
		MORAVA_CORE_TRACE("  Binding Point: {0}", binding);
		// MORAVA_CORE_TRACE("  Size: {0}", size);
		MORAVA_CORE_TRACE("--------------------------");
	}

	// Samplers without a texture ("sampler s_LinearClamp"): the shared samplers, fixed in the layout by name
	MORAVA_CORE_TRACE("Samplers:");
	for (const auto& resource : resources.separate_samplers)
	{
		uint32_t binding = compiler.get_decoration(resource.id, spv::DecorationBinding);
		uint32_t descriptorSet = compiler.get_decoration(resource.id, spv::DecorationDescriptorSet);

		ShaderDescriptorSet& shaderDescriptorSet = m_ShaderDescriptorSets[descriptorSet];
		auto existing = shaderDescriptorSet.Samplers.find(binding);
		if (existing != shaderDescriptorSet.Samplers.end())
		{
			existing->second.ShaderStage = (VkShaderStageFlagBits)(existing->second.ShaderStage | shaderStage);
			continue;
		}

		ImageSampler& sampler = shaderDescriptorSet.Samplers[binding];
		sampler.BindingPoint = binding;
		sampler.DescriptorSet = descriptorSet;
		sampler.ArraySize = 1;
		sampler.Name = resource.name;
		sampler.ShaderStage = shaderStage;
		sampler.DescriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
		sampler.ImmutableSampler = GetSharedSampler(resource.name);

		MORAVA_CORE_TRACE("    {0} ({1}, {2})", resource.name, descriptorSet, binding);
	}

	// Acceleration structures (ray tracing): only the binding is reflected, as for a storage buffer
	MORAVA_CORE_TRACE("Acceleration Structures:");
	for (const spirv_cross::Resource& resource : resources.acceleration_structures)
	{
		uint32_t binding = compiler.get_decoration(resource.id, spv::DecorationBinding);
		uint32_t descriptorSet = compiler.get_decoration(resource.id, spv::DecorationDescriptorSet);

		ShaderDescriptorSet& shaderDescriptorSet = m_ShaderDescriptorSets[descriptorSet];
		auto existing = shaderDescriptorSet.AccelerationStructures.find(binding);
		if (existing != shaderDescriptorSet.AccelerationStructures.end())
		{
			existing->second.ShaderStage = (VkShaderStageFlagBits)(existing->second.ShaderStage | shaderStage);
			continue;
		}
		AccelerationStructure& accelerationStructure = shaderDescriptorSet.AccelerationStructures[binding];
		accelerationStructure.BindingPoint = binding;
		accelerationStructure.Name = resource.name;
		accelerationStructure.ShaderStage = shaderStage;

		MORAVA_CORE_TRACE("    {0} ({1}, {2})", resource.name, descriptorSet, binding);
	}

	MORAVA_CORE_TRACE("Storage Images:");
	for (const auto& resource : resources.storage_images)
	{
		const auto& name = resource.name;
		auto& type = compiler.get_type(resource.base_type_id);
		uint32_t binding = compiler.get_decoration(resource.id, spv::DecorationBinding);
		uint32_t descriptorSet = compiler.get_decoration(resource.id, spv::DecorationDescriptorSet);
		uint32_t dimension = type.image.dim;

		ShaderDescriptorSet& shaderDescriptorSet = m_ShaderDescriptorSets[descriptorSet];
		MORAVA_CORE_ASSERT(shaderDescriptorSet.StorageImages.find(binding) == shaderDescriptorSet.StorageImages.end());

		auto& imageSampler = shaderDescriptorSet.StorageImages[binding];
		// ImageSampler imageSampler;
		imageSampler.BindingPoint = binding;
		imageSampler.DescriptorSet = descriptorSet;
		imageSampler.ArraySize = GetDescriptorArraySize(compiler, resource);
		imageSampler.Name = name;
		imageSampler.ShaderStage = shaderStage;
		imageSampler.DescriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		// m_ImageSamplers.insert(std::pair(bindingPoint, imageSampler));

		MORAVA_CORE_TRACE("    {0} ({1}, {2})", name, descriptorSet, binding);

		MORAVA_CORE_TRACE("  Name: {0}", name);
		// MORAVA_CORE_TRACE("  Member Count: {0}", memberCount);
		MORAVA_CORE_TRACE("  Descriptor Set: {0}", descriptorSet);
		MORAVA_CORE_TRACE("  Binding Point: {0}", binding);
		// MORAVA_CORE_TRACE("  Size: {0}", size);
		MORAVA_CORE_TRACE("--------------------------");
	}

	MORAVA_CORE_TRACE("==========================");
}

void VulkanShader::CreateDescriptors()
{
	VkDevice device = VulkanContext::GetCurrentDevice()->GetVulkanDevice();

	//////////////////////////////////////////////////////////////////////
	// Descriptor Pool
	//////////////////////////////////////////////////////////////////////

	// We need to tell the API the number of max. requested descriptors per type
	m_TypeCounts.clear();
	for (auto&& [set, shaderDescriptorSet] : m_ShaderDescriptorSets)
	{
		// m_TypeCounts.insert(std::make_pair(0, std::vector<VkDescriptorPoolSize>()));
		if (shaderDescriptorSet.UniformBuffers.size())
		{
			VkDescriptorPoolSize& typeCount = m_TypeCounts[set].emplace_back();
			typeCount.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
			typeCount.descriptorCount = static_cast<uint32_t>(shaderDescriptorSet.UniformBuffers.size());
		}

		AddImagePoolSizes(m_TypeCounts[set], shaderDescriptorSet.ImageSamplers, 1);
		AddImagePoolSizes(m_TypeCounts[set], shaderDescriptorSet.Samplers, 1);

		if (shaderDescriptorSet.StorageImages.size())
		{
			VkDescriptorPoolSize& typeCount = m_TypeCounts[set].emplace_back();
			typeCount.type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			typeCount.descriptorCount = GetDescriptorCount(shaderDescriptorSet.StorageImages, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
		}

		if (shaderDescriptorSet.StorageBuffers.size())
		{
			VkDescriptorPoolSize& typeCount = m_TypeCounts[set].emplace_back();
			typeCount.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
			typeCount.descriptorCount = static_cast<uint32_t>(shaderDescriptorSet.StorageBuffers.size());
		}

		if (shaderDescriptorSet.AccelerationStructures.size())
		{
			VkDescriptorPoolSize& typeCount = m_TypeCounts[set].emplace_back();
			typeCount.type = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
			typeCount.descriptorCount = static_cast<uint32_t>(shaderDescriptorSet.AccelerationStructures.size());
		}

#if 0
		// TODO: Move this to the centralized renderer
		// Create the global descriptor pool
		// All descriptors used in this example are allocated from this pool
		VkDescriptorPoolCreateInfo descriptorPoolInfo = {};
		descriptorPoolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
		// Once you bind a descriptor set and use it in a vkCmdDraw() function, you can no longer modify it unless you specify the
		// descriptorPoolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
		descriptorPoolInfo.pNext = nullptr;
		descriptorPoolInfo.poolSizeCount = (uint32_t)m_TypeCounts.at(set).size();
		descriptorPoolInfo.pPoolSizes = m_TypeCounts.at(set).data();
		descriptorPoolInfo.maxSets = 1;

		VK_CHECK_RESULT(vkCreateDescriptorPool(device, &descriptorPoolInfo, nullptr, &m_DescriptorPool));
#endif

		//////////////////////////////////////////////////////////////////////
		// Descriptor Set Layout
		//////////////////////////////////////////////////////////////////////

		std::vector<VkDescriptorSetLayoutBinding> layoutBindings;
		// What a bindless array's binding needs (in the order of layoutBindings; the other bindings have none): only
		// the elements a shader reads must hold an image, and free elements may be written while the set is in use
		std::unordered_map<uint32_t, VkDescriptorBindingFlags> bindingFlagsByBinding;
		for (auto& [binding, uniformBuffer] : shaderDescriptorSet.UniformBuffers)
		{
			VkDescriptorSetLayoutBinding& layoutBinding = layoutBindings.emplace_back();
			layoutBinding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
			layoutBinding.descriptorCount = 1;
			layoutBinding.stageFlags = uniformBuffer.ShaderStage;
			layoutBinding.pImmutableSamplers = nullptr;
			layoutBinding.binding = binding;

			VkWriteDescriptorSet& set = shaderDescriptorSet.WriteDescriptorSets[uniformBuffer.Name];
			set = {};
			set.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			set.descriptorType = layoutBinding.descriptorType; // VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
			set.descriptorCount = 1;
			set.dstBinding = layoutBinding.binding;

			AllocateUniformBuffer(uniformBuffer);
		}

		for (auto& [binding, imageSampler] : shaderDescriptorSet.ImageSamplers)
		{
			VkDescriptorSetLayoutBinding& layoutBinding = layoutBindings.emplace_back();
			layoutBinding.descriptorType = imageSampler.DescriptorType; // with or without its own sampler
			layoutBinding.descriptorCount = imageSampler.ArraySize; // must match the array size in the shader
			layoutBinding.stageFlags = imageSampler.ShaderStage;
			layoutBinding.pImmutableSamplers = nullptr;
			layoutBinding.binding = binding;
			if (imageSampler.Bindless)
			{
				bindingFlagsByBinding[binding] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
					VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
			}

			MORAVA_CORE_ASSERT(shaderDescriptorSet.UniformBuffers.find(binding) == shaderDescriptorSet.UniformBuffers.end(), "Binding is already present in m_UniformBuffers!");

			VkWriteDescriptorSet& set = shaderDescriptorSet.WriteDescriptorSets[imageSampler.Name];
			set = {};
			set.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			set.descriptorType = layoutBinding.descriptorType; // COMBINED_IMAGE_SAMPLER or SAMPLED_IMAGE
			set.descriptorCount = 1;
			set.dstBinding = layoutBinding.binding;
		}

		// The shared samplers: fixed in the layout (pImmutableSamplers points into the map, which isn't changed until the
		// layout is created), so the sets need no write for them
		for (auto& [binding, sampler] : shaderDescriptorSet.Samplers)
		{
			VkDescriptorSetLayoutBinding& layoutBinding = layoutBindings.emplace_back();
			layoutBinding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
			layoutBinding.descriptorCount = 1;
			layoutBinding.stageFlags = sampler.ShaderStage;
			layoutBinding.pImmutableSamplers = sampler.ImmutableSampler ? &sampler.ImmutableSampler : nullptr;
			layoutBinding.binding = binding;
		}

		for (auto& [binding, storageImage] : shaderDescriptorSet.StorageImages)
		{
			VkDescriptorSetLayoutBinding& layoutBinding = layoutBindings.emplace_back();
			layoutBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			layoutBinding.descriptorCount = storageImage.ArraySize; // must match the array size in the shader
			layoutBinding.stageFlags = storageImage.ShaderStage;
			layoutBinding.pImmutableSamplers = nullptr;

			// uint32_t binding = bindingAndSet & 0xffffffff;
			// uint32_t descriptorSet = (bindingAndSet >> 32);
			layoutBinding.binding = binding;

			MORAVA_CORE_ASSERT(shaderDescriptorSet.UniformBuffers.find(binding) == shaderDescriptorSet.UniformBuffers.end(), "Binding is already present in m_UniformBuffers!");
			MORAVA_CORE_ASSERT(shaderDescriptorSet.ImageSamplers.find(binding) == shaderDescriptorSet.ImageSamplers.end(), "Binding is already present in m_ImageSamplers!");

			VkWriteDescriptorSet& set = shaderDescriptorSet.WriteDescriptorSets[storageImage.Name];
			set = {};
			set.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			set.descriptorType = layoutBinding.descriptorType; // VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
			set.descriptorCount = 1;
			set.dstBinding = layoutBinding.binding;
			// set.dstSet = descriptorSet;
		}

		for (auto& [binding, storageBuffer] : shaderDescriptorSet.StorageBuffers)
		{
			VkDescriptorSetLayoutBinding& layoutBinding = layoutBindings.emplace_back();
			layoutBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
			layoutBinding.descriptorCount = 1;
			layoutBinding.stageFlags = storageBuffer.ShaderStage;
			layoutBinding.pImmutableSamplers = nullptr;
			layoutBinding.binding = binding;

			MORAVA_CORE_ASSERT(shaderDescriptorSet.UniformBuffers.find(binding) == shaderDescriptorSet.UniformBuffers.end(), "Binding is already present in m_UniformBuffers!");
			MORAVA_CORE_ASSERT(shaderDescriptorSet.ImageSamplers.find(binding) == shaderDescriptorSet.ImageSamplers.end(), "Binding is already present in m_ImageSamplers!");

			// The buffer is the caller's: pBufferInfo is set when the set is written
			VkWriteDescriptorSet& set = shaderDescriptorSet.WriteDescriptorSets[storageBuffer.Name];
			set = {};
			set.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			set.descriptorType = layoutBinding.descriptorType; // VK_DESCRIPTOR_TYPE_STORAGE_BUFFER
			set.descriptorCount = 1;
			set.dstBinding = layoutBinding.binding;
		}

		for (auto& [binding, accelerationStructure] : shaderDescriptorSet.AccelerationStructures)
		{
			VkDescriptorSetLayoutBinding& layoutBinding = layoutBindings.emplace_back();
			layoutBinding.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
			layoutBinding.descriptorCount = 1;
			layoutBinding.stageFlags = accelerationStructure.ShaderStage;
			layoutBinding.pImmutableSamplers = nullptr;
			layoutBinding.binding = binding;

			// The structure is the caller's: a VkWriteDescriptorSetAccelerationStructureKHR goes into pNext when the set is written
			VkWriteDescriptorSet& set = shaderDescriptorSet.WriteDescriptorSets[accelerationStructure.Name];
			set = {};
			set.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			set.descriptorType = layoutBinding.descriptorType; // VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR
			set.descriptorCount = 1;
			set.dstBinding = layoutBinding.binding;
		}

		VkDescriptorSetLayoutCreateInfo descriptorLayout = {};
		descriptorLayout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		descriptorLayout.pNext = nullptr;
		descriptorLayout.bindingCount = static_cast<uint32_t>(layoutBindings.size());
		descriptorLayout.pBindings = layoutBindings.data();

		std::vector<VkDescriptorBindingFlags> bindingFlags(layoutBindings.size(), 0);
		VkDescriptorSetLayoutBindingFlagsCreateInfo bindingFlagsInfo = {};
		if (shaderDescriptorSet.UpdateAfterBind)
		{
			for (size_t i = 0; i < layoutBindings.size(); i++)
			{
				auto flags = bindingFlagsByBinding.find(layoutBindings[i].binding);
				bindingFlags[i] = flags != bindingFlagsByBinding.end() ? flags->second : 0;
			}
			bindingFlagsInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
			bindingFlagsInfo.bindingCount = static_cast<uint32_t>(bindingFlags.size());
			bindingFlagsInfo.pBindingFlags = bindingFlags.data();
			descriptorLayout.pNext = &bindingFlagsInfo;
			descriptorLayout.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
		}

		std::string contents;
		DescribeBindings(contents, "uniform buffer", shaderDescriptorSet.UniformBuffers);
		DescribeBindings(contents, "texture", shaderDescriptorSet.ImageSamplers);
		DescribeBindings(contents, "sampler", shaderDescriptorSet.Samplers);
		DescribeBindings(contents, "storage buffer", shaderDescriptorSet.StorageBuffers);
		DescribeBindings(contents, "storage image", shaderDescriptorSet.StorageImages);
		DescribeBindings(contents, "acceleration structure", shaderDescriptorSet.AccelerationStructures);
		MORAVA_CORE_INFO("Descriptor set layout {0} of {1}: {2}", set, m_Name, contents);

		// A declared layout with the same bindings takes the reflected one's place (see DeclareSetLayout)
		m_DeclaredLayouts.erase(set);
		if (RHI::BindingLayout* declaredLayout = FindDeclaredLayout(set, layoutBindings, shaderDescriptorSet.UpdateAfterBind))
		{
			m_DeclaredLayouts[set] = RHI::BindingLayoutHandle(declaredLayout);
			m_DescriptorSetLayouts[set] = RHI::Vulkan::GetVkDescriptorSetLayout(declaredLayout);
			continue;
		}
		VK_CHECK_RESULT(vkCreateDescriptorSetLayout(device, &descriptorLayout, nullptr, &m_DescriptorSetLayouts[set]));
	}
}

void VulkanShader::AllocateUniformBuffer(UniformBuffer& dst)
{
	CreateUniformBuffer(dst, dst.Size, m_Name + " " + dst.Name);
}

void VulkanShader::CreateUniformBuffer(UniformBuffer& buffer, uint32_t size, const std::string& debugName)
{
	RHI::BufferDesc desc;
	desc.ByteSize = size;
	desc.IsConstantBuffer = true;
	desc.CpuAccess = RHI::CpuAccess::Write;
	desc.DebugName = debugName;
	buffer.Handle = RHI::GetDevice()->CreateBuffer(desc);
	buffer.Buffer = RHI::Vulkan::GetVkBuffer(buffer.Handle.Get());
	buffer.Mapped = buffer.Handle ? RHI::GetDevice()->MapBuffer(buffer.Handle.Get(), RHI::CpuAccess::Write) : nullptr;
	buffer.Size = size;
	buffer.Descriptor = { buffer.Buffer, 0, size };
}

//	ShaderMaterialDescriptorSet VulkanShader::AllocateDescriptorSet(uint32_t set)
//	{
//		return ShaderMaterialDescriptorSet();
//	}

VulkanShader::ShaderMaterialDescriptorSet VulkanShader::CreateDescriptorSets(uint32_t set)
{
	ShaderMaterialDescriptorSet result;

	VkDevice device = VulkanContext::GetCurrentDevice()->GetVulkanDevice();

	MORAVA_CORE_ASSERT(m_TypeCounts.find(set) != m_TypeCounts.end());

	// TODO: Move this to the centralized renderer
	VkDescriptorPoolCreateInfo descriptorPoolInfo = {};
	descriptorPoolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	descriptorPoolInfo.pNext = nullptr;
	descriptorPoolInfo.poolSizeCount = (uint32_t)m_TypeCounts.at(set).size();
	descriptorPoolInfo.pPoolSizes = m_TypeCounts.at(set).data();
	descriptorPoolInfo.maxSets = 1;
	if (m_ShaderDescriptorSets.at(set).UpdateAfterBind)
	{
		descriptorPoolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT; // a set with a bindless array
	}

	VK_CHECK_RESULT(vkCreateDescriptorPool(device, &descriptorPoolInfo, nullptr, &result.Pool));

	// Allocate a new descriptor set from the global descriptor pool
	VkDescriptorSetAllocateInfo allocInfo = {};
	allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	allocInfo.descriptorPool = result.Pool;
	allocInfo.descriptorSetCount = 1;
	allocInfo.pSetLayouts = &m_DescriptorSetLayouts[set];

	result.DescriptorSets.emplace_back();
	VK_CHECK_RESULT(vkAllocateDescriptorSets(device, &allocInfo, result.DescriptorSets.data()));
	return result;
}

VulkanShader::ShaderMaterialDescriptorSet VulkanShader::CreateDescriptorSets(uint32_t set, uint32_t numberOfSets)
{
	ShaderMaterialDescriptorSet result{};

	VkDevice device = VulkanContext::GetCurrentDevice()->GetVulkanDevice();

	std::unordered_map<uint32_t, std::vector<VkDescriptorPoolSize>> poolSizes;
	for (auto&& [set, shaderDescriptorSet] : m_ShaderDescriptorSets)
	{
		if (shaderDescriptorSet.UniformBuffers.size())
		{
			VkDescriptorPoolSize& typeCount = poolSizes[set].emplace_back();
			typeCount.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
			typeCount.descriptorCount = static_cast<uint32_t>(shaderDescriptorSet.UniformBuffers.size()) * numberOfSets;
		}
		// The shared samplers too: a binding with an immutable sampler still takes its descriptor from the pool
		AddImagePoolSizes(poolSizes[set], shaderDescriptorSet.ImageSamplers, numberOfSets);
		AddImagePoolSizes(poolSizes[set], shaderDescriptorSet.Samplers, numberOfSets);
		if (shaderDescriptorSet.StorageImages.size())
		{
			VkDescriptorPoolSize& typeCount = poolSizes[set].emplace_back();
			typeCount.type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			typeCount.descriptorCount = GetDescriptorCount(shaderDescriptorSet.StorageImages, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) * numberOfSets;
		}
		if (shaderDescriptorSet.StorageBuffers.size())
		{
			VkDescriptorPoolSize& typeCount = poolSizes[set].emplace_back();
			typeCount.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
			typeCount.descriptorCount = static_cast<uint32_t>(shaderDescriptorSet.StorageBuffers.size()) * numberOfSets;
		}
		if (shaderDescriptorSet.AccelerationStructures.size())
		{
			VkDescriptorPoolSize& typeCount = poolSizes[set].emplace_back();
			typeCount.type = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
			typeCount.descriptorCount = static_cast<uint32_t>(shaderDescriptorSet.AccelerationStructures.size()) * numberOfSets;
		}

	}

	if (poolSizes.find(set) == poolSizes.end())
	{
		// MORAVA_CORE_ASSERT(poolSizes.find(set) != poolSizes.end());
		Log::GetLogger()->error("VulkanShader::CreateDescriptorSets('{0}, {1}') - descriptor set not found in 'poolSizes'!", set, numberOfSets);
	}

	// TODO: Move this to the centralized renderer
	VkDescriptorPoolCreateInfo descriptorPoolInfo = {};
	descriptorPoolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	descriptorPoolInfo.pNext = nullptr;
	descriptorPoolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.at(set).size());
	descriptorPoolInfo.pPoolSizes = poolSizes.at(set).data();
	descriptorPoolInfo.maxSets = numberOfSets;
	if (m_ShaderDescriptorSets.at(set).UpdateAfterBind)
	{
		descriptorPoolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT; // sets with a bindless array
	}

	VK_CHECK_RESULT(vkCreateDescriptorPool(device, &descriptorPoolInfo, nullptr, &result.Pool));

	result.DescriptorSets.resize(numberOfSets);

	for (uint32_t i = 0; i < numberOfSets; i++)
	{
		VkDescriptorSetAllocateInfo allocInfo = {};
		allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		allocInfo.descriptorPool = result.Pool;
		allocInfo.descriptorSetCount = 1;
		allocInfo.pSetLayouts = &m_DescriptorSetLayouts[set];

		VK_CHECK_RESULT(vkAllocateDescriptorSets(device, &allocInfo, &result.DescriptorSets[i]));
	}
	return result;
}

const VkWriteDescriptorSet* VulkanShader::GetDescriptorSet(const std::string& name, uint32_t set) const
{
	MORAVA_CORE_ASSERT(m_ShaderDescriptorSets.find(set) != m_ShaderDescriptorSets.end());
	if (m_ShaderDescriptorSets.at(set).WriteDescriptorSets.find(name) == m_ShaderDescriptorSets.at(set).WriteDescriptorSets.end())
	{
		// HZ_CORE_WARN("Shader {0} does not contain requested descriptor set {1}", m_Name, name);
		Log::GetLogger()->warn("Shader {0} does not contain requested descriptor set {1}", m_Name, name);
		return nullptr;
	}
	return &m_ShaderDescriptorSets.at(set).WriteDescriptorSets.at(name);
}

// does not exist in Vulkan Week version, added later
// The pipeline layout's set layouts, indexed by set number (element i is set i). m_DescriptorSetLayouts is an unordered map,
// so the sets are put in order explicitly. A set number the shader doesn't use (e.g. sets 0 and 2 only) gets an empty layout.
std::vector<VkDescriptorSetLayout> VulkanShader::GetAllDescriptorSetLayouts()
{
	uint32_t setCount = 0;
	for (const auto& [set, layout] : m_DescriptorSetLayouts)
	{
		setCount = std::max(setCount, set + 1);
	}

	std::vector<VkDescriptorSetLayout> result(setCount, VK_NULL_HANDLE);
	for (uint32_t set = 0; set < setCount; set++)
	{
		auto it = m_DescriptorSetLayouts.find(set);
		if (it == m_DescriptorSetLayouts.end())
		{
			VkDescriptorSetLayoutCreateInfo emptyLayout = {};
			emptyLayout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
			VK_CHECK_RESULT(vkCreateDescriptorSetLayout(VulkanContext::GetCurrentDevice()->GetVulkanDevice(), &emptyLayout, nullptr, &m_DescriptorSetLayouts[set]));
			it = m_DescriptorSetLayouts.find(set);
		}
		result[set] = it->second;
	}
	return result;
}

uint32_t VulkanShader::GetMaterialDescriptorSetIndex() const
{
	return m_ShaderDescriptorSets.size() > 1 && m_ShaderDescriptorSets.find(MaterialDescriptorSet) != m_ShaderDescriptorSets.end() ? MaterialDescriptorSet : 0;
}

VulkanShader::UniformBuffer& VulkanShader::GetUniformBuffer(uint32_t binding, uint32_t set)
{
	// Keyed by binding point: bindings don't have to be contiguous (set 0 of the PBR shaders uses 0, 1 and 5)
	auto& uniformBuffers = m_ShaderDescriptorSets.at(set).UniformBuffers;
	MORAVA_CORE_ASSERT(uniformBuffers.find(binding) != uniformBuffers.end());
	return uniformBuffers.at(binding);
}

static const char* VkShaderStageCachedFileExtension(VkShaderStageFlagBits stage)
{
	switch (stage)
	{
	case VK_SHADER_STAGE_VERTEX_BIT:   return ".cached_vulkan.vert";
	case VK_SHADER_STAGE_FRAGMENT_BIT: return ".cached_vulkan.frag";
	case VK_SHADER_STAGE_COMPUTE_BIT:  return ".cached_vulkan.comp";
	default: break;
	}
	Log::GetLogger()->error("Invalid VkShaderStageFlagBits value '{0}'!", static_cast<int>(stage));
	MORAVA_CORE_ASSERT(false, "Invalid VkShaderStageFlagBits value!");
	return "";
}

static VulkanShader::CompileFunction s_Compiler = nullptr;

void VulkanShader::SetCompiler(CompileFunction compiler)
{
	s_Compiler = compiler;
}

bool VulkanShader::CompileOrGetVulkanBinary(const std::string& assetPath, const std::unordered_map<VkShaderStageFlagBits, std::string>& sources,
	std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>>& outputBinary, bool forceCompile, std::string& error)
{
	for (const auto& [stage, source] : sources)
	{
		auto extension = VkShaderStageCachedFileExtension(stage);
		const std::filesystem::path p = assetPath;
		const std::filesystem::path path = p.parent_path() / "cached" / (p.filename().string() + extension);
		const std::string cachedFilePath = path.string();

		if (!forceCompile)
		{
			// Ignore a cached binary that is older than its .glsl source or a file it includes, so shader edits take effect
			std::error_code sourceTimeError, cacheTimeError;
			auto sourceTime = std::filesystem::last_write_time(p, sourceTimeError);
			std::set<std::filesystem::path> includes;
			CollectShaderIncludes(p, includes);
			for (const std::filesystem::path& include : includes)
			{
				std::error_code includeTimeError;
				auto includeTime = std::filesystem::last_write_time(include, includeTimeError);
				if (!includeTimeError && includeTime > sourceTime)
				{
					sourceTime = includeTime;
				}
			}
			auto cacheTime = std::filesystem::last_write_time(path, cacheTimeError);
			bool cacheIsStale = !sourceTimeError && !cacheTimeError && cacheTime < sourceTime;

			FILE* f = cacheIsStale ? nullptr : fopen(cachedFilePath.c_str(), "rb");
			if (f)
			{
				fseek(f, 0, SEEK_END);
				uint64_t size = ftell(f);
				fseek(f, 0, SEEK_SET);
				outputBinary[stage] = std::vector<uint32_t>(size / sizeof(uint32_t));
				if (fread(outputBinary[stage].data(), sizeof(uint32_t), outputBinary[stage].size(), f) != outputBinary[stage].size()) // truncated or unreadable cache: compiled again below
				{
					outputBinary[stage].clear();
				}
				fclose(f);
			}
		}

		if (outputBinary[stage].size() == 0)
		{
			if (!s_Compiler)
			{
				error = "the shader cache has no current '" + cachedFilePath + "', and a player doesn't compile shaders (build a pack, or run the editor once)";
				return false;
			}
			if (!s_Compiler(source, stage, assetPath, outputBinary[stage], error))
			{
				return false;
			}

			// Cache compiled shader
			std::error_code folderError; // the cache folder is in .gitignore: a fresh clone has none
			std::filesystem::create_directories(path.parent_path(), folderError);
			FILE* f = fopen(cachedFilePath.c_str(), "wb");
			if (f)
			{
				fwrite(outputBinary[stage].data(), sizeof(uint32_t), outputBinary[stage].size(), f);
				fclose(f);
			}
			else
			{
				Log::GetLogger()->warn("Shader cache file '{0}' can't be written; the shader is compiled again next time", cachedFilePath);
			}
		}
	}
	return true;
}

// A pack's shader entry: the number of stages, then per stage its flag, its number of words and the words
bool VulkanShader::Cook(const std::string& path, std::vector<uint8_t>& bytes, std::string& error)
{
	std::string source;
	if (!ReadTextFile(path, source))
	{
		error = "it can't be read";
		return false;
	}
	const std::unordered_map<VkShaderStageFlagBits, std::string> sources = PreProcess(source);
	std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>> stages;
	if (!CompileOrGetVulkanBinary(path, sources, stages, false, error))
	{
		return false;
	}

	const std::map<VkShaderStageFlagBits, std::vector<uint32_t>> ordered(stages.begin(), stages.end()); // the same shader makes the same bytes
	bytes.clear();
	auto append = [&bytes](const void* data, size_t size)
	{
		const uint8_t* first = static_cast<const uint8_t*>(data);
		bytes.insert(bytes.end(), first, first + size);
	};
	const uint32_t stageCount = (uint32_t)ordered.size();
	append(&stageCount, sizeof(stageCount));
	for (const auto& [stage, words] : ordered)
	{
		const uint32_t header[2] = { (uint32_t)stage, (uint32_t)words.size() };
		append(header, sizeof(header));
		append(words.data(), words.size() * sizeof(uint32_t));
	}
	return true;
}

static bool ReadCookedShader(const std::vector<uint8_t>& bytes, std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>>& stages)
{
	size_t position = 0;
	auto take = [&](void* data, size_t size)
	{
		if (bytes.size() - position < size)
		{
			return false;
		}
		memcpy(data, bytes.data() + position, size);
		position += size;
		return true;
	};
	uint32_t stageCount = 0;
	if (!take(&stageCount, sizeof(stageCount)))
	{
		return false;
	}
	for (uint32_t i = 0; i < stageCount; i++)
	{
		uint32_t header[2] = {};
		if (!take(header, sizeof(header)) || header[1] > bytes.size() / sizeof(uint32_t))
		{
			return false;
		}
		std::vector<uint32_t>& words = stages[(VkShaderStageFlagBits)header[0]];
		words.resize(header[1]);
		if (!take(words.data(), words.size() * sizeof(uint32_t)))
		{
			return false;
		}
	}
	return stageCount > 0;
}

static VkShaderStageFlagBits ShaderTypeFromString(const std::string& type)
{
	if (type == "vertex")                       return VK_SHADER_STAGE_VERTEX_BIT;
	if (type == "fragment" || type == "pixel")  return VK_SHADER_STAGE_FRAGMENT_BIT;
	if (type == "compute")                      return VK_SHADER_STAGE_COMPUTE_BIT;
	
	return VK_SHADER_STAGE_FLAG_BITS_MAX_ENUM;
}

std::unordered_map<VkShaderStageFlagBits, std::string> VulkanShader::PreProcess(const std::string& source)
{
	std::unordered_map<VkShaderStageFlagBits, std::string> shaderSources;

	const char* typeToken = "#type";
	size_t typeTokenLength = strlen(typeToken);
	size_t pos = source.find(typeToken, 0);
	while (pos != std::string::npos)
	{
		size_t eol = source.find_first_of("\r\n", pos);
		MORAVA_CORE_ASSERT(eol != std::string::npos, "Syntax error");
		size_t begin = pos + typeTokenLength + 1;
		std::string type = source.substr(begin, eol - begin);
		MORAVA_CORE_ASSERT(type == "vertex" || type == "fragment" || type == "pixel" || type == "compute", "Invalid shader type specified");

		size_t nextLinePos = source.find_first_not_of("\r\n", eol);
		pos = source.find(typeToken, nextLinePos);
		auto shaderType = ShaderTypeFromString(type);
		shaderSources[shaderType] = source.substr(nextLinePos, pos - (nextLinePos == std::string::npos ? source.size() - 1 : nextLinePos));
	}

	return shaderSources;
}

void VulkanShader::Bind() {}

uint32_t VulkanShader::GetRendererID() const { return 0; }

void VulkanShader::ClearUniformBuffers()
{
	s_UniformBuffers.clear();
}

size_t VulkanShader::GetHash() const
{
	return std::hash<std::string>{}(m_AssetPath);
}

void VulkanShader::SetUniformBuffer(const std::string& name, const void* data, uint32_t size) {}

/****
const std::vector<VkPipelineShaderStageCreateInfo>& VulkanShader::GetShaderStages() const
{
	std::vector<VkPipelineShaderStageCreateInfo> shaderStages;
	for (auto [stage, pipelineShaderStageCreateInfo] : m_ShaderStages)
	{
		shaderStages.push_back(pipelineShaderStageCreateInfo);
	}
	return shaderStages;
}
****/

void VulkanShader::SetUniform(const std::string& fullname, float value) {}

void VulkanShader::SetUniform(const std::string& fullname, int value) {}

void VulkanShader::SetUniform(const std::string& fullname, const glm::vec2& value) {}

void VulkanShader::SetUniform(const std::string& fullname, const glm::vec3& value) {}

void VulkanShader::SetUniform(const std::string& fullname, const glm::vec4& value) {}

void VulkanShader::SetUniform(const std::string& fullname, const glm::mat3& value) {}

void VulkanShader::SetUniform(const std::string& fullname, const glm::mat4& value) {}

void VulkanShader::SetUniform(const std::string& fullname, uint32_t value) {}

void VulkanShader::SetInt(const std::string& name, int value) {}

void VulkanShader::SetUInt(const std::string& name, uint32_t value) {}

void VulkanShader::SetFloat(const std::string& name, float value) {}

void VulkanShader::SetFloat2(const std::string& name, const glm::vec2& value) {}

void VulkanShader::SetFloat3(const std::string& name, const glm::vec3& value) {}

void VulkanShader::SetFloat4(const std::string& name, const glm::vec4& value) {}

void VulkanShader::SetMat4(const std::string& name, const glm::mat4& value) {}

void VulkanShader::SetMat4FromRenderThread(const std::string& name, const glm::mat4& value, bool bind /*= true*/) {}

void VulkanShader::SetIntArray(const std::string& name, int* values, uint32_t size) {}

// std::unordered_map<std::string, ShaderBuffer> VulkanShader::GetShaderBuffers() const {}

const std::unordered_map<std::string, ShaderResourceDeclaration>& VulkanShader::GetResources() const { static const std::unordered_map<std::string, ShaderResourceDeclaration> s_Empty; return s_Empty; }

void VulkanShader::AddShaderReloadedCallback(const ShaderReloadedCallback& callback) {}

// With two frames in flight (VulkanFrameSync.h) the last frame may still read the buffer: the CPU writes a copy
// of it, which Present copies into the buffer once that frame is done. With one, into the buffer itself (mapped)
void* VulkanShader::MapUniformBuffer(uint32_t bindingPoint, uint32_t set)
{
	MORAVA_CORE_ASSERT(m_ShaderDescriptorSets.find(set) != m_ShaderDescriptorSets.end());
	const UniformBuffer& buffer = m_ShaderDescriptorSets.at(set).UniformBuffers.at(bindingPoint);
	if (VulkanFrameSync::IsDeferring())
	{
		return VulkanFrameSync::BeginUniformWrite(buffer.Mapped, buffer.Size);
	}
	return buffer.Mapped;
}

void VulkanShader::UnmapUniformBuffer(uint32_t bindingPoint, uint32_t set)
{
	MORAVA_CORE_ASSERT(m_ShaderDescriptorSets.find(set) != m_ShaderDescriptorSets.end());
	const UniformBuffer& buffer = m_ShaderDescriptorSets.at(set).UniformBuffers.at(bindingPoint);
	if (VulkanFrameSync::IsDeferring())
	{
		VulkanFrameSync::EndUniformWrite(buffer.Mapped);
	}
}
