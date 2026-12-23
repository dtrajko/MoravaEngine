/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "entt.hpp"

#include "Core/Assertions.h"
#include "Legacy/Scene/ComponentsLegacy.h"

#include "Renderer/Resources/Model.h"
#include "Legacy/Scene/SceneLegacy.h"

#include "Core/Log.h"
#include "Material/MaterialLegacy.h"


namespace H2M
{

	struct TransformComponentLegacy;

	class EntityLegacy
	{
	public:
		EntityLegacy();
		EntityLegacy(entt::entity handle, SceneLegacy* scene);
		EntityLegacy(const EntityLegacy& other) = default;

		template<typename T, typename... Args>
		T& AddComponent(Args&&... args)
		{
			MORAVA_CORE_ASSERT(!HasComponent<T>(), "Entity already has component!");
			T& component = m_Scene->m_Registry.emplace<T>(m_EntityHandle, std::forward<Args>(args)...);
			m_Scene->OnComponentAdded<T>(*this, component);
			return component;
		}

		template<typename T, typename... Args>
		T& AddOrReplaceComponent(Args&&... args)
		{
			T& component = m_Scene->m_Registry.emplace_or_replace<T>(m_EntityHandle, std::forward<Args>(args)...);
			m_Scene->OnComponentAdded<T>(*this, component);
			return component;
		}

		template<typename T>
		T& GetComponent()
		{
			MORAVA_CORE_ASSERT(HasComponent<T>(), "Entity does not have component!");
			return m_Scene->m_Registry.get<T>(m_EntityHandle);
		}

		template<typename... T>
		bool HasComponent()
		{
			return m_Scene->m_Registry.all_of<T...>(m_EntityHandle);
		}

		template<typename... T>
		bool HasComponent() const
		{
			// entt::registry uses all_of<T...> instead of has<T...>
			return m_Scene->m_Registry.all_of<T...>(m_EntityHandle);
		}

		template<typename T>
		void RemoveComponent()
		{
			MORAVA_CORE_ASSERT(HasComponent<T>(), "Entity does not have component!");
			m_Scene->m_Registry.remove<T>(m_EntityHandle);
		}

		TransformComponentLegacy& Transform();
		glm::mat4 Transform() const;

		void SetMaterial(MaterialLegacy* material) { m_Material = material; }
		MaterialLegacy* GetMaterial() { return m_Material; }

		operator entt::entity() const { return m_EntityHandle; }
		operator uint32_t() const { return (uint32_t)m_EntityHandle; }
		operator bool() const { return (uint32_t)m_EntityHandle && m_Scene; }

		inline bool operator==(const EntityLegacy& other) const {
			return m_EntityHandle == other.m_EntityHandle && m_Scene == other.m_Scene;
		};
		inline bool operator!=(const EntityLegacy& other) const {
			return !(*this == other);
		};

		void SetParentUUID(UUIDLegacy parent) { GetComponent<RelationshipComponentLegacy>().ParentHandle = parent; }
		UUIDLegacy GetParentUUID() { return GetComponent<RelationshipComponentLegacy>().ParentHandle; }
		std::vector<UUIDLegacy>& Children() { return GetComponent<RelationshipComponentLegacy>().Children; }

		bool HasParent();

		bool IsAncesterOf(EntityLegacy entity);

		bool IsDescendantOf(EntityLegacy entity)
		{
			return entity.IsAncesterOf(*this);
		}

		UUIDLegacy GetUUID() { return GetComponent<IDComponentLegacy>().ID; }
		const std::string& GetName() { return GetComponent<TagComponentLegacy>().Tag; }

		UUIDLegacy GetSceneUUID();

		inline uint32_t GetHandle() { return (uint32_t)m_EntityHandle; }

		inline bool IsValid() { return m_EntityHandle != entt::null && (int)m_EntityHandle != 0 && std::abs((int)m_EntityHandle) < 100000; }

	private:
		EntityLegacy(const std::string& name);

	private:
		entt::entity m_EntityHandle{ entt::null };
		SceneLegacy* m_Scene;

		MaterialLegacy* m_Material;

		friend class SceneLegacy;
		friend class ScriptEngine;

	};

}
