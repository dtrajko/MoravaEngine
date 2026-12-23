/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "H2M/Core/Base.h"
#include "H2M/Core/Assertions.h"

#include <string>


namespace H2M {

	enum class AssetFlag : uint16_t
	{
		None = 0,
		Missing = BIT(0),
		Invalid = BIT(1)
	};

	enum class AssetTypeLegacy : uint16_t
	{
		None = 0,
		Scene,
		Mesh,
		StaticMesh,
		MeshSource,
		Material,
		Texture,
		EnvMap,
	};

	namespace Utils {

		inline AssetTypeLegacy AssetTypeFromString(const std::string& assetType)
		{
			if (assetType == "None")       return AssetTypeLegacy::None;
			if (assetType == "Scene")      return AssetTypeLegacy::Scene;
			if (assetType == "Mesh")       return AssetTypeLegacy::Mesh;
			if (assetType == "StaticMesh") return AssetTypeLegacy::StaticMesh;
			if (assetType == "MeshAsset")  return AssetTypeLegacy::MeshSource; // Deprecated
			if (assetType == "MeshSource") return AssetTypeLegacy::MeshSource;
			if (assetType == "Material")   return AssetTypeLegacy::Material;
			if (assetType == "Texture")    return AssetTypeLegacy::Texture;
			if (assetType == "EnvMap")     return AssetTypeLegacy::EnvMap;

			MORAVA_CORE_ASSERT(false, "Unknown Asset Type");
			return AssetTypeLegacy::None;
		}

		inline const char* AssetTypeToString(AssetTypeLegacy assetType)
		{
			switch (assetType)
			{
				case AssetTypeLegacy::None:        return "None";
				case AssetTypeLegacy::Scene:       return "Scene";
				case AssetTypeLegacy::Mesh:        return "Mesh";
				case AssetTypeLegacy::Material:    return "Material";
				case AssetTypeLegacy::Texture:     return "Texture";
				case AssetTypeLegacy::EnvMap:     return "EnvMap";
				default: break;
			}
		
			MORAVA_CORE_ASSERT(false, "Unknown Asset Type");
			return "None";
		}

	}
}
