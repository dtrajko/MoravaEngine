#include "EnvMapSharedData.h"


std::map<std::string, unsigned int> EnvMapSharedData::s_SamplerSlots;

AppScene* EnvMapSharedData::s_Scene; // reference to SceneHazelEnvMap (the original engine scene object)

Ref<CubeSkybox> EnvMapSharedData::s_SkyboxCube;
Ref<Quad> EnvMapSharedData::s_Quad;

bool EnvMapSharedData::s_DisplayOutline;
bool EnvMapSharedData::s_DisplayWireframe;
float EnvMapSharedData::s_SkyboxExposureFactor;
float EnvMapSharedData::s_EnvMapAutoExposure = 1.0f;
bool EnvMapSharedData::s_AutoExposureEnabled = true;
bool EnvMapSharedData::s_RadiancePrefilter;
float EnvMapSharedData::s_EnvMapRotation;
glm::mat4 EnvMapSharedData::s_DirLightTransform;
bool EnvMapSharedData::s_DisplayHazelGrid;
bool EnvMapSharedData::s_DisplayRay;
glm::vec3 EnvMapSharedData::s_NewRay;
Ref<ShadowMapLegacy> EnvMapSharedData::s_ShadowMapDirLight;

Ref<MoravaShader> EnvMapSharedData::s_ShaderHazelPBR;
Ref<MoravaShader> EnvMapSharedData::s_ShaderOutline;

// EntityLegacy EnvMapSharedData::s_PointLightEntity;
// EntityLegacy EnvMapSharedData::s_SpotLightEntity;

Ref<OmniShadowMap> EnvMapSharedData::s_OmniShadowMapPointLight;
Ref<OmniShadowMap> EnvMapSharedData::s_OmniShadowMapSpotLight;
