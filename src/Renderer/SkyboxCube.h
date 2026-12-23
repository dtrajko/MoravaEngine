#pragma once

#include "Mesh/Mesh.h"

#include "Renderer/Resources/VertexBuffer.h"
#include "Renderer/Resources/IndexBuffer.h"


class SkyboxCube : public Mesh
{
public:
	SkyboxCube();
	~SkyboxCube();

public:
	H2M::Ref<H2M::VertexBuffer> m_VertexBuffer;
	H2M::Ref<H2M::IndexBuffer> m_IndexBuffer;

	uint32_t m_IndexCount;

};
