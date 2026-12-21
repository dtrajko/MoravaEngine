#pragma once

#include "RHI/Vulkan/VulkanBackend.h"

#include <mutex>
#include <vector>


/**
 * Acceleration structures (Feature::RayTracingAccelStruct): the structures, their compaction, and in VulkanAccelStruct.cpp
 * the command list's builds. Ray tracing is ray queries in the shaders; there are no ray tracing pipelines.
 */
namespace RHI::Vulkan
{
	// The functions belong to device extensions: the Vulkan library has no entry points for them, they are asked from the
	// device. False: one is missing
	bool LoadAccelStructFunctions(VkDevice device);

	// The Vulkan structure and its memory: apart from the AccelStruct, which gets a smaller one when it is compacted while the
	// GPU may still trace against the first
	class VulkanAccelStructMemory final : public Resource, public Destroyable
	{
	public:
		bool Create(VkDevice device, uint64_t byteSize, bool topLevel, const std::string& name);
		VkAccelerationStructureKHR GetHandle() const { return m_Handle; }
		VkDeviceAddress GetAddress() const { return m_Address; } // what a top level instance refers to
		uint64_t GetByteSize() const { return m_ByteSize; }
		void DestroyNative() override;

	protected:
		void OnLastRelease() override { ReleaseToDevice(this, this); }

	private:
		VkDevice m_Device = VK_NULL_HANDLE;
		BufferHandle m_Storage;
		VkAccelerationStructureKHR m_Handle = VK_NULL_HANDLE;
		VkDeviceAddress m_Address = 0;
		uint64_t m_ByteSize = 0;
	};

	class VulkanAccelStruct final : public rt::AccelStruct
	{
	public:
		VulkanAccelStruct(const rt::AccelStructDesc& desc) : m_Desc(desc) {}

		const rt::AccelStructDesc& GetDesc() const override { return m_Desc; }
		bool IsCompacted() const override { return m_Compacted; }
		uint64_t GetByteSize() const override { return m_Memory ? m_Memory->GetByteSize() : 0; }
		NativeObject GetNativeObject(ObjectType type) override;

		bool Create(VkDevice device);
		VulkanAccelStructMemory* GetMemory() const { return m_Memory.Get(); }
		void SetCompacted(const RefCountPtr<VulkanAccelStructMemory>& memory) { m_Memory = memory; m_Compacted = true; }
		uint64_t GetScratchSize(bool update) const { return update ? m_UpdateScratchSize : m_BuildScratchSize; }

		bool Built = false; // (an update needs a build before it)

	private:
		rt::AccelStructDesc m_Desc;
		RefCountPtr<VulkanAccelStructMemory> m_Memory;
		uint64_t m_BuildScratchSize = 0;
		uint64_t m_UpdateScratchSize = 0;
		bool m_Compacted = false;
	};

	// The structures built with AllowCompaction, until the GPU has said how small each can get (a query after its build).
	// The device's: a structure is built in one command list and compacted in a later one
	class VulkanCompactions
	{
	public:
		struct Ready
		{
			RefCountPtr<VulkanAccelStruct> Structure;
			uint64_t ByteSize = 0;
		};

		void Init(VkDevice device, bool supported) { m_Device = device; m_Supported = supported; }
		bool IsSupported() const { return m_Supported; }
		// Asks for the sizes of structures just built (after the barrier that makes them readable). Returns the queries, which
		// the command list keeps
		ResourceHandle Request(VkCommandBuffer commandBuffer, const std::vector<VulkanAccelStruct*>& structures);
		std::vector<Ready> TakeReady();
		void Clear() { std::lock_guard<std::mutex> lock(m_Mutex); m_Pending.clear(); }

	private:
		class Queries final : public Resource, public Destroyable
		{
		public:
			bool Create(VkDevice device, uint32_t count);
			void DestroyNative() override;
			VkQueryPool Pool = VK_NULL_HANDLE;

		protected:
			void OnLastRelease() override { ReleaseToDevice(this, this); }

		private:
			VkDevice m_Device = VK_NULL_HANDLE;
		};
		struct Batch
		{
			RefCountPtr<Queries> Sizes;
			std::vector<RefCountPtr<VulkanAccelStruct>> Structures;
		};

		VkDevice m_Device = VK_NULL_HANDLE;
		bool m_Supported = false;
		std::mutex m_Mutex;
		std::vector<Batch> m_Pending;
	};
}
