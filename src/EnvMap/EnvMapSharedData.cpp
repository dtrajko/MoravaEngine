#include "EnvMapSharedData.h"


std::map<std::string, unsigned int> EnvMapSharedData::s_SamplerSlots;

AppScene* EnvMapSharedData::s_Scene; // reference to SceneHazelEnvMap (the original engine scene object)

H2M::Ref<CubeSkybox> EnvMapSharedData::s_SkyboxCube;
H2M::Ref<Quad> EnvMapSharedData::s_Quad;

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
H2M::Ref<ShadowMapLegacy> EnvMapSharedData::s_ShadowMapDirLight;

H2M::Ref<MoravaShader> EnvMapSharedData::s_ShaderHazelPBR;
H2M::Ref<MoravaShader> EnvMapSharedData::s_ShaderOutline;

// H2M::EntityLegacy EnvMapSharedData::s_PointLightEntity;
// H2M::EntityLegacy EnvMapSharedData::s_SpotLightEntity;

H2M::Ref<OmniShadowMap> EnvMapSharedData::s_OmniShadowMapPointLight;
H2M::Ref<OmniShadowMap> EnvMapSharedData::s_OmniShadowMapSpotLight;
