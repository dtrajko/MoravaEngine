#include "EditorSharedDataLegacy.h"


std::map<std::string, unsigned int> EditorSharedDataLegacy::s_SamplerSlots;

AppScene* EditorSharedDataLegacy::s_Scene; // reference to SceneHazelEnvMap (the original engine scene object)

Ref<CubeSkybox> EditorSharedDataLegacy::s_SkyboxCube;
Ref<Quad> EditorSharedDataLegacy::s_Quad;

bool EditorSharedDataLegacy::s_DisplayOutline;
bool EditorSharedDataLegacy::s_DisplayWireframe;
float EditorSharedDataLegacy::s_SkyboxExposureFactor;
float EditorSharedDataLegacy::s_EnvMapAutoExposure = 1.0f;
bool EditorSharedDataLegacy::s_AutoExposureEnabled = true;
bool EditorSharedDataLegacy::s_RadiancePrefilter;
float EditorSharedDataLegacy::s_EnvMapRotation;
glm::mat4 EditorSharedDataLegacy::s_DirLightTransform;
bool EditorSharedDataLegacy::s_DisplayHazelGrid;
bool EditorSharedDataLegacy::s_DisplayRay;
glm::vec3 EditorSharedDataLegacy::s_NewRay;
Ref<ShadowMapLegacy> EditorSharedDataLegacy::s_ShadowMapDirLight;

Ref<MoravaShader> EditorSharedDataLegacy::s_ShaderHazelPBR;
Ref<MoravaShader> EditorSharedDataLegacy::s_ShaderOutline;

// EntityLegacy EditorSharedDataLegacy::s_PointLightEntity;
// EntityLegacy EditorSharedDataLegacy::s_SpotLightEntity;

Ref<OmniShadowMap> EditorSharedDataLegacy::s_OmniShadowMapPointLight;
Ref<OmniShadowMap> EditorSharedDataLegacy::s_OmniShadowMapSpotLight;
