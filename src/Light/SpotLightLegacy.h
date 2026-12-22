#pragma once

#include "Light/PointLightLegacy.h"
#include "Light/DirectionalLightLegacy.h"


class SpotLightLegacy : public DirectionalLightLegacy, PointLightLegacy
{
public:
	SpotLightLegacy();
	SpotLightLegacy(GLuint shadowWidth, GLuint shadowHeight, GLfloat nearPlane, GLfloat farPlane,
		bool enabled, glm::vec3 color, GLfloat ambientIntensity, GLfloat diffuseIntensity,
		glm::vec3 position, glm::vec3 direction,
		GLfloat constant, GLfloat linear, GLfloat exponent, GLfloat edge);
	~SpotLightLegacy();

	void UseLight(GLint enabledLocation, GLint ambientColorLocation, GLint ambientIntensityLocation, GLint diffuseIntensityLocation,
		GLint positionLocation, GLint directionLocation,
		GLint constantLocation, GLint linearLocation, GLint exponentLocation,
		GLint edgeLocation);
	inline ShadowMapLegacy* GetShadowMap() { return PointLightLegacy::GetShadowMap(); };
	inline GLfloat GetFarPlane() { return PointLightLegacy::GetFarPlane(); };
	void SetFlash(glm::vec3 position, glm::vec3 direction);
	PointLightLegacy* const GetBasePL() const { return (PointLightLegacy*)this; }
	inline const float GetEdge() const { return m_Edge; };
	void SetEdge(float edge);

private:
	GLfloat m_Edge;
	GLfloat m_EdgeProcessed;

};
