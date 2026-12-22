#pragma once

#include "Core/CommonValues.h"
#include "Light/DirectionalLightLegacy.h"
#include "Light/PointLightLegacy.h"
#include "Light/SpotLightLegacy.h"
#include "Scene/AppScene.h"


struct SceneSettings;

class LightManager
{

public:
	static void Init(SceneSettings sceneSettings);

public:
	static DirectionalLightLegacy directionalLight;
	static PointLightLegacy pointLights[MAX_POINT_LIGHTS];
	static SpotLightLegacy spotLights[MAX_SPOT_LIGHTS];

	static unsigned int pointLightCount;
	static unsigned int spotLightCount;

};
