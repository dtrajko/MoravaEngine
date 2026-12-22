#pragma once

#include "Light/DirectionalLightLegacy.h"
#include "Light/PointLightLegacy.h"
#include "Light/SpotLightLegacy.h"
#if defined(GRAPHICS_API_OPENGL)
#include "Platform/OpenGL/OpenGLMoravaShader.h"
#endif


class ShaderMain : public OpenGLMoravaShader
{
public:
	ShaderMain();
	ShaderMain(const char* vertexLocation, const char* fragmentLocation, bool forceCompile = false);

	// Directional Light
	GLint GetUniformLocationAmbientColor();
	GLint GetUniformLocationAmbientIntensity();
	GLint GetUniformLocationDiffuseIntensity();
	GLint GetUniformLocationDirectionalLightDirection();

	GLint GetUniformLocationMaterialSpecularIntensity();
	GLint GetUniformLocationMaterialShininess();

	void SetDirectionalLight(DirectionalLightLegacy* directionalLight);
	void SetPointLights(PointLightLegacy* pointLights, unsigned int lightCount, unsigned int textureUnit, unsigned int offset);
	void SetSpotLights(SpotLightLegacy* spotLights, unsigned int lightCount, unsigned int textureUnit, unsigned int offset);

	~ShaderMain();

private:
	virtual void GetUniformLocations() override;

private:
	int pointLightCount = 0;
	int spotLightCount = 0;

	struct
	{
		GLint uniformEnabled          = -1;
		GLint uniformColor            = -1;
		GLint uniformAmbientIntensity = -1;
		GLint uniformDiffuseIntensity = -1;
		GLint uniformDirection        = -1;
	} uniformDirectionalLight;

	struct
	{
		GLint uniformEnabled          = -1;
		GLint uniformColor            = -1;
		GLint uniformAmbientIntensity = -1;
		GLint uniformDiffuseIntensity = -1;
		GLint uniformPosition         = -1;
		GLint uniformConstant         = -1;
		GLint uniformLinear           = -1;
		GLint uniformExponent         = -1;
	} uniformPointLight[MAX_POINT_LIGHTS];

	struct
	{
		GLint uniformEnabled          = -1;
		GLint uniformColor            = -1;
		GLint uniformAmbientIntensity = -1;
		GLint uniformDiffuseIntensity = -1;
		GLint uniformPosition         = -1;
		GLint uniformDirection        = -1;
		GLint uniformConstant         = -1;
		GLint uniformLinear           = -1;
		GLint uniformExponent         = -1;
		GLint uniformEdge             = -1;
	} uniformSpotLight[MAX_SPOT_LIGHTS];

	struct
	{
		GLint shadowMap = -1;
		GLint farPlane = -1;
	} uniformOmniShadowMap[MAX_POINT_LIGHTS + MAX_SPOT_LIGHTS];

	struct
	{
		GLint uniformSpecularIntensity = -1;
		GLint uniformShininess = -1;
	} uniformMaterial;

};
