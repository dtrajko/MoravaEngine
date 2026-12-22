#pragma once

#include "Framebuffer/ShadowMapLegacy.h"


class OmniShadowMap : public ShadowMapLegacy
{
public:
	OmniShadowMap();
	virtual ~OmniShadowMap();

	virtual bool Init(GLuint width, GLuint height) override;
	virtual void ReadTexture(unsigned int textureUnit) override;
};
