#pragma once

#include "Components.h"
#include "World/Effects.h"

#include "entt.hpp"

#include <functional>
#include <tuple>
#include <unordered_map>
#include <vector>


/**
 * The scene of EditorAppScene: entities in a tree, each with an ID, a name, a place in the hierarchy and a transform,
 * plus the components that say what it is (Components.h). Built on EnTT; the renderer reads it every frame
 * and keeps no scene state of its own.
 *
 * Entities are addressed by ID everywhere outside this class (EntityID); the registry handles stay inside.
 * The root entities (no parent) are kept in order, as are each entity's children, so the hierarchy panel shows a stable
 * order.
 */
class Scene
{
public:
	Scene() = default;
	// Not by accident: a copy is made with CopyFrom
	Scene(const Scene&) = delete;
	Scene& operator=(const Scene&) = delete;

	// A new entity with an ID, a name, a hierarchy place and an identity transform, appended to the parent's children
	// (to the roots without a parent). id: NoEntity for a new random ID, or a given one (a loaded scene).
	EntityID CreateEntity(const std::string& name, EntityID parent = NoEntity, EntityID id = NoEntity);
	// Removes the entity and all its descendants
	void DestroyEntity(EntityID id);
	void Clear();

	// This scene becomes a copy of another: the same entities with the same IDs (a selection made in one is valid in the
	// other), in the same hierarchy, with a copy of every component of SceneComponents. The models and materials the
	// components refer to are shared, not loaded again.
	void CopyFrom(const Scene& other);
	// The two scenes trade their content (entities, hierarchy, effects): nothing is copied
	void Swap(Scene& other);
	// A copy of an entity and its descendants (of another scene, or of this one) under parent, as its last child: every
	// component of SceneComponents copied (models and materials shared), the hierarchy's order kept. Each copy's ID is
	// newId(i), i counting the copies in the hierarchy's order from 0 (the root), or a new random one when newId returns
	// NoEntity or an ID in use. Script fields that point inside the subtree point at the copies. Returns the root's copy;
	// copies (when given) gets each source entity's copy.
	EntityID CopySubtree(const Scene& from, EntityID root, EntityID parent,
		const std::function<EntityID(size_t)>& newId = nullptr,
		std::unordered_map<EntityID, EntityID>* copies = nullptr);
	// The entity and its descendants in the hierarchy's order (the root first, each entity before its children)
	std::vector<EntityID> GetSubtree(EntityID root) const;
	// The entity's references to other entities (script fields, a button's click target) that are in to: to those
	// (copies made, a prefab's entities read with new IDs); the others stay
	void RemapEntityReferences(EntityID entity, const std::unordered_map<EntityID, EntityID>& to);

	bool Exists(EntityID id) const { return m_Entities.find(id) != m_Entities.end(); }
	size_t GetEntityCount() const { return m_Entities.size(); }
	const std::vector<EntityID>& GetRoots() const { return m_Roots; }
	const std::vector<EntityID>& GetChildren(EntityID id) const;
	EntityID GetParent(EntityID id) const;
	bool IsDescendantOf(EntityID id, EntityID ancestor) const;

	// Moves the entity under a new parent (NoEntity: to the roots), at the end of its children or at position index.
	// keepWorldTransform: the entity stays where it is in the world (its local transform changes). Refused (false) when
	// the new parent is the entity itself or one of its descendants.
	bool SetParent(EntityID id, EntityID parent, bool keepWorldTransform = true, int index = -1);

	// The entity's transform in the world: its parents' transforms and its own
	glm::mat4 GetWorldTransform(EntityID id) const;
	// Sets the local transform so that the entity ends up at this world transform
	void SetWorldTransform(EntityID id, const glm::mat4& world);

	// Components, by entity ID
	template<typename T, typename... Args>
	T& Add(EntityID id, Args&&... args) { return m_Registry.emplace<T>(Handle(id), std::forward<Args>(args)...); }
	template<typename T>
	T& Get(EntityID id) { return m_Registry.get<T>(Handle(id)); }
	template<typename T>
	const T& Get(EntityID id) const { return m_Registry.get<T>(Handle(id)); }
	template<typename T>
	T* TryGet(EntityID id) { const entt::entity entity = Handle(id); return entity != entt::null ? m_Registry.try_get<T>(entity) : nullptr; }
	template<typename T>
	const T* TryGet(EntityID id) const { const entt::entity entity = Handle(id); return entity != entt::null ? m_Registry.try_get<T>(entity) : nullptr; }
	// Several components of an entity, with one search in the table (each nullptr when the entity hasn't it, or doesn't exist)
	template<typename... T>
	std::tuple<const T*...> TryGetAll(EntityID id) const
	{
		const entt::entity entity = Handle(id);
		return entity != entt::null ? m_Registry.try_get<T...>(entity) : std::tuple<const T*...>();
	}
	// The same for many entities in a row (a walk through the scene): each component's table is looked up once, here, not for
	// every entity. For one walk, not to be kept: a component's table may not exist yet when nothing has the component
	template<typename... T>
	class Reader
	{
	public:
		explicit Reader(const Scene& scene) : m_Scene(scene), m_Tables(scene.m_Registry.storage<T>()...) {}
		std::tuple<const T*...> operator()(EntityID id) const
		{
			const entt::entity entity = m_Scene.Handle(id);
			return entity != entt::null ? std::tuple<const T*...>(Find<T>(entity)...) : std::tuple<const T*...>();
		}
	private:
		template<typename C>
		const C* Find(entt::entity entity) const
		{
			const auto* table = std::get<const entt::storage_for_t<C>*>(m_Tables);
			return table && table->contains(entity) ? &table->get(entity) : nullptr;
		}
		const Scene& m_Scene;
		std::tuple<const entt::storage_for_t<T>*...> m_Tables;
	};
	template<typename T>
	bool Has(EntityID id) const { const entt::entity entity = Handle(id); return entity != entt::null && m_Registry.all_of<T>(entity); }
	template<typename T>
	void Remove(EntityID id) { m_Registry.remove<T>(Handle(id)); }

	// Calls f(id, components&...) for every entity that has all the components
	template<typename... T, typename F>
	void Each(F&& f)
	{
		auto view = m_Registry.view<IDComponent, T...>();
		for (entt::entity entity : view)
		{
			f(view.template get<IDComponent>(entity).ID, view.template get<T>(entity)...);
		}
	}
	template<typename... T, typename F>
	void Each(F&& f) const
	{
		auto view = m_Registry.view<const IDComponent, const T...>();
		for (entt::entity entity : view)
		{
			f(view.template get<const IDComponent>(entity).ID, view.template get<const T>(entity)...);
		}
	}
	// The first entity with the component (NoEntity: none), for the scene's single entities (the environment, the sun,
	// the water)
	template<typename T>
	EntityID FindFirst() const
	{
		auto view = m_Registry.view<const IDComponent, const T>();
		for (entt::entity entity : view)
		{
			return view.template get<const IDComponent>(entity).ID;
		}
		return NoEntity;
	}

	// What a running game added for a short while (flash lights, spawned decals): not entities, not saved, not copied
	SceneEffects& GetEffects() { return m_Effects; }
	const SceneEffects& GetEffects() const { return m_Effects; }

	static EntityID NewID();

	// Checks the scene's operations on a scratch scene (create, parent, world transforms, reparent, destroy); logs and
	// returns false on the first failure
	static bool SelfTest();

private:
	// The registry's entity, or entt::null: one search in the table (the renderer asks thousands of times a frame)
	entt::entity Handle(EntityID id) const { auto it = m_Entities.find(id); return it != m_Entities.end() ? it->second : entt::null; }
	std::vector<EntityID>& SiblingList(EntityID parent); // the parent's children, or the roots

	entt::registry m_Registry;
	std::unordered_map<EntityID, entt::entity> m_Entities;
	std::vector<EntityID> m_Roots;
	SceneEffects m_Effects;
};
