/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "H2M/Core/Base.h"
#include "H2M/Core/Ref.h"


namespace H2M
{

	class UniformBufferH2M : public RefCounted
	{
	public:
		virtual ~UniformBufferH2M() {}

		virtual void SetData(const void* data, uint32_t size, uint32_t offset = 0) = 0;
		virtual void RT_SetData(const void* data, uint32_t size, uint32_t offset = 0) = 0;
		virtual uint32_t GetBinding() const = 0;

		static Ref<UniformBufferH2M> Create(uint32_t size, uint32_t binding);

	};

}
