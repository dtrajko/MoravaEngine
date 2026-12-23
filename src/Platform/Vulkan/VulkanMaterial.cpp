/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "VulkanMaterial.h"

#include "Renderer/Resources/RenderServices.h"

#include "Platform/Vulkan/VulkanContext.h"
#include "Platform/Vulkan/VulkanTexture.h"
#include "Platform/Vulkan/VulkanImage.h"


namespace H2M
{

	VulkanMaterial::VulkanMaterial(const Ref<Shader>& shader, const std::string& name)
		: ShaderMaterial(shader, name)
	{
		m_WriteDescriptors = std::vector<VkWriteDescriptorSet>();

		m_Shader->AddShaderReloadedCallback(std::bind(&VulkanMaterial::OnShaderReloaded, this));
		AllocateStorage();

		m_MaterialFlags |= (uint32_t)MaterialFlagLegacy::DepthTest;
		m_MaterialFlags |= (uint32_t)MaterialFlagLegacy::Blend;

		// Ref<VulkanMaterial> instance = this;
		// HazelRenderer::Submit([instance]() mutable {});
		{
			// The material's own descriptor set: the material set of the shader (set 1 of the mesh shaders, see
			// VulkanShader::MaterialDescriptorSet), or set 0 of a single-set shader
			auto shader = GetShader().As<VulkanShader>();
			const uint32_t materialSet = shader->GetMaterialDescriptorSetIndex();
			m_DescriptorSet = shader->CreateDescriptorSets(materialSet);

			// Uniform buffers in that set (the mesh shaders have none: their buffers are per frame or per object)
			std::vector<uint32_t> uniformBufferBindings;
			auto descriptorSetIt = shader->GetShaderDescriptorSets().find(materialSet);
			if (descriptorSetIt != shader->GetShaderDescriptorSets().end())
			{
				for (const auto& [binding, uniformBuffer] : descriptorSetIt->second.UniformBuffers)
				{
					uniformBufferBindings.push_back(binding);
				}
			}

			for (uint32_t binding : uniformBufferBindings)
			{
				auto& uniformBuffer = shader->GetUniformBuffer(binding, materialSet);
				VkWriteDescriptorSet writeDescriptorSet = {};
				writeDescriptorSet.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
				writeDescriptorSet.dstSet = *m_DescriptorSet.DescriptorSets.data();
				writeDescriptorSet.descriptorCount = (uint32_t)m_DescriptorSet.DescriptorSets.size();
				writeDescriptorSet.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
				writeDescriptorSet.pBufferInfo = &uniformBuffer.Descriptor;
				writeDescriptorSet.dstBinding = uniformBuffer.BindingPoint;
				m_WriteDescriptors.push_back(writeDescriptorSet);
			}
		}

		// Init();
		// HazelRenderer::RegisterShaderDependency(shader, Ref<ShaderMaterial>(this));
	}

	VulkanMaterial::~VulkanMaterial()
	{
		Log::GetLogger()->debug("Destroy VulkanMaterial!");
	}

	void VulkanMaterial::AllocateStorage()
	{
		const auto& shaderBuffers = m_Shader->GetShaderBuffers();
		
		uint32_t size = 0;
		for (auto [name, shaderBuffer] : shaderBuffers) {
			size += shaderBuffer.Size;
		}
		
		if (size == 0) {
			Log::GetLogger()->warn("Shader has no material buffers - cannot set uniforms!");
			// Don't allocate minimum buffer; leave it uninitialized or throw
		} else {
			m_UniformStorageBuffer.Allocate(size);
		}
		
		m_UniformStorageBuffer.ZeroInitialize();
	}

	void VulkanMaterial::Init()
	{
		AllocateStorage();

		m_MaterialFlags |= (uint32_t)MaterialFlagLegacy::DepthTest;
		m_MaterialFlags |= (uint32_t)MaterialFlagLegacy::Blend;

		// TODO: Maybe get the descriptor set from the pipeline
		Ref<VulkanShader> vulkanShader = m_Shader.As<VulkanShader>();
		for (uint32_t i = 0; i < vulkanShader->GetUniformBufferCount(); i++)
		{
			// auto& uniformBuffer = vulkanShader->GetUniformBuffer(i);
			auto& uniformBuffer = vulkanShader->GetUniformBuffer();
			VkWriteDescriptorSet writeDescriptorSet = {};
			writeDescriptorSet.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writeDescriptorSet.descriptorCount = 1;
			writeDescriptorSet.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
			writeDescriptorSet.pBufferInfo = &uniformBuffer.Descriptor;
			writeDescriptorSet.dstBinding = uniformBuffer.BindingPoint;
			m_WriteDescriptors.push_back(writeDescriptorSet);
		}

		// Ref<VulkanMaterial> instance = this;
		// HazelRenderer::Submit([=]() mutable
		// {
		// });
		{
			auto shader = GetShader().As<VulkanShader>();
			m_DescriptorSet = shader->CreateDescriptorSets(shader->GetMaterialDescriptorSetIndex());
		}
	}

	void VulkanMaterial::Invalidate()
	{
		auto shader = m_Shader.As<VulkanShader>();
		m_DescriptorSet = shader->CreateDescriptorSets(shader->GetMaterialDescriptorSetIndex());

		Ref<VulkanShader> vulkanShader = m_Shader.As<VulkanShader>();
		for (uint32_t i = 0; i < vulkanShader->GetUniformBufferCount(); i++)
		{
			// auto& uniformBuffer = vulkanShader->GetUniformBuffer(i);
			auto& uniformBuffer = vulkanShader->GetUniformBuffer();
			VkWriteDescriptorSet writeDescriptorSet = {};
			writeDescriptorSet.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writeDescriptorSet.descriptorCount = 1;
			writeDescriptorSet.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
			writeDescriptorSet.pBufferInfo = &uniformBuffer.Descriptor;
			writeDescriptorSet.dstBinding = uniformBuffer.BindingPoint;
			m_WriteDescriptors.push_back(writeDescriptorSet);
		}

		for (auto& descriptor : m_ResidentDescriptors) {
			m_PendingDescriptors.push_back(descriptor);
		}
	}

	void VulkanMaterial::OnShaderReloaded()
	{
		return;
		AllocateStorage();
	}

	const ShaderUniform* VulkanMaterial::FindUniformDeclaration(const std::string& name)
	{
		const auto& shaderBuffers = m_Shader->GetShaderBuffers();

		MORAVA_CORE_ASSERT(shaderBuffers.size() <= 1, "We currently only support ONE material buffer!");

		if (shaderBuffers.size() > 0)
		{
			const ShaderBuffer& buffer = (*shaderBuffers.begin()).second;
			if (buffer.Uniforms.find(name) == buffer.Uniforms.end())
			{
				return nullptr;
			}

			return &buffer.Uniforms.at(name);
		}
		return nullptr;
	}

	const ShaderResourceDeclaration* VulkanMaterial::FindResourceDeclaration(const std::string& name)
	{
		auto& resources = m_Shader->GetResources();

		if (!resources.size())
		{
			Log::GetLogger()->error("VulkanMaterial::FindResourceDeclaration - no resources found (name '{0}')!", name);
			return nullptr;
		}

		for (const auto& [n, resource] : resources)
		{
			if (resource.GetName() == name)
				return &resource;
		}
		return nullptr;
	}

	void VulkanMaterial::SetVulkanDescriptor(const std::string& name, const Ref<Texture2D>& texture)
	{
		// Ref<VulkanMaterial> instance = this;
		m_Textures.push_back(texture);
		// HazelRenderer::Submit([instance, name, texture]() mutable {});
		{
			const VkWriteDescriptorSet* wds = GetShader().As<VulkanShader>()->GetDescriptorSet(name, GetShader().As<VulkanShader>()->GetMaterialDescriptorSetIndex());
			MORAVA_CORE_ASSERT(wds);

			VkWriteDescriptorSet descriptorSet = *wds;
			descriptorSet.dstSet = m_DescriptorSet.DescriptorSets[0];
			auto& imageInfo = texture.As<VulkanTexture2D>()->GetVulkanDescriptorInfo();
			descriptorSet.pImageInfo = &imageInfo;
			m_WriteDescriptors.push_back(descriptorSet);
		}

		/**** BEGIN a more recent version ****/
		//	const ShaderResourceDeclaration* resource = FindResourceDeclaration(name);
		//	
		//	if (!resource)
		//	{
		//		// MORAVA_CORE_ASSERT(resource);
		//		Log::GetLogger()->error("VulkanMaterial::SetVulkanDescriptor - resource not found (name '{0}')!", name);
		//		return;
		//	}
		//	
		//	// Texture is already set
		//	if (resource->GetRegister() < m_Textures.size() && m_Textures[resource->GetRegister()] && texture->GetHash() == m_Textures[resource->GetRegister()]->GetHash())
		//		return;
		//	
		//	if (resource->GetRegister() >= m_Textures.size())
		//		m_Textures.resize(resource->GetRegister() + 1);
		//	m_Textures[resource->GetRegister()] = texture;
		//	
		//	const VkWriteDescriptorSet* wds = m_Shader.As<VulkanShader>()->GetDescriptorSet(name, m_Shader.As<VulkanShader>()->GetMaterialDescriptorSetIndex());
		//	MORAVA_CORE_ASSERT(wds);
		//	m_ResidentDescriptors.push_back(std::make_shared<PendingDescriptor>(PendingDescriptor{ PendingDescriptorType::Texture2D, *wds, {}, texture.As<HazelTexture>() /*, nullptr */ }));
		//	m_PendingDescriptors.push_back(m_ResidentDescriptors.back());
		/**** END a more recent version ****/
	}

	void VulkanMaterial::SetVulkanDescriptor(const std::string& name, const Ref<Texture2D>& texture, uint32_t arrayIndex)
	{
		const ShaderResourceDeclaration* resource = FindResourceDeclaration(name);
		MORAVA_CORE_ASSERT(resource);

		uint32_t binding = resource->GetRegister();
		// Texture is already set
		if (binding < m_TextureArrays.size() && m_TextureArrays[binding].size() < arrayIndex && texture->GetHash() == m_TextureArrays[binding][arrayIndex]->GetHash())
			return;

		if (binding >= m_TextureArrays.size())
			m_TextureArrays.resize(binding + 1);

		if (arrayIndex >= m_TextureArrays[binding].size())
			m_TextureArrays[binding].resize(arrayIndex + 1);

		m_TextureArrays[binding][arrayIndex] = texture;

		const VkWriteDescriptorSet* wds = m_Shader.As<VulkanShader>()->GetDescriptorSet(name, m_Shader.As<VulkanShader>()->GetMaterialDescriptorSetIndex());
		MORAVA_CORE_ASSERT(wds);
		if (m_ResidentDescriptorArrays.find(binding) == m_ResidentDescriptorArrays.end())
		{
			m_ResidentDescriptorArrays[binding] = std::make_shared<PendingDescriptorArray>(PendingDescriptorArray{ PendingDescriptorType::Texture2D, *wds, {}, {}, {} });
		}

		auto& residentDesriptorArray = m_ResidentDescriptorArrays.at(binding);
		if (arrayIndex >= residentDesriptorArray->Textures.size())
			residentDesriptorArray->Textures.resize(arrayIndex + 1);

		residentDesriptorArray->Textures[arrayIndex] = texture;

		//m_PendingDescriptors.push_back(m_ResidentDescriptors.at(binding));

		InvalidateDescriptorSets();
	}

	void VulkanMaterial::SetVulkanDescriptor(const std::string& name, const Ref<TextureCube>& texture)
	{
		const ShaderResourceDeclaration* resource = FindResourceDeclaration(name);
		MORAVA_CORE_ASSERT(resource);

		// Texture is already set
		if (resource->GetRegister() < m_Textures.size() && m_Textures[resource->GetRegister()] && texture->GetHash() == m_Textures[resource->GetRegister()]->GetHash())
			return;

		if (resource->GetRegister() >= m_Textures.size())
			m_Textures.resize(resource->GetRegister() + 1);
		m_Textures[resource->GetRegister()] = texture;

		const VkWriteDescriptorSet* wds = m_Shader.As<VulkanShader>()->GetDescriptorSet(name, m_Shader.As<VulkanShader>()->GetMaterialDescriptorSetIndex());
		MORAVA_CORE_ASSERT(wds);
		m_ResidentDescriptors.push_back(std::make_shared<PendingDescriptor>(PendingDescriptor{ PendingDescriptorType::TextureCube, *wds, {}, texture.As<Texture>() /*, nullptr */ }));
		m_PendingDescriptors.push_back(m_ResidentDescriptors.back());
	}

	void VulkanMaterial::SetVulkanDescriptor(const std::string& name, const VkDescriptorImageInfo& imageInfo)
	{
		const VkWriteDescriptorSet* wds = m_Shader.As<VulkanShader>()->GetDescriptorSet(name, m_Shader.As<VulkanShader>()->GetMaterialDescriptorSetIndex());
		MORAVA_CORE_ASSERT(wds);

		if (m_ImageInfos.find(name) != m_ImageInfos.end())
		{
			if (m_ImageInfos.at(name).imageView == imageInfo.imageView)
				return;
		}

		m_ImageInfos[name] = imageInfo;

		VkWriteDescriptorSet descriptorSet = *wds;
		descriptorSet.pImageInfo = &m_ImageInfos.at(name);
		m_WriteDescriptors.push_back(descriptorSet);
	}

	void VulkanMaterial::SetVulkanDescriptor(const std::string& name, const Ref<Image2D>& image)
	{
		const ShaderResourceDeclaration* resource = FindResourceDeclaration(name);
		MORAVA_CORE_ASSERT(resource);

		// TODO: replace with set/map
		if (resource->GetRegister() < m_Images.size() && m_Images[resource->GetRegister()] && m_ImageHashes.at(resource->GetRegister()) == image->GetHash())
			return;

		if (resource->GetRegister() >= m_Images.size())
			m_Images.resize(resource->GetRegister() + 1);
		m_Images[resource->GetRegister()] = image;
		m_ImageHashes[resource->GetRegister()] = image->GetHash();

		const VkWriteDescriptorSet* wds = m_Shader.As<VulkanShader>()->GetDescriptorSet(name, m_Shader.As<VulkanShader>()->GetMaterialDescriptorSetIndex());
		MORAVA_CORE_ASSERT(wds);
		// m_ResidentDescriptors.push_back(std::make_shared<PendingDescriptor>(PendingDescriptor{ PendingDescriptorType::TextureCube, *wds, {}, texture.As<HazelTexture>() /* , nullptr */ }));
		m_PendingDescriptors.push_back(m_ResidentDescriptors.back());
	}

	void VulkanMaterial::Set(const std::string& name, float value)
	{
		Set<float>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, int value)
	{
		Set<int>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, uint32_t value)
	{
		Set<uint32_t>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, bool value)
	{
		// Bools are 4-byte ints
		Set<int>(name, (int)value);
	}

	void VulkanMaterial::Set(const std::string& name, const glm::ivec2& value)
	{
		Set<glm::ivec2>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, const glm::ivec3& value)
	{
		Set<glm::ivec3>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, const glm::ivec4& value)
	{
		Set<glm::ivec4>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, const glm::vec2& value)
	{
		Set<glm::vec2>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, const glm::vec3& value)
	{
		Set<glm::vec3>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, const glm::vec4& value)
	{
		Set<glm::vec4>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, const glm::mat3& value)
	{
		Set<glm::mat3>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, const glm::mat4& value)
	{
		Set<glm::mat4>(name, value);
	}

	void VulkanMaterial::Set(const std::string& name, const Ref<Texture2D>& texture)
	{
		SetVulkanDescriptor(name, texture);
	}

	void VulkanMaterial::Set(const std::string& name, const Ref<Texture2D>& texture, uint32_t arrayIndex)
	{
		SetVulkanDescriptor(name, texture, arrayIndex);
	}

	void VulkanMaterial::Set(const std::string& name, const Ref<TextureCube>& texture)
	{
		SetVulkanDescriptor(name, texture);
	}

	void VulkanMaterial::Set(const std::string& name, const Ref<Image2D>& image)
	{
		SetVulkanDescriptor(name, image);
	}

	float VulkanMaterial::GetFloat(const std::string& name)
	{
		return Get<float>(name);
	}

	int32_t VulkanMaterial::GetInt(const std::string& name)
	{
		return Get<int32_t>(name);
	}

	uint32_t VulkanMaterial::GetUInt(const std::string& name)
	{
		return Get<uint32_t>(name);
	}

	bool VulkanMaterial::GetBool(const std::string& name)
	{
		return Get<bool>(name);
	}

	glm::vec2 VulkanMaterial::GetVector2(const std::string& name)
	{
		return Get<glm::vec2>(name);
	}

	glm::vec3 VulkanMaterial::GetVector3(const std::string& name)
	{
		return Get<glm::vec3>(name);
	}

	glm::vec4 VulkanMaterial::GetVector4(const std::string& name)
	{
		return Get<glm::vec4>(name);
	}

	glm::mat3 VulkanMaterial::GetMatrix3(const std::string& name)
	{
		return Get<glm::mat3>(name);
	}

	glm::mat4 VulkanMaterial::GetMatrix4(const std::string& name)
	{
		return Get<glm::mat4>(name);
	}

	Ref<Texture2D> VulkanMaterial::GetTexture2D(const std::string& name)
	{
		return GetResource<Texture2D>(name);
	}

	Ref<TextureCube> VulkanMaterial::TryGetTextureCube(const std::string& name)
	{
		return TryGetResource<TextureCube>(name);
	}

	Ref<Texture2D> VulkanMaterial::TryGetTexture2D(const std::string& name)
	{
		return TryGetResource<Texture2D>(name);
	}

	Ref<TextureCube> VulkanMaterial::GetTextureCube(const std::string& name)
	{
		return GetResource<TextureCube>(name);
	}

	void VulkanMaterial::UpdateForRendering()
	{
		// Ref<VulkanMaterial> instance = this;
		// HazelRenderer::Submit([instance]() mutable {});
		{
			auto vulkanDevice = VulkanContext::GetCurrentDevice()->GetVulkanDevice();

			if (m_WriteDescriptors.size())
			{
				MORAVA_CORE_WARN("Updating {0} descriptor sets", m_WriteDescriptors.size());
				vkUpdateDescriptorSets(vulkanDevice, (uint32_t)m_WriteDescriptors.size(), m_WriteDescriptors.data(), 0, nullptr);
				m_WriteDescriptors.clear();
			}
		}
	}

	void VulkanMaterial::InvalidateDescriptorSets()
	{
		const uint32_t framesInFlight = RenderServices::GetConfig().FramesInFlight;
		for (uint32_t i = 0; i < framesInFlight; i++)
			m_DirtyDescriptorSets[i] = true;
	}

}
