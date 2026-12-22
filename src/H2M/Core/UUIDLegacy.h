/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Base.h"

#include <functional>


namespace H2M {

	// "UUID" (universally unique identifier) or GUID is (usually) a 128-bit integer
	// used to "uniquely" identify information. In Hazel, even though we use the term
	// GUID and UUID, at the moment we're simply using a randomly generated 64-bit
	// integer, as the possibility of a clash is low enough for now.
	// This may change in the future.
	class UUIDLegacy
	{
	public:
		UUIDLegacy();
		UUIDLegacy(uint64_t uuid);
		UUIDLegacy(const UUIDLegacy& other);

		operator uint64_t () { return m_UUID; }
		operator const uint64_t () const { return m_UUID; }
	private:
		uint64_t m_UUID;
	};

	class UUID32Legacy
	{
	public:
		UUID32Legacy();
		UUID32Legacy(uint32_t uuid);
		UUID32Legacy(const UUID32Legacy& other);

		operator uint32_t () { return m_UUID; }
		operator const uint32_t() const { return m_UUID; }
	private:
		uint32_t m_UUID;
	};
		
}

namespace std {

	template <>
	struct hash<H2M::UUIDLegacy>
	{
		std::size_t operator()(const H2M::UUIDLegacy& uuid) const
		{
			return hash<uint64_t>()((uint64_t)uuid);
		}
	};

	template <>
	struct hash<H2M::UUID32Legacy>
	{
		std::size_t operator()(const H2M::UUID32Legacy& uuid) const
		{
			return hash<uint32_t>()((uint32_t)uuid);
		}
	};
}
