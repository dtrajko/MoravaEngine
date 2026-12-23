/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "EntityLegacy.h"

#include "Legacy/Scene/ComponentsLegacy.h"
#include "Legacy/Scene/SceneLegacy.h"


namespace H2M {

	EntityLegacy::EntityLegacy()
	{
		m_Material = nullptr;

		m_EntityHandle = entt::null;
		m_Scene = nullptr;
	}

	EntityLegacy::EntityLegacy(entt::entity handle, SceneLegacy* scene)
		: m_EntityHandle(handle), m_Scene(scene)
	{
	}

	TransformComponentLegacy& EntityLegacy::Transform()
	{
		return m_Scene->m_Registry.get<TransformComponentLegacy>(m_EntityHandle);
	}

	glm::mat4 EntityLegacy::Transform() const
	{
		return m_Scene->m_Registry.get<TransformComponentLegacy>(m_EntityHandle).GetTransform();
	}

	bool EntityLegacy::HasParent()
	{
		return m_Scene->FindEntityByUUID(GetParentUUID());
	}

	bool EntityLegacy::IsAncesterOf(EntityLegacy entity)
	{
		const auto& children = Children();

		if (children.size() == 0)
			return false;

		for (UUIDLegacy child : children)
		{
			if (child == entity.GetUUID())
				return true;
		}

		for (UUIDLegacy child : children)
		{
			if (m_Scene->FindEntityByUUID(child).IsAncesterOf(entity))
				return true;
		}

		return false;
	}

	UUIDLegacy EntityLegacy::GetSceneUUID()
	{
		return m_Scene->GetUUID();
	}

}
