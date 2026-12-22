/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "H2M/Core/UUIDLegacy.h"
#include "H2M/Core/Ref.h"
#include "AssetTypesH2M.h"

#include <entt.hpp>


namespace H2M {

	using AssetHandleH2M = UUIDLegacy;

	class AssetH2M : public RefCounted
	{
	public:
		AssetHandleH2M Handle = AssetHandleH2M{};
		uint16_t Flags = (uint16_t)AssetFlagH2M::None;

		virtual ~AssetH2M() {}

		static AssetTypeH2M GetStaticType() { return AssetTypeH2M::None; }
		virtual AssetTypeH2M GetAssetType() const { return AssetTypeH2M::None; }

		bool IsValid() const { return ((Flags & (uint16_t)AssetFlagH2M::Missing) | (Flags & (uint16_t)AssetFlagH2M::Invalid)) == 0; }

		virtual bool operator==(const AssetH2M& other) const
		{
			return Handle == other.Handle;
		}

		virtual bool operator!=(const AssetH2M& other) const
		{
			return !(*this == other);
		}

		bool IsFlagSet(AssetFlagH2M flag) const { return (uint16_t)flag & Flags; }
		void SetFlag(AssetFlagH2M flag, bool value = true)
		{
			if (value)
				Flags |= (uint16_t)flag;
			else
				Flags &= ~(uint16_t)flag;
		}
	};


}
