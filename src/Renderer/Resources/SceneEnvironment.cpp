/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "SceneEnvironment.h"

#include "Legacy/Renderer/SceneRendererLegacy.h"

namespace H2M
{

	Environment Environment::Load(const std::string& filepath)
	{
		// FilePath = filepath;
		auto [radiance, irradiance] = SceneRendererLegacy::CreateEnvironmentMap(filepath);
		// return { filepath, radiance, irradiance };
		return { filepath, radiance, irradiance };
	}
}
