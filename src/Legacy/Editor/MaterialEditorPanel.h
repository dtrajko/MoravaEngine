#pragma once

#include "Renderer/Resources/Texture.h"


class MaterialEditorPanel
{
public:
	MaterialEditorPanel();
	~MaterialEditorPanel();

	void OnImGuiRender(bool* p_open = (bool*)0);

private:
	H2M::Ref<H2M::Texture2D> m_CheckerboardTexture;

};
