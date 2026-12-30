#pragma once

#include "RHI/GpuMemory.h"
#include "RHI/Vulkan/VulkanBackend.h"

#include <atomic>


/**
 * The backend's small resource classes: buffers, samplers, shaders, vertex input layouts, timer queries, binding layouts
 * and sets. A class that grows large moves to its own header, as the texture did (VulkanTexture.h).
 */
namespace RHI::Vulkan
{
	class VulkanBuffer final : public Buffer, public Destroyable
	{
	public:
		VulkanBuffer(const BufferDesc& desc) : m_Desc(desc) {}

		const BufferDesc& GetDesc() const override { return m_Desc; }
		NativeObject GetNativeObject(ObjectType type) override;
		uint64_t GetGpuVirtualAddress() const override { return m_Address; }

		void* GetMapped() const { return m_AllocationInfo.pMappedData; }

		// Its memory: the key of the writes kept for Present (VulkanFrameSync)
		VkDeviceMemory GetMemory() const { return m_AllocationInfo.deviceMemory; }
		VkBuffer GetHandle() const { return m_Buffer; }

		// The state it is in between command lists after SetPermanentBufferState (Unknown: none)
		ResourceStates GetPermanentState() const { return m_PermanentState.load(); }
		void SetPermanentState(ResourceStates state) { m_PermanentState = state; }

		bool Create(VkDevice device, bool deviceAddress);
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		BufferDesc m_Desc;
		VkBuffer m_Buffer = VK_NULL_HANDLE;
		VmaAllocation m_Allocation = nullptr;
		VmaAllocationInfo m_AllocationInfo = {};
		VkDeviceAddress m_Address = 0;
		GpuMemoryEntry m_Memory;
		std::atomic<ResourceStates> m_PermanentState{ ResourceStates::Unknown };
	};

	class VulkanSampler final : public Sampler, public Destroyable
	{
	public:
		VulkanSampler(const SamplerDesc& desc) : m_Desc(desc) {}

		const SamplerDesc& GetDesc() const override { return m_Desc; }
		NativeObject GetNativeObject(ObjectType type) override;

		bool Create(VkDevice device);
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		SamplerDesc m_Desc;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkSampler m_Sampler = VK_NULL_HANDLE;
	};

	// A shader module (SPIR-V)
	class VulkanShader final : public Shader, public Destroyable
	{
	public:
		VulkanShader(const ShaderDesc& desc) : m_Desc(desc) {}

		const ShaderDesc& GetDesc() const override { return m_Desc; }

		bool Create(VkDevice device, const void* binary, size_t binarySize);
		VkShaderModule GetModule() const { return m_Module; }
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		ShaderDesc m_Desc;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkShaderModule m_Module = VK_NULL_HANDLE;
	};

	// The attributes, as Vulkan's pipelines take them: an attribute's elements at consecutive locations from 0 in the
	// order given (or from its Location), its buffer slot a binding
	class VulkanVertexInputLayout final : public VertexInputLayout
	{
	public:
		VulkanVertexInputLayout(const VertexAttributeDesc* attributes, uint32_t attributeCount);

		uint32_t GetNumAttributes() const override { return (uint32_t)m_Attributes.size(); }
		const VertexAttributeDesc* GetAttributeDesc(uint32_t index) const override { return index < m_Attributes.size() ? &m_Attributes[index] : nullptr; }

		const std::vector<VkVertexInputBindingDescription>& GetBindings() const { return m_Bindings; }
		const std::vector<VkVertexInputAttributeDescription>& GetVkAttributes() const { return m_VkAttributes; }

	private:
		std::vector<VertexAttributeDesc> m_Attributes;
		std::vector<VkVertexInputBindingDescription> m_Bindings;
		std::vector<VkVertexInputAttributeDescription> m_VkAttributes;
	};

	// Whether the GPU has finished a submission (Device::SetEventQuery: the last one so far)
	class VulkanEventQuery final : public EventQuery
	{
	public:
		uint64_t Submission = 0;
	};

	// Two timestamps (a query pool of its own); reset by the CPU (Vulkan 1.2's hostQueryReset)
	class VulkanTimerQuery final : public TimerQuery, public Destroyable
	{
	public:
		bool Create(VkDevice device);
		VkQueryPool GetPool() const { return m_Pool; }

		// Begun and ended in a command list, then polled until its time is there
		bool Started = false;
		bool Ended = false;
		bool Resolved = false;
		float Seconds = 0.0f;

		void Reset();
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		VkDevice m_Device = VK_NULL_HANDLE;
		VkQueryPool m_Pool = VK_NULL_HANDLE;
	};

	// A pipeline statistics query (a query pool of its own, the profiler's six counts); reset by the CPU
	class VulkanPipelineStatisticsQuery final : public PipelineStatisticsQuery, public Destroyable
	{
	public:
		bool Create(VkDevice device);
		VkQueryPool GetPool() const { return m_Pool; }

		bool Started = false;
		bool Ended = false;
		bool Resolved = false;
		PipelineStatistics Statistics;

		void Reset();
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		VkDevice m_Device = VK_NULL_HANDLE;
		VkQueryPool m_Pool = VK_NULL_HANDLE;
	};

	// A descriptor set layout, and the draw constants' push constant range (a DrawConstants item); or a bindless table's: one
	// array of textures
	class VulkanBindingLayout final : public BindingLayout, public Destroyable
	{
	public:
		VulkanBindingLayout(const BindingLayoutDesc& desc) : m_Desc(desc) {}
		VulkanBindingLayout(const BindlessLayoutDesc& desc) : m_BindlessDesc(desc), m_Bindless(true) {}

		const BindingLayoutDesc* GetDesc() const override { return m_Bindless ? nullptr : &m_Desc; }
		const BindlessLayoutDesc* GetBindlessDesc() const { return m_Bindless ? &m_BindlessDesc : nullptr; }
		uint32_t GetRegisterSpace() const { return m_Bindless ? m_BindlessDesc.RegisterSpace : m_Desc.RegisterSpace; }
		NativeObject GetNativeObject(ObjectType type) override;

		bool Create(VkDevice device, bool rayTracing);
		VkDescriptorSetLayout GetSetLayout() const { return m_SetLayout; }
		uint32_t GetDrawConstantsSize() const { return m_DrawConstantsSize; }
		VkShaderStageFlags GetStages() const { return m_Stages; }
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		bool CreateBindless();

		BindingLayoutDesc m_Desc;
		BindlessLayoutDesc m_BindlessDesc;
		bool m_Bindless = false;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
		VkShaderStageFlags m_Stages = 0;
		uint32_t m_DrawConstantsSize = 0;
	};

	// A descriptor set of its own pool, written once; it keeps its resources
	class VulkanBindingSet final : public BindingSet, public Destroyable
	{
	public:
		VulkanBindingSet(const BindingSetDesc& desc, BindingLayout* layout) : m_Desc(desc), m_Layout(layout) {}

		const BindingSetDesc* GetDesc() const override { return &m_Desc; }
		BindingLayout* GetLayout() const override { return m_Layout.Get(); }
		NativeObject GetNativeObject(ObjectType type) override;

		bool Create(VkDevice device);
		VkDescriptorSet GetSet() const { return m_Set; }
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		BindingSetDesc m_Desc;
		BindingLayoutHandle m_Layout;
		std::vector<ResourceHandle> m_Resources;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkDescriptorPool m_Pool = VK_NULL_HANDLE;
		VkDescriptorSet m_Set = VK_NULL_HANDLE;
	};

	// A descriptor set of one array of textures (descriptor indexing: partially bound, elements written while others are read)
	class VulkanBindlessTable final : public BindlessTable, public Destroyable
	{
	public:
		VulkanBindlessTable(BindingLayout* layout) : m_Layout(layout) {}

		const BindingSetDesc* GetDesc() const override { return nullptr; }
		BindingLayout* GetLayout() const override { return m_Layout.Get(); }
		uint32_t GetCapacity() const override;
		NativeObject GetNativeObject(ObjectType type) override;

		bool Create(VkDevice device);
		bool Write(const BindingSetItem& item);
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		BindingLayoutHandle m_Layout;
		VkDevice m_Device = VK_NULL_HANDLE;
		VkDescriptorPool m_Pool = VK_NULL_HANDLE;
		VkDescriptorSet m_Set = VK_NULL_HANDLE;
	};
}
