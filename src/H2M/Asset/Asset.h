/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "H2M/Core/UUIDLegacy.h"
#include "H2M/Core/Ref.h"
#include "AssetTypes.h"

#include <entt.hpp>


namespace H2M {

	using AssetHandle = UUIDLegacy;

	class Asset : public RefCounted
	{
	public:
		AssetHandle Handle = AssetHandle{};
		uint16_t Flags = (uint16_t)AssetFlag::None;

		virtual ~Asset() {}

		static AssetTypeLegacy GetStaticType() { return AssetTypeLegacy::None; }
		virtual AssetTypeLegacy GetAssetType() const { return AssetTypeLegacy::None; }

		bool IsValid() const { return ((Flags & (uint16_t)AssetFlag::Missing) | (Flags & (uint16_t)AssetFlag::Invalid)) == 0; }

		virtual bool operator==(const Asset& other) const
		{
			return Handle == other.Handle;
		}

		virtual bool operator!=(const Asset& other) const
		{
			return !(*this == other);
		}

		bool IsFlagSet(AssetFlag flag) const { return (uint16_t)flag & Flags; }
		void SetFlag(AssetFlag flag, bool value = true)
		{
			if (value)
				Flags |= (uint16_t)flag;
			else
				Flags &= ~(uint16_t)flag;
		}
	};


}
