/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "H2M/Core/Assertions.h"
#include "H2M/Core/Base.h"

#include "Core/Log.h"

#include <stdint.h>
#include <memory>


namespace H2M
{

	struct ByteBuffer
	{
		void* Data;
		uint32_t Size;

		ByteBuffer()
			: Data(nullptr), Size(0)
		{
		}

		ByteBuffer(void* data, uint32_t size)
			: Data(data), Size(size)
		{
		}

		static ByteBuffer Copy(const void* data, uint32_t size)
		{
			ByteBuffer buffer;
			buffer.Allocate(size);
			memcpy(buffer.Data, data, size);
			return buffer;
		}

		void Allocate(uint32_t size)
		{
			// delete[] Data;
			Data = nullptr;

			if (size == 0)
				return;

			Data = new byte[size];
			Size = size;
		}

		void Release()
		{
			delete[] static_cast<byte*>(Data); // allocated as byte[] (Allocate); deleting through void* is undefined
			Data = nullptr;
			Size = 0;
		}

		void ZeroInitialize()
		{
			if (Data)
			{
				memset(Data, 0, Size);
			}
		}

		template<typename T>
		T& Read(uint32_t offset = 0)
		{
			return *(T*)((byte*)Data + offset);
		}

		byte* ReadBytes(uint32_t size, uint32_t offset)
		{
			MORAVA_CORE_ASSERT(offset + size <= Size, "Buffer overflow!");
			byte* buffer = new byte[size];
			memcpy(buffer, (byte*)Data + offset, size);
			return buffer;
		}

		void Write(void* data, uint32_t size, uint32_t offset = 0)
		{
			MORAVA_CORE_ASSERT(offset + size <= Size, "Buffer overflow!");
			memcpy((byte*)Data + offset, data, size);
		}

		operator bool() const
		{
			return Data;
		}

		byte& operator[](int index)
		{
			return ((byte*)Data)[index];
		}

		byte operator[](int index) const
		{
			return ((byte*)Data)[index];
		}

		template<typename T>
		T* As()
		{
			return (T*)Data;
		}

		inline uint32_t GetSize() const { return Size; }
	};

}
