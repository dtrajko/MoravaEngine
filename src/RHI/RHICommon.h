#pragma once

#include <atomic>
#include <cstdint>
#include <utility>


/**
 * The RHI (render hardware interface, docs/rendering/RHI_Plan.html): one thin, explicit graphics interface the renderer
 * talks to, with a backend per graphics API behind it (Vulkan; WebGPU; later DirectX 12).
 *
 * Its names are NVRHI's (NVIDIA's RHI), the hardware maker's words rather than one graphics API's; where NVRHI uses a
 * Direct3D or Vulkan term the RHI has a neutral one (plan section 3.1): Storage for read-write ("UAV"), DrawConstants for
 * the per-draw constants ("push constants"), and Fragment for the pixel stage (the one exception, by choice).
 *
 * Every RHI resource (a buffer, a texture, a pipeline...) is reference counted: the renderer holds handles
 * (BufferHandle = RefCountPtr<Buffer>), and when the last one goes the backend frees the resource once the GPU is done
 * with it (Device::RunGarbageCollection, once a frame), not at once.
 */
namespace RHI
{
	// The graphics API objects behind a resource, for the port (Resource::GetNativeObject): for the backends and the libraries beside them
	enum class ObjectType : uint32_t
	{
		Unknown,
		VK_Device,
		VK_PhysicalDevice,
		VK_Instance,
		VK_Queue,
		VK_CommandBuffer,
		VK_Buffer,
		VK_DeviceMemory,      // (a VMA block: with VK_DeviceMemoryOffset)
		VK_DeviceMemoryOffset,
		VK_DeviceAddress,
		VK_Image,
		VK_ImageView,
		VK_Sampler,
		VK_DescriptorSetLayout,
		VK_DescriptorSet,
		VK_PipelineLayout,
		VK_Pipeline,
		VK_AccelerationStructure,
	};

	// A native object: a pointer or a 64-bit handle (Vulkan's non-dispatchable handles are 64-bit integers)
	struct NativeObject
	{
		union
		{
			uint64_t Integer;
			void* Pointer;
		};

		NativeObject() : Integer(0) {}
		NativeObject(uint64_t value) : Integer(value) {}
		NativeObject(void* value) : Integer(0) { Pointer = value; }

		template<typename T> T As() const { return (T)Integer; }
		explicit operator bool() const { return Integer != 0; }
	};

	class Resource
	{
	public:
		Resource(const Resource&) = delete;
		Resource& operator=(const Resource&) = delete;

		uint32_t AddRef() const { return m_References.fetch_add(1, std::memory_order_relaxed) + 1; }
		uint32_t Release() const
		{
			const uint32_t left = m_References.fetch_sub(1, std::memory_order_acq_rel) - 1;
			if (left == 0)
			{
				const_cast<Resource*>(this)->OnLastRelease();
			}
			return left;
		}
		uint32_t GetReferenceCount() const { return m_References.load(std::memory_order_relaxed); }

		// The graphics API object behind it (null for types it has none of)
		virtual NativeObject GetNativeObject(ObjectType type) { (void)type; return NativeObject(); }

	protected:
		Resource() = default;
		virtual ~Resource() = default;
		// The last reference went: the backend queues it to be destroyed once no frame in flight uses it
		virtual void OnLastRelease() { delete this; }

	private:
		mutable std::atomic<uint32_t> m_References{ 0 };
	};

	// An intrusive reference to an RHI resource (NVRHI's RefCountPtr): the count lives in the resource, so a raw pointer
	// a backend hands around can become a reference again
	template<typename T>
	class RefCountPtr
	{
	public:
		RefCountPtr() = default;
		RefCountPtr(std::nullptr_t) {}
		RefCountPtr(T* object) : m_Object(object) { if (m_Object) m_Object->AddRef(); }
		RefCountPtr(const RefCountPtr& other) : RefCountPtr(other.m_Object) {}
		RefCountPtr(RefCountPtr&& other) noexcept : m_Object(std::exchange(other.m_Object, nullptr)) {}
		template<typename U>
		RefCountPtr(const RefCountPtr<U>& other) : RefCountPtr(static_cast<T*>(other.Get())) {}
		~RefCountPtr() { if (m_Object) m_Object->Release(); }

		RefCountPtr& operator=(RefCountPtr other) noexcept { std::swap(m_Object, other.m_Object); return *this; }

		T* Get() const { return m_Object; }
		T* operator->() const { return m_Object; }
		T& operator*() const { return *m_Object; }
		explicit operator bool() const { return m_Object != nullptr; }
		bool operator==(const RefCountPtr& other) const { return m_Object == other.m_Object; }
		bool operator!=(const RefCountPtr& other) const { return m_Object != other.m_Object; }

	private:
		T* m_Object = nullptr;
	};

	using ResourceHandle = RefCountPtr<Resource>;
}
