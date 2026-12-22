/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "SceneLegacy.h"


namespace H2M
{

	class SceneSerializerH2M
	{
	public:
		SceneSerializerH2M(const RefH2M<SceneLegacy>& scene);

		void Serialize(const std::string& filepath);
		void SerializeRuntime(const std::string& filepath);

		bool Deserialize(const std::string& filepath);
		bool DeserializeRuntime(const std::string& filepath);

	private:
		RefH2M<SceneLegacy> m_Scene;

	};

}
