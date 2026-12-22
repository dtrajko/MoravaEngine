#include "Light/SpotLightLegacy.h"


SpotLightLegacy::SpotLightLegacy()
	: DirectionalLightLegacy(), PointLightLegacy()
{
	m_Edge = 0.0f;
	m_EdgeProcessed = cosf(glm::radians(m_Edge));

	PointLightLegacy::m_Enabled = false;
}

SpotLightLegacy::SpotLightLegacy(GLuint shadowWidth, GLuint shadowHeight, GLfloat nearPlane, GLfloat farPlane,
	bool enabled, glm::vec3 color, GLfloat ambientIntensity, GLfloat diffuseIntensity,
	glm::vec3 position, glm::vec3 direction,
	GLfloat constant, GLfloat linear, GLfloat exponent, GLfloat edge)
	: DirectionalLightLegacy(shadowWidth, shadowHeight, enabled, color, ambientIntensity, diffuseIntensity, direction, false),
	PointLightLegacy(shadowWidth, shadowHeight, nearPlane, farPlane, enabled, color, ambientIntensity, diffuseIntensity,
		position, constant, linear, exponent)
{
	m_Edge = edge;
	m_EdgeProcessed = cosf(glm::radians(m_Edge));

	PointLightLegacy::m_Enabled = enabled;
}

void SpotLightLegacy::UseLight(GLint enabledLocation, GLint ambientColorLocation, GLint ambientIntensityLocation, GLint diffuseIntensityLocation,
	GLint positionLocation, GLint directionLocation,
	GLint constantLocation, GLint linearLocation, GLint exponentLocation,
	GLint edgeLocation)
{
	glUniform1i(enabledLocation, PointLightLegacy::m_Enabled);
	glUniform3f(ambientColorLocation, PointLightLegacy::m_Color.r, PointLightLegacy::m_Color.g, PointLightLegacy::m_Color.b);
	glUniform1f(ambientIntensityLocation, PointLightLegacy::m_Enabled ? PointLightLegacy::m_AmbientIntensity : 0.0f);
	glUniform1f(diffuseIntensityLocation, PointLightLegacy::m_Enabled ? PointLightLegacy::m_DiffuseIntensity : 0.0f);
	glUniform3f(positionLocation, m_Position.x, m_Position.y, m_Position.z);
	glUniform3f(directionLocation, GetDirection().x, GetDirection().y, GetDirection().z);
	glUniform1f(constantLocation, m_Constant);
	glUniform1f(linearLocation, m_Linear);
	glUniform1f(exponentLocation, m_Exponent);
	glUniform1f(edgeLocation, m_EdgeProcessed);
}

void SpotLightLegacy::SetFlash(glm::vec3 position, glm::vec3 direction)
{
	m_Position = position;
	SetDirection(direction);
}

void SpotLightLegacy::SetEdge(float edge)
{
	m_Edge = edge;
	m_EdgeProcessed = cosf(glm::radians(m_Edge));
}

SpotLightLegacy::~SpotLightLegacy()
{

}
