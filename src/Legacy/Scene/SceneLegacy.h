/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Core/Ref.h"
#include "Core/UUIDLegacy.h"
#include "Legacy/Editor/EditorCameraLegacy.h"
#include "Renderer/Resources/ShaderMaterial.h"
#include "Renderer/Resources/SceneEnvironment.h"
#include "Renderer/Resources/Texture.h"
#include "Legacy/Scene/ComponentsLegacy.h"
#include "Scene/SceneCamera.h"

#include "Shader/MoravaShader.h"

#include "entt.hpp"

#include <string>
#include <unordered_map>

 // Box2D
#include <box2d/box2d.h>


class b2World;

namespace H2M
{

	struct SceneLightLegacy
	{
		glm::vec3 Direction;
		glm::vec3 Radiance;
		float Multiplier = 1.0f;
	};

	struct SceneDirectionalLightLegacy
	{
		glm::vec3 Direction = { 0.0f, 0.0f, 0.0f };
		glm::vec3 Radiance = { 0.0f, 0.0f, 0.0f };
		float Multiplier = 0.0f;

		// C++ only
		bool CastShadows = true;
	};

	struct ScenePointLightLegacy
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

	struct LightEnvironmentLegacy
	{
		SceneDirectionalLightLegacy DirectionalLights[4];
		std::vector<ScenePointLightLegacy> PointLights;
	};

	class EntityLegacy;
	class SceneRendererLegacy;
	class Renderer2D;

	using EntityMapLegacy = std::unordered_map<UUIDLegacy, entt::entity>;

	// class SceneLegacy : public RefCounted
	class SceneLegacy : public Asset
	{
	public:
		// Draws a mesh entity in OnUpdate (SCENE_HAZEL_ENV_MAP: EnvMapSceneRendererLegacy::SubmitEntity, set by its Init); nullptr: none
		inline static void (*s_SubmitEntity)(EntityLegacy entity) = nullptr;

		SceneLegacy(const std::string& debugName = "SceneLegacy", bool isEditorScene = false, bool initalize = true);
		~SceneLegacy();

		static Ref<SceneLegacy> Copy(Ref<SceneLegacy> other);
		void CopyTo(Ref<SceneLegacy>& target); // Working on Hazel LIVE! #14

		EntityLegacy CreateEntity(const std::string& name = "");
		EntityLegacy CreateEntity(const std::string& name, Ref<SceneLegacy> scene);
		EntityLegacy CreateEntityWithUUID(UUIDLegacy uuid, const std::string& name = "", bool runtimeMap = false);
		void DestroyEntity(EntityLegacy entity);
		EntityLegacy CloneEntity(EntityLegacy entity);
		void DuplicateEntity(EntityLegacy entity); // Cherno's version, same as CloneEntity

		void Init();

		// Runtime
		void OnRuntimeStart();
		void OnRuntimeStop();

		void OnSimulationStart();
		void OnSimulationEnd();

		void OnUpdate(Timestep ts); // TODO: replaced by OnUpdateRuntime/OnUpdateEditor, should be removed
		void OnUpdateRuntime(Timestep ts);
		void OnUpdateEditor(Timestep ts, EditorCameraLegacy& camera);
		void OnRenderRuntime(Ref<SceneRendererLegacy> renderer, Timestep ts);
		void OnRenderEditor(Ref<SceneRendererLegacy> renderer, Timestep ts, const EditorCameraLegacy& editorCamera);
		void OnEvent(Event& e);

		void SetViewportSize(uint32_t width, uint32_t height);

		void OnViewportResize(uint32_t width, uint32_t height);

		EntityLegacy GetPrimaryCameraEntity();

		template<typename T>
		void OnComponentAdded(EntityLegacy entity, T& component);

		inline void SetCamera(const Camera& camera) { m_Camera = camera; };
		inline Camera* GetCamera() { return &m_Camera; }

		void SetSkyboxMaterial(Ref<ShaderMaterial> skyboxMaterial) { m_SkyboxMaterial = skyboxMaterial; }
		Ref<ShaderMaterial> GetSkyboxMaterial() { return m_SkyboxMaterial; }

		void SetEnvironment(const Environment& environment);
		inline const Environment& GetEnvironment() const { return m_Environment; }
		void SetSkybox(const Ref<TextureCube>& skybox);

		SceneLightLegacy& GetLight() { return m_Light; }
		inline const SceneLightLegacy& GetLight() const { return m_Light; }
		inline void SetLight(SceneLightLegacy light) { m_Light = light; };

		EntityLegacy GetMainCameraEntity();

		inline void SetSkyboxLod(float LOD) { m_SkyboxLod = LOD; }
		float& GetSkyboxLod() { return m_SkyboxLod; }
		float GetSkyboxLod() const { return m_SkyboxLod; }

		template<typename... Components>
		auto GetAllEntitiesWith()
		{
			return m_Registry.view<Components...>();
		}

		EntityLegacy FindEntityByTag(const std::string& tag);
		EntityLegacy FindEntityByUUID(UUIDLegacy id);

		void ConvertToLocalSpace(EntityLegacy entity);
		void ConvertToWorldSpace(EntityLegacy entity);
		glm::mat4 GetTransformRelativeToParent(EntityLegacy entity);
		glm::mat4 GetWorldSpaceTransformMatrix(EntityLegacy entity);
		TransformComponentLegacy GetWorldSpaceTransform(EntityLegacy entity);

		void ParentEntity(EntityLegacy entity, EntityLegacy parent);
		void UnparentEntity(EntityLegacy entity, bool convertToWorldSpace = true);

		const EntityMapLegacy& GetEntityMap() const { return m_EntityIDMap; }
		
		// Temporary/experimental
		virtual void OnEntitySelected(EntityLegacy entity);

		UUIDLegacy GetUUID() const { return m_SceneID; }

		static Ref<SceneLegacy> GetScene(UUIDLegacy uuid);

		bool IsEditorScene() const { return m_IsEditorScene; }
		bool IsPlaying() const { return m_IsPlaying; }

		float GetPhysics2DGravity() const;
		void SetPhysics2DGravity(float gravity);

		// Ref<PhysicsScene> GetPhysicsScene() const;

		// Editor-specific
		void SetSelectedEntity(entt::entity entity) { m_SelectedEntity = entity; }

		static AssetTypeLegacy GetStaticType() { return AssetTypeLegacy::Scene; }
		// virtual AssetTypeLegacy GetAssetType() const override { return GetStaticType(); }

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

		EntityMapLegacy m_EntityIDMap;

	private:
		Camera m_Camera;
		SceneLightLegacy m_Light;
		float m_LightMultiplier = 0.3f;

		Environment m_Environment;
		float m_EnvironmentIntensity = 1.0f;
		Ref<TextureCube> m_SkyboxTexture;
		MoravaShader* m_ShaderSkybox;

		Ref<ShaderMaterial> m_SkyboxMaterial;

		entt::entity m_SelectedEntity;

		EntityLegacy* m_PhysicsBodyEntityBuffer = nullptr;

		std::string m_DebugName;

		LightEnvironmentLegacy m_LightEnvironment;

		EntityLegacy* m_Physics2DBodyEntityBuffer = nullptr;

		std::vector<std::function<void()>> m_PostUpdateQueue;

		Ref<Renderer2D> m_SceneRenderer2D;

		float m_SkyboxLod = 0.0f;
		bool m_IsPlaying = false;
		bool m_ShouldSimulate = false;

		b2WorldId m_WorldId;

		friend class EntityLegacy;
		friend class SceneRendererLegacy;
		friend class SceneHierarchyPanel;
		friend class SceneSerializerLegacy;
		friend class EnvMapSceneRendererLegacy;

	};

}
