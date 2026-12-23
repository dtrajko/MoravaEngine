/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "UUIDLegacy.h"

#include <random>


namespace H2M
{

	static std::random_device s_RandomDevice;
	static std::mt19937_64 eng(s_RandomDevice());
	static std::uniform_int_distribution<uint64_t> s_UniformDistribution;

	static std::mt19937 eng32(s_RandomDevice());
	static std::uniform_int_distribution<uint32_t> s_UniformDistribution32;

	UUIDLegacy::UUIDLegacy()
		: m_UUID(s_UniformDistribution(eng))
	{
	}

	UUIDLegacy::UUIDLegacy(uint64_t uuid)
		: m_UUID(uuid)
	{
	}

	UUIDLegacy::UUIDLegacy(const UUIDLegacy& other)
		: m_UUID(other.m_UUID)
	{
	}


	UUID32Legacy::UUID32Legacy()
		: m_UUID(s_UniformDistribution32(eng32))
	{
	}

	UUID32Legacy::UUID32Legacy(uint32_t uuid)
		: m_UUID(uuid)
	{
	}

	UUID32Legacy::UUID32Legacy(const UUID32Legacy& other)
		: m_UUID(other.m_UUID)
	{
	}

}
