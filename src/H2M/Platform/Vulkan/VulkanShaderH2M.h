/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Renderer/ShaderH2M.h"
#include "H2M/Renderer/TextureH2M.h"

#include "VulkanH2M.h"
#include "RHI/RHIBinding.h"
#include "RHI/RHIResources.h"


namespace H2M
{

	class VulkanShaderH2M : public ShaderH2M
	{
	public:
		// An RHI constant buffer the CPU writes (docs/rendering/RHI_Plan.html, R2.2), mapped as long as it lives, with its
		// Vulkan buffer for the descriptor sets the passes still write
		struct UniformBufferH2M
		{
			RHI::BufferHandle Handle;
			VkBuffer Buffer = VK_NULL_HANDLE;
			void* Mapped = nullptr;
			VkDescriptorBufferInfo Descriptor = {};
			uint32_t Size = 0;
			uint32_t BindingPoint = 0;
			uint32_t DescriptorSet = 0;
			std::string Name;
			VkShaderStageFlagBits ShaderStage = VK_SHADER_STAGE_FLAG_BITS_MAX_ENUM;
		};

		struct StorageBufferH2M
		{
			// VmaAllocation MemoryAlloc = nullptr;
			VkDescriptorBufferInfo Descriptor;
			uint32_t Size = 0;
			uint32_t BindingPoint = 0;
			std::string Name;
			VkShaderStageFlagBits ShaderStage = VK_SHADER_STAGE_FLAG_BITS_MAX_ENUM;
		};

		struct ImageSamplerH2M
		{
			uint32_t BindingPoint = 0;
			uint32_t DescriptorSet = 0;
			uint32_t ArraySize = 1; // number of descriptors in the binding, e.g. 32 for "sampler2D u_Textures[32]"
			// An array without a size ("sampler2D u_Textures[]"): BindlessArraySize descriptors, of which only the ones a
			// shader really reads must be written, and which may be written while the set is in use (see BindlessArraySize)
			bool Bindless = false;
			std::string Name;
			VkShaderStageFlagBits ShaderStage = VK_SHADER_STAGE_FLAG_BITS_MAX_ENUM;
			// "sampler2D u_X": COMBINED_IMAGE_SAMPLER; "texture2D u_X" (a texture without a sampler): SAMPLED_IMAGE; "sampler s_X"
			// (a sampler without a texture, in Samplers): SAMPLER, then ImmutableSampler is the shared sampler of that name
			VkDescriptorType DescriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			VkSampler ImmutableSampler = VK_NULL_HANDLE;
		};

		// "accelerationStructureEXT u_TLAS": what rays are traced against (the structure is the caller's, as a storage buffer)
		struct AccelerationStructureH2M
		{
			uint32_t BindingPoint = 0;
			std::string Name;
			VkShaderStageFlagBits ShaderStage = VK_SHADER_STAGE_FLAG_BITS_MAX_ENUM;
		};

		// The descriptors of an array declared without a size: an array of all textures, indexed by a number from a
		// buffer (ray tracing: a hit can be on any material). Its binding is partially bound and update-after-bind, so its
		// set comes from a pool of its own kind (CreateDescriptorSets takes care of it) and new textures can be written
		// into free elements at any time. Needs the descriptor indexing features (VulkanDeviceH2M enables them with ray
		// tracing).
		static constexpr uint32_t BindlessArraySize = 2048;

		struct PushConstantRangeH2M
		{
			VkShaderStageFlagBits ShaderStage = VK_SHADER_STAGE_FLAG_BITS_MAX_ENUM;
			uint32_t Offset = 0;
			uint32_t Size = 0;
		};

	private:
		struct ShaderDescriptorSetH2M;

	public:
		VulkanShaderH2M(const std::string& path, bool forceCompile);
		virtual ~VulkanShaderH2M();

		virtual void Bind() override;
		virtual void Reload(bool forceCompile = false) override;

		virtual size_t GetHash() const override;

		virtual const std::string& GetName() const override { return m_Name; }
		virtual const std::unordered_map<std::string, ShaderBufferH2M>& GetShaderBuffers() const override { return m_Buffers; }
		virtual const std::unordered_map<std::string, ShaderResourceDeclarationH2M>& GetResources() const override;
		virtual void AddShaderReloadedCallback(const ShaderReloadedCallback& callback) override;

		// Vulkan-specific
		const std::vector<VkPipelineShaderStageCreateInfo>& GetPipelineShaderStageCreateInfos() const { return m_PipelineShaderStageCreateInfos; }

		void* MapUniformBuffer(uint32_t bindingPoint, uint32_t set = 0);
		void UnmapUniformBuffer(uint32_t bindingPoint, uint32_t set = 0);

		//	UniformBuffer& GetUniformBuffer(uint32_t binding = 0, uint32_t set = 0)
		//	{
		//		HZ_CORE_ASSERT(m_ShaderDescriptorSets.at(set).UniformBuffers.size() > binding);
		//		return *m_ShaderDescriptorSets.at(set).UniformBuffers[binding];
		//	}

		VkDescriptorSet GetDescriptorSet() { return m_DescriptorSet; }
		VkDescriptorSetLayout GetDescriptorSetLayout(uint32_t set) { return m_DescriptorSetLayouts.at(set); }
		// VkDescriptorSetLayout GetDescriptorSetLayout() { return m_DescriptorSetLayout; } // TODO: obsolete, it should be removed
		std::vector<VkDescriptorSetLayout> GetAllDescriptorSetLayouts();

		UniformBufferH2M& GetUniformBuffer(uint32_t binding = 0, uint32_t set = 0);
		uint32_t GetUniformBufferCount(uint32_t set = 0)
		{
			if (m_ShaderDescriptorSets.find(set) == m_ShaderDescriptorSets.end())
			{
				return 0;
			}
			return (uint32_t)m_ShaderDescriptorSets.at(set).UniformBuffers.size();
		}

		const std::unordered_map<uint32_t, ShaderDescriptorSetH2M>& GetShaderDescriptorSets() const { return m_ShaderDescriptorSets; }
		bool HasDescriptorSet(uint32_t set) const { return m_TypeCounts.find(set) != m_TypeCounts.end(); }

		const std::vector<PushConstantRangeH2M>& GetPushConstantRanges() const { return m_PushConstantRanges; }

		// Descriptor set layout of the mesh shaders (HazelPBR_Static.glsl, HazelPBR_Anim.glsl), ordered by how often they change:
		// - set 0, per frame: camera, scene data (lights, camera position), environment maps, BRDF LUT; bound once for all meshes
		// - set 1, per material: the material's texture maps
		// - set 2, per object: data of one mesh instance (bone matrices of a skinned mesh)
		// The transform (vertex stage) and the material values (fragment stage) are push constants.
		static constexpr uint32_t FrameDescriptorSet = 0;
		static constexpr uint32_t MaterialDescriptorSet = 1;
		static constexpr uint32_t ObjectDescriptorSet = 2;

		// The set a material allocates and writes its textures into: set 1 for shaders with the layout above, set 0 for
		// single-set shaders (skybox, composite, ...)
		uint32_t GetMaterialDescriptorSetIndex() const;

		// Declared layouts (docs/rendering/RHI_Plan.html, R3.1): the renderer's RHI binding layouts of the sets shared by
		// many shaders (the frame, a material, an object). A shader whose reflected set has exactly the bindings of a layout
		// declared for that set number (the same slots, descriptor types and counts) uses the declared layout in its pipeline
		// layout, so the renderer's RHI binding sets bind to its pipelines; reflection stays as the check. Declared before the
		// shaders are loaded (the renderer's constructor); a set that differs keeps its own reflected layout
		static void DeclareSetLayout(uint32_t set, RHI::BindingLayout* layout);
		static void ClearDeclaredLayouts(); // at shutdown
		// The declared layout this shader's set uses (null: the set's own, reflected layout)
		RHI::BindingLayout* GetDeclaredLayout(uint32_t set) const override;

		struct ShaderMaterialDescriptorSet
		{
			VkDescriptorPool Pool = nullptr;
			std::vector<VkDescriptorSet> DescriptorSets;
			// VkDescriptorSet DescriptorSet; // redundant or obsolete?
		};

		ShaderMaterialDescriptorSet CreateDescriptorSets(uint32_t set = 0);
		ShaderMaterialDescriptorSet CreateDescriptorSets(uint32_t set, uint32_t numberOfSets);
		const VkWriteDescriptorSet* GetDescriptorSet(const std::string& name, uint32_t set = 0) const;

		static void ClearUniformBuffers();
		// A uniform buffer of this size (the shaders' own; the texture views' and the water reflection's cameras). Written
		// through Mapped by its owner, or by MapUniformBuffer for a shader's (kept for Present with frames in flight).
		// Freed with its handle, after the frames in flight
		static void CreateUniformBuffer(UniformBufferH2M& buffer, uint32_t size, const std::string& debugName);

		// A stage's SPIR-V, as it was loaded (null: the shader has no such stage): for an RHI shader made of it
		// (RHI::Device::CreateShader; docs/rendering/RHI_Plan.html, R2)
		const std::vector<uint32_t>* GetSPIRV(RHI::ShaderType stage) const override
		{
			return GetSPIRV(stage == RHI::ShaderType::Vertex ? VK_SHADER_STAGE_VERTEX_BIT : stage == RHI::ShaderType::Fragment ? VK_SHADER_STAGE_FRAGMENT_BIT :
				VK_SHADER_STAGE_COMPUTE_BIT);
		}
		const std::vector<uint32_t>* GetSPIRV(VkShaderStageFlagBits stage) const
		{
			auto found = m_SPIRV.find(stage);
			return found != m_SPIRV.end() ? &found->second : nullptr;
		}

		// GLSL to SPIR-V: the editor gives it (Assets/ShaderCompile). A player has none: it reads what a pack or the cache holds
		using CompileFunction = bool(*)(const std::string& source, VkShaderStageFlagBits stage, const std::string& path, std::vector<uint32_t>& spirv, std::string& error);
		static void SetCompiler(CompileFunction compiler);
		// A shader file's SPIR-V per stage, as a pack holds it: from the cache or compiled. Needs no device. False: error says why
		static bool Cook(const std::string& path, std::vector<uint8_t>& bytes, std::string& error);

		// The samplers shaders share: "sampler s_LinearRepeat" (or s_LinearClamp, s_NearestClamp, s_ShadowCompare; see
		// Include/Samplers.glslh) is a binding whose sampler is fixed in the descriptor set layout (an immutable sampler),
		// so no code writes it. Textures declared without a sampler ("texture2D u_X") are read with these. Metal (MoltenVK)
		// allows 16 samplers per shader stage: a texture with its own sampler counts as one, a shared sampler once for all.
		static VkSampler GetSharedSampler(const std::string& name);
		// A sampler with these settings, made once and shared by everything that asks for the same ones (textures, images,
		// framebuffers, the renderer's passes): the device allows few (MoltenVK: 96 on CI), and samplers never change. Its
		// users don't destroy it: DestroySharedSamplers does, at shutdown. An RHI sampler (docs/rendering/RHI_Plan.html, R1.2);
		// its Vulkan sampler while the passes still record Vulkan commands
		static VkSampler GetSampler(const RHI::SamplerDesc& desc);
		static void DestroySharedSamplers();

		// Vulkan-specific
		virtual uint32_t GetRendererID() const override;
		virtual void SetUniformBuffer(const std::string& name, const void* data, uint32_t size) override;

		virtual void SetUniform(const std::string& fullname, uint32_t value) override;
		virtual void SetUniform(const std::string& fullname, float value) override;
		virtual void SetUniform(const std::string& fullname, int value) override;
		virtual void SetUniform(const std::string& fullname, const glm::vec2& value) override;
		virtual void SetUniform(const std::string& fullname, const glm::vec3& value) override;
		virtual void SetUniform(const std::string& fullname, const glm::vec4& value) override;
		virtual void SetUniform(const std::string& fullname, const glm::mat3& value) override;
		virtual void SetUniform(const std::string& fullname, const glm::mat4& value) override;

		virtual void SetInt(const std::string& name, int value) override;
		virtual void SetUInt(const std::string& name, uint32_t value) override;
		virtual void SetFloat(const std::string& name, float value) override;
		virtual void SetFloat2(const std::string& name, const glm::vec2& value) override;
		virtual void SetFloat3(const std::string& name, const glm::vec3& value) override;
		virtual void SetFloat4(const std::string& name, const glm::vec4& value) override;
		virtual void SetMat4(const std::string& name, const glm::mat4& value) override;
		virtual void SetMat4FromRenderThread(const std::string& name, const glm::mat4& value, bool bind = true) override;
		virtual void SetIntArray(const std::string& name, int* values, uint32_t size) override;
		
	private:
		static std::unordered_map<VkShaderStageFlagBits, std::string> PreProcess(const std::string& source);
		static bool CompileOrGetVulkanBinary(const std::string& assetPath, const std::unordered_map<VkShaderStageFlagBits, std::string>& sources,
			std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>>& outputBinary, bool forceCompile, std::string& error);

		void LoadAndCreateShaders(const std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>>& shaderData);
		void ReflectAllShaderStages(const std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>>& shaderData);
		void Reflect(VkShaderStageFlagBits shaderStage, const std::vector<uint32_t>& shaderData); // same as Reflect()
		// void LoadAndCreateShader(VkShaderStageFlagBits shaderStage, VkPipelineShaderStageCreateInfo& pipelineShaderStageCreateInfo, const std::vector<uint32_t>& shaderData);
		void CreateDescriptors(); // same as CreateDescriptorsVulkanWeek();

		void AllocateUniformBuffer(UniformBufferH2M& dst);

	private:
		std::vector<VkPipelineShaderStageCreateInfo> m_PipelineShaderStageCreateInfos;
		// std::unordered_map<VkShaderStageFlagBits, VkPipelineShaderStageCreateInfo> m_ShaderStages;
		std::unordered_map<VkShaderStageFlagBits, std::string> m_ShaderSource;
		std::unordered_map<VkShaderStageFlagBits, std::vector<uint32_t>> m_SPIRV;
		std::string m_AssetPath;
		std::string m_Name;

		struct ShaderDescriptorSetH2M // added in Hazel Live 19.02.2021
		{
			std::unordered_map<uint32_t, UniformBufferH2M> UniformBuffers;
			std::unordered_map<uint32_t, StorageBufferH2M> StorageBuffers;
			std::unordered_map<uint32_t, ImageSamplerH2M> ImageSamplers; // textures: with their sampler, or without (DescriptorType)
			std::unordered_map<uint32_t, ImageSamplerH2M> Samplers;      // shared samplers (immutable, never written)
			std::unordered_map<uint32_t, ImageSamplerH2M> StorageImages;
			std::unordered_map<uint32_t, AccelerationStructureH2M> AccelerationStructures;

			std::unordered_map<std::string, VkWriteDescriptorSet> WriteDescriptorSets;
			bool UpdateAfterBind = false; // has a bindless array: its pool and layout are created for update-after-bind

			operator bool() const { return !(StorageBuffers.empty() && UniformBuffers.empty() && ImageSamplers.empty() && Samplers.empty() && StorageImages.empty() && AccelerationStructures.empty()); }
		};

		std::unordered_map<uint32_t, ShaderDescriptorSetH2M> m_ShaderDescriptorSets; // added in Hazel Live 19.02.2021

		std::vector<PushConstantRangeH2M> m_PushConstantRanges;

		std::unordered_map<uint32_t, VkDescriptorSetLayout> m_DescriptorSetLayouts; // added in Hazel Live 19.02.2021
		std::unordered_map<uint32_t, RHI::BindingLayoutHandle> m_DeclaredLayouts;     // the sets using a declared layout (kept alive)
		VkDescriptorSetLayout m_DescriptorSetLayout;
		VkDescriptorSet m_DescriptorSet;
		VkDescriptorPool m_DescriptorPool;

		std::unordered_map<std::string, ShaderBufferH2M> m_Buffers;

		std::unordered_map<uint32_t, std::vector<VkDescriptorPoolSize>> m_TypeCounts;

	};

}
