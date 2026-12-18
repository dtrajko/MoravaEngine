#pragma once

#include <atomic>
#include <cstdint>
#include <utility>


/**
 * The RHI (render hardware interface, docs/rendering/RHI_Plan.html): one thin, explicit graphics interface the renderer
 * talks to, with a backend per graphics API behind it (Vulkan; WebGPU; later DirectX 12). DRAFT (phase R0): reviewed
 * before any of the renderer is ported to it; nothing uses it yet.
 *
 * Every RHI object (a buffer, a texture, a pipeline...) is reference counted: the renderer holds Ref<T>s, and when the
 * last one goes the backend frees the object once the GPU is done with it (after the frames in flight that used it), not
 * at once. So the renderer never waits for the GPU to drop a texture, as WebGPU's and Vulkan's rules need.
 */
namespace RHI
{
	class Object
	{
	public:
		Object(const Object&) = delete;
		Object& operator=(const Object&) = delete;

		void AddRef() const { m_References.fetch_add(1, std::memory_order_relaxed); }
		void Release() const
		{
			if (m_References.fetch_sub(1, std::memory_order_acq_rel) == 1)
			{
				const_cast<Object*>(this)->OnLastRelease();
			}
		}
		uint32_t GetReferenceCount() const { return m_References.load(std::memory_order_relaxed); }

		// A name for the debuggers and the validation messages (RenderDoc, PIX, Dawn's errors); set where it is made
		virtual const char* GetDebugName() const = 0;

	protected:
		Object() = default;
		virtual ~Object() = default;
		// The last reference went: the backend queues it to be destroyed after the frames in flight (deletes it at once
		// when no frame uses it)
		virtual void OnLastRelease() { delete this; }

	private:
		mutable std::atomic<uint32_t> m_References{ 0 };
	};

	// An intrusive reference to an RHI object (as Jolt's and Hazel's Ref): the count lives in the object, so a raw pointer
	// a backend hands around can become a Ref again
	template<typename T>
	class Ref
	{
	public:
		Ref() = default;
		Ref(std::nullptr_t) {}
		Ref(T* object) : m_Object(object) { if (m_Object) m_Object->AddRef(); }
		Ref(const Ref& other) : Ref(other.m_Object) {}
		Ref(Ref&& other) noexcept : m_Object(std::exchange(other.m_Object, nullptr)) {}
		template<typename U>
		Ref(const Ref<U>& other) : Ref(static_cast<T*>(other.Get())) {}
		~Ref() { if (m_Object) m_Object->Release(); }

		Ref& operator=(Ref other) noexcept { std::swap(m_Object, other.m_Object); return *this; }

		T* Get() const { return m_Object; }
		T* operator->() const { return m_Object; }
		T& operator*() const { return *m_Object; }
		explicit operator bool() const { return m_Object != nullptr; }
		bool operator==(const Ref& other) const { return m_Object == other.m_Object; }
		bool operator!=(const Ref& other) const { return m_Object != other.m_Object; }

	private:
		T* m_Object = nullptr;
	};
}
