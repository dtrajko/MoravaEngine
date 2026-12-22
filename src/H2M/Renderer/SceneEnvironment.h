/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Texture.h"

namespace H2M {

	struct Environment : public AssetH2M
	{
		std::string FilePath;
		Ref<TextureCube> RadianceMap;
		Ref<TextureCube> IrradianceMap;

		Environment() = default;
		Environment(const Ref<TextureCube>& radianceMap, const Ref<TextureCube>& irradianceMap)
			: RadianceMap(radianceMap), IrradianceMap(irradianceMap) {}
		Environment(std::string filePath, const Ref<TextureCube>& radianceMap, const Ref<TextureCube>& irradianceMap)
			: FilePath(filePath), RadianceMap(radianceMap), IrradianceMap(irradianceMap) {}

		static Environment Load(const std::string& filepath);
		static AssetTypeH2M GetStaticType() { return AssetTypeH2M::EnvMap; }
		virtual AssetTypeH2M GetAssetType() const override { return GetStaticType(); }

	};

}
