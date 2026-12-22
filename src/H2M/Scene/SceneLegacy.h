/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "H2M/Core/Ref.h"
#include "H2M/Core/UUIDLegacy.h"
#include "H2M/Editor/EditorCameraH2M.h"
#include "H2M/Renderer/MaterialH2M.h"
#include "H2M/Renderer/SceneEnvironmentH2M.h"
#include "H2M/Renderer/TextureH2M.h"
#include "H2M/Scene/ComponentsH2M.h"
#include "H2M/Scene/SceneCameraH2M.h"

#include "Shader/MoravaShader.h"

#include "entt.hpp"

#include <string>
#include <unordered_map>

 // Box2D
#include <box2d/box2d.h>


class b2World;

namespace H2M
{

	struct LightH2M
	{
		glm::vec3 Direction;
		glm::vec3 Radiance;
		float Multiplier = 1.0f;
	};

	struct DirectionalLightH2M
	{
		glm::vec3 Direction = { 0.0f, 0.0f, 0.0f };
		glm::vec3 Radiance = { 0.0f, 0.0f, 0.0f };
		float Multiplier = 0.0f;

		// C++ only
		bool CastShadows = true;
	};

	struct PointLightH2M
	{
		glm::vec3 Position = { 0.0f, 0.0f, 0.0f };
		float Multiplier = 0.0f;
		glm::vec3 Radiance = { 0.0f, 0.0f, 0.0f };
		float MinRadius = 0.001f;
		float Radius = 25.0f;
		float Falloff = 1.f;
		float SourceSize = 0.1f;
		bool CastsShadows = true;
		char Padding[3]{ 0, 0, 0 };
	};

	struct LightEnvironmentH2M
	{
		DirectionalLightH2M DirectionalLights[4];
		std::vector<PointLightH2M> PointLights;
	};

	class EntityH2M;
	class SceneRendererLegacy;
	class Renderer2D_H2M;

	using EntityMapH2M = std::unordered_map<UUIDLegacy, entt::entity>;

	// class SceneLegacy : public RefCounted
	class SceneLegacy : public AssetH2M
	{
	public:
		// Draws a mesh entity in OnUpdate (SCENE_HAZEL_ENV_MAP: EnvMapSceneRendererLegacy::SubmitEntity, set by its Init); nullptr: none
		inline static void (*s_SubmitEntity)(EntityH2M entity) = nullptr;

		SceneLegacy(const std::string& debugName = "SceneLegacy", bool isEditorScene = false, bool initalize = true);
		~SceneLegacy();

		static Ref<SceneLegacy> Copy(Ref<SceneLegacy> other);
		void CopyTo(Ref<SceneLegacy>& target); // Working on Hazel LIVE! #14

		EntityH2M CreateEntity(const std::string& name = "");
		EntityH2M CreateEntity(const std::string& name, Ref<SceneLegacy> scene);
		EntityH2M CreateEntityWithUUID(UUIDLegacy uuid, const std::string& name = "", bool runtimeMap = false);
		void DestroyEntity(EntityH2M entity);
		EntityH2M CloneEntity(EntityH2M entity);
		void DuplicateEntity(EntityH2M entity); // Cherno's version, same as CloneEntity

		void Init();

		// Runtime
		void OnRuntimeStart();
		void OnRuntimeStop();

		void OnSimulationStart();
		void OnSimulationEnd();

		void OnUpdate(Timestep ts); // TODO: replaced by OnUpdateRuntime/OnUpdateEditor, should be removed
		void OnUpdateRuntime(Timestep ts);
		void OnUpdateEditor(Timestep ts, EditorCameraH2M& camera);
		void OnRenderRuntime(Ref<SceneRendererLegacy> renderer, Timestep ts);
		void OnRenderEditor(Ref<SceneRendererLegacy> renderer, Timestep ts, const EditorCameraH2M& editorCamera);
		void OnEvent(Event& e);

		void SetViewportSize(uint32_t width, uint32_t height);

		void OnViewportResize(uint32_t width, uint32_t height);

		EntityH2M GetPrimaryCameraEntity();

		template<typename T>
		void OnComponentAdded(EntityH2M entity, T& component);

		inline void SetCamera(const CameraH2M& camera) { m_Camera = camera; };
		inline CameraH2M* GetCamera() { return &m_Camera; }

		void SetSkyboxMaterial(Ref<MaterialH2M> skyboxMaterial) { m_SkyboxMaterial = skyboxMaterial; }
		Ref<MaterialH2M> GetSkyboxMaterial() { return m_SkyboxMaterial; }

		void SetEnvironment(const EnvironmentH2M& environment);
		inline const EnvironmentH2M& GetEnvironment() const { return m_Environment; }
		void SetSkybox(const Ref<TextureCubeH2M>& skybox);

		LightH2M& GetLight() { return m_Light; }
		inline const LightH2M& GetLight() const { return m_Light; }
		inline void SetLight(LightH2M light) { m_Light = light; };

		EntityH2M GetMainCameraEntity();

		inline void SetSkyboxLod(float LOD) { m_SkyboxLod = LOD; }
		float& GetSkyboxLod() { return m_SkyboxLod; }
		float GetSkyboxLod() const { return m_SkyboxLod; }

		template<typename... Components>
		auto GetAllEntitiesWith()
		{
			return m_Registry.view<Components...>();
		}

		EntityH2M FindEntityByTag(const std::string& tag);
		EntityH2M FindEntityByUUID(UUIDLegacy id);

		void ConvertToLocalSpace(EntityH2M entity);
		void ConvertToWorldSpace(EntityH2M entity);
		glm::mat4 GetTransformRelativeToParent(EntityH2M entity);
		glm::mat4 GetWorldSpaceTransformMatrix(EntityH2M entity);
		TransformComponentH2M GetWorldSpaceTransform(EntityH2M entity);

		void ParentEntity(EntityH2M entity, EntityH2M parent);
		void UnparentEntity(EntityH2M entity, bool convertToWorldSpace = true);

		const EntityMapH2M& GetEntityMapH2M() const { return m_EntityIDMap; }
		
		// Temporary/experimental
		virtual void OnEntitySelected(EntityH2M entity);

		UUIDLegacy GetUUID() const { return m_SceneID; }

		static Ref<SceneLegacy> GetScene(UUIDLegacy uuid);

		bool IsEditorScene() const { return m_IsEditorScene; }
		bool IsPlaying() const { return m_IsPlaying; }

		float GetPhysics2DGravity() const;
		void SetPhysics2DGravity(float gravity);

		// Ref<PhysicsSceneH2M> GetPhysicsScene() const;

		// Editor-specific
		void SetSelectedEntity(entt::entity entity) { m_SelectedEntity = entity; }

		static AssetTypeH2M GetStaticType() { return AssetTypeH2M::Scene; }
		// virtual AssetTypeH2M GetAssetType() const override { return GetStaticType(); }

		const std::string& GetName() const { return m_Name; }
		void SetName(const std::string& name) { m_Name = name; }

		entt::registry& GetRegistry() { return m_Registry; }

	private:
		UUIDLegacy m_SceneID;
		entt::entity m_SceneEntity = entt::null;
		entt::registry m_Registry;

		std::string m_Name;
		bool m_IsEditorScene = false;

		uint32_t m_ViewportWidth = 0;
		uint32_t m_ViewportHeight = 0;

		EntityMapH2M m_EntityIDMap;

	private:
		CameraH2M m_Camera;
		LightH2M m_Light;
		float m_LightMultiplier = 0.3f;

		EnvironmentH2M m_Environment;
		float m_EnvironmentIntensity = 1.0f;
		Ref<TextureCubeH2M> m_SkyboxTexture;
		MoravaShader* m_ShaderSkybox;

		Ref<MaterialH2M> m_SkyboxMaterial;

		entt::entity m_SelectedEntity;

		EntityH2M* m_PhysicsBodyEntityBuffer = nullptr;

		std::string m_DebugName;

		LightEnvironmentH2M m_LightEnvironment;

		EntityH2M* m_Physics2DBodyEntityBuffer = nullptr;

		std::vector<std::function<void()>> m_PostUpdateQueue;

		Ref<Renderer2D_H2M> m_SceneRenderer2D;

		float m_SkyboxLod = 0.0f;
		bool m_IsPlaying = false;
		bool m_ShouldSimulate = false;

		b2WorldId m_WorldId;

		friend class EntityH2M;
		friend class SceneRendererLegacy;
		friend class SceneHierarchyPanelH2M;
		friend class SceneSerializerH2M;
		friend class EnvMapSceneRendererLegacy;

	};

}
