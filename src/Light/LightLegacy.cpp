#include "Light/LightLegacy.h"


LightLegacy::LightLegacy()
{
	m_ShadowMap = nullptr;
	m_LightProj = glm::mat4(1.0f);

	m_Color = glm::vec3(1.0f, 1.0f, 1.0f);
	m_AmbientIntensity = 1.0f;
	m_DiffuseIntensity = 0.0f;
}

LightLegacy::LightLegacy(GLuint shadowWidth, GLuint shadowHeight,
	glm::vec3 color, GLfloat ambientIntensity, GLfloat diffuseIntensity)
{
	m_Color = glm::vec3(color.r, color.g, color.b);
	m_AmbientIntensity = ambientIntensity;
	m_DiffuseIntensity = diffuseIntensity;
}

LightLegacy::~LightLegacy()
{
}
