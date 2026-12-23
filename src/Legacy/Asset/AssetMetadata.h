/**
 * @package H2M
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Assets/Asset.h"

#include <filesystem>


namespace H2M
{

	struct AssetMetadata
	{
		AssetHandle Handle = 0;
		AssetTypeLegacy Type;

		std::filesystem::path FilePath;
		bool IsDataLoaded = false;

		bool IsValid() const { return Handle != 0; }
	};
}
