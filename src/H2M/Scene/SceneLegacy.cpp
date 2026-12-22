/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "SceneLegacy.h"
#include "Core/EnginePaths.h"

#include "H2M/Core/BaseH2M.h"
#if defined(GRAPHICS_API_VULKAN)
#endif
#include "H2M/Renderer/ModelH2M.h"
#include "H2M/Renderer/Renderer2D_H2M.h"
#include "H2M/Renderer/RendererH2M.h"
#include "H2M/Renderer/SceneRendererLegacy.h"
#if defined(GRAPHICS_API_VULKAN)
#include "H2M/Renderer/SceneRendererVulkanH2M.h"
#endif
#include "H2M/Scene/EntityH2M.h"
#include "H2M/Scene/ScriptableEntityH2M.h"

#include "Core/Math.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>

#include <string>
#include <unordered_map>


namespace H2M
{

	static const std::string DefaultEntityName = "Entity";

	std::unordered_map<UUID_H2M, SceneLegacy*> s_ActiveScenes;
	std::unordered_map<UUID_H2M, EntityH2M> s_EntityIDMap;
	std::unordered_map<UUID_H2M, EntityH2M> s_RuntimeEntityIDMap;
	std::unordered_map<UUID_H2M, EntityH2M>* s_ScriptEntityIDMap = &s_EntityIDMap;

	struct SceneComponent
	{
		UUID_H2M SceneID;
	};

	struct Box2DWorldComponent
	{
		std::unique_ptr<b2World> World;
	};

	static void OnScriptComponentConstruct(entt::registry& registry, entt::entity entity)
	{
	}

	static void OnScriptComponentDestroy(entt::registry& registry, entt::entity entity)
	{
	}

	static b2BodyType Rigidbody2DTypeToBox2DBody(Rigidbody2DComponentH2M::BodyType bodyType)
	{
		switch (bodyType)
		{
		case Rigidbody2DComponentH2M::BodyType::Static:		return b2_staticBody;
		case Rigidbody2DComponentH2M::BodyType::Dynamic:	return b2_dynamicBody;
		case Rigidbody2DComponentH2M::BodyType::Kinematic:	return b2_kinematicBody;
		}
		H2M_CORE_ASSERT(false, "Unknown body type!");
		return b2_staticBody;
	}

	template<typename T>
	static void CopyComponent(entt::registry& srcRegistry, entt::registry& dstRegistry, std::unordered_map<UUID_H2M, entt::entity>& enttMap)
	{
		auto components = srcRegistry.view<T>();
		for (auto srcEntity : components)
		{
			entt::entity destEntity = enttMap.at(srcRegistry.get<IDComponentH2M>(srcEntity).ID);

			auto& srcComponent = srcRegistry.get<T>(srcEntity);
			auto& destComponent = dstRegistry.emplace_or_replace<T>(destEntity, srcComponent);
		}
	}

	template<typename T>
	static void CopyComponentIfExists(entt::entity dst, entt::entity src, entt::registry& registry)
	{
		// if (registry.has<T>(src))
		// {
		// 	auto& srcComponent = registry.get<T>(src);
		// 	registry.emplace_or_replace<T>(dst, srcComponent);
		// }
	}

	template<typename Component>
	static void CopyComponentHazel2D(entt::registry& dst, entt::registry& src, const std::unordered_map<UUID_H2M, entt::entity>& enttMap)
	{
		auto view = src.view<Component>();
		for (auto e : view)
		{
			UUID_H2M uuid = src.get<IDComponentH2M>(e).ID;
			H2M_CORE_ASSERT(enttMap.find(uuid) != enttMap.end());
			entt::entity dstEnttID = enttMap.at(uuid);

			auto& component = src.get<Component>(e);
			dst.emplace_or_replace<Component>(dstEnttID, component);
		}
	}

	template<typename Component>
	static void CopyComponentIfExistsHazel2D(EntityH2M dst, EntityH2M src)
	{
		if (src.HasComponent<Component>())
		{
			dst.AddOrReplaceComponent<Component>();
		}
	}

	SceneLegacy::SceneLegacy(const std::string& debugName, bool isEditorScene, bool initalize)
		: m_DebugName(debugName)
	{
		m_SceneEntity = m_Registry.create();

		// TODO: Obviously not necessary in all cases

		// s_ActiveScenes[m_SceneID] = this;

		Init();
	}

	SceneLegacy::~SceneLegacy()
	{
		m_Registry.clear();
		// s_ActiveScenes.erase(m_SceneID);
	}

	RefH2M<SceneLegacy> SceneLegacy::Copy(RefH2M<SceneLegacy> other)
	{
		RefH2M<SceneLegacy> newScene = RefH2M<SceneLegacy>::Create();

		newScene->m_ViewportWidth = other->m_ViewportWidth;
		newScene->m_ViewportHeight = other->m_ViewportHeight;

		auto& srcSceneRegistry = other->m_Registry;
		auto& dstSceneRegistry = newScene->m_Registry;
		std::unordered_map<UUID_H2M, entt::entity> enttMap;

		// Create entities in new scene
		auto idView = srcSceneRegistry.view<IDComponentH2M>();
		for (auto e : idView)
		{
			UUID_H2M uuid = srcSceneRegistry.get<IDComponentH2M>(e).ID;
			const auto& name = srcSceneRegistry.get<TagComponentH2M>(e).Tag;
			EntityH2M newEntity = newScene->CreateEntityWithUUID(uuid, name);
			enttMap[uuid] = (entt::entity)newEntity;
		}

		// Copy components (except IDComponentH2M and TagComponentH2M)
		CopyComponentHazel2D<RelationshipComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<TransformComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<MeshComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<CameraComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<NativeScriptComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<MaterialComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<DirectionalLightComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<PointLightComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<SpotLightComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<SkyLightComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<SpriteRendererComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<CircleRendererComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<Rigidbody2DComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<BoxCollider2DComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<CircleCollider2DComponentH2M>(dstSceneRegistry, srcSceneRegistry, enttMap);

		return newScene;
	}

	void SceneLegacy::DuplicateEntity(EntityH2M entity)
	{
		EntityH2M newEntity;
		if (entity.HasComponent<TagComponentH2M>())
		{
			newEntity = CreateEntity(entity.GetComponent<TagComponentH2M>().Tag);
		}
		else
		{
			newEntity = CreateEntity();
		}

		CopyComponentIfExists<RelationshipComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<TransformComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<MeshComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<CameraComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<NativeScriptComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<MaterialComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<DirectionalLightComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<PointLightComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<SpotLightComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<SkyLightComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<SpriteRendererComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<CircleRendererComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<Rigidbody2DComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<BoxCollider2DComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<CircleCollider2DComponentH2M>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
	}

	/**
	 * Working on Hazel LIVE! #14
	 *
	 * Copy to runtime
	 */
	void SceneLegacy::CopyTo(RefH2M<SceneLegacy>& target)
	{
		// Environment
		target->m_Light = m_Light;
		target->m_LightMultiplier = m_LightMultiplier;

		target->m_Environment = m_Environment;
		target->m_SkyboxTexture = m_SkyboxTexture;
		target->m_SkyboxMaterial = m_SkyboxMaterial;
		target->m_SkyboxLod = m_SkyboxLod;

		std::unordered_map<UUID_H2M, entt::entity> enttMap;
		auto idComponents = m_Registry.view<IDComponentH2M>();
		for (auto entity : idComponents)
		{
			auto uuid = m_Registry.get<IDComponentH2M>(entity).ID;
			EntityH2M e = target->CreateEntityWithUUID(uuid, "Entity", true);
		}

		CopyComponent<TagComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<RelationshipComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<TransformComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<MeshComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<CameraComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<NativeScriptComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<MaterialComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<DirectionalLightComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<PointLightComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<SpotLightComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<SkyLightComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<SpriteRendererComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<CircleRendererComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<Rigidbody2DComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<BoxCollider2DComponentH2M>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<CircleCollider2DComponentH2M>(target->m_Registry, m_Registry, enttMap);

		target->SetPhysics2DGravity(GetPhysics2DGravity());
	}

	EntityH2M SceneLegacy::CreateEntity(const std::string& name, RefH2M<SceneLegacy> scene)
	{
		EntityH2M entity = CreateEntity(name);
		entity.m_Scene = scene.Raw();

		return entity;
	}

	EntityH2M SceneLegacy::CreateEntity(const std::string& name)
	{
#if 1 // New -- not working for point/spot lights in EditorLayerLegacy

		return CreateEntityWithUUID(UUID_H2M(), name);

#else // Old -- working for point/spot lights in EditorLayerLegacy

		const std::string& entityName = name.empty() ? DefaultEntityName : name;

		// ECS
		auto entity = EntityH2M{ m_Registry.create(), this };
		auto& idComponent = entity.AddComponent<IDComponentH2M>();

		entity.AddComponent<TransformComponentH2M>(glm::vec3(0.0f)); // glm::mat4(1.0f)

		// auto& tag = entity.AddComponent<TagComponentH2M>();
		// tag.Tag = name.empty() ? "Entity" : name;
		entity.AddComponent<TagComponentH2M>(name.empty() ? "Entity" : name);

		Log::GetLogger()->debug("CreateEntity name = '{0}'", name);

		s_EntityIDMap[idComponent.ID] = entity;
		return entity;

#endif
	}

	EntityH2M SceneLegacy::CreateEntityWithUUID(UUID_H2M uuid, const std::string& name, bool runtimeMap)
	{
		const std::string& entityName = name.empty() ? DefaultEntityName : name;

		// ECS
		auto entity = EntityH2M{ m_Registry.create(), this };
		auto& idComponent = entity.AddComponent<IDComponentH2M>();
		idComponent.ID = uuid;

		entity.AddComponent<TransformComponentH2M>(glm::vec3(0.0f)); // glm::mat4(1.0f)

		entity.AddComponent<TagComponentH2M>(name);

		Log::GetLogger()->debug("CreateEntityWithID uuid = '{0}', name = '{1}'", static_cast<int>(uuid), name);

		// H2M_CORE_ASSERT(EntityMapH2M.find(uuid) == EntityMapH2M.end());
		auto& entityMapH2M = runtimeMap ? s_RuntimeEntityIDMap : s_EntityIDMap;
		entityMapH2M[uuid] = entity;
		return entity;
	}

	void SceneLegacy::DestroyEntity(EntityH2M entity)
	{
		m_Registry.destroy(entity.m_EntityHandle);
	}

	void SceneLegacy::OnRuntimeStart()
	{
		// 1. Initialize the world definition
		b2WorldDef worldDef = b2DefaultWorldDef();

		worldDef.gravity = b2Vec2{ 0.0f, -9.81f };

		// 2. Create the world and get the ID
		m_WorldId = b2CreateWorld(&worldDef);

		auto view = m_Registry.view<Rigidbody2DComponentH2M>();
		for (auto e : view)
		{
			EntityH2M entity = { e, this };
			auto& transform = entity.GetComponent<TransformComponentH2M>();
			auto& rb2d = entity.GetComponent<Rigidbody2DComponentH2M>();

			b2BodyDef bodyDef;
			bodyDef.type = Rigidbody2DTypeToBox2DBody(rb2d.Type);
			// bodyDef.position = b2Vec2(transform.Translation.x, transform.Translation.y);
			// bodyDef.angle = transform.Rotation.z;

			// b2Body* body = m_PhysicsWorld->CreateBody(&bodyDef);
			// body->SetFixedRotation(rb2d.FixedRotation);
			// rb2d.RuntimeBody = body;

			if (entity.HasComponent<BoxCollider2DComponentH2M>())
			{
				auto& bc2d = entity.GetComponent<BoxCollider2DComponentH2M>();

				// b2PolygonShape boxShape;
				// boxShape.SetAsBox(bc2d.Size.x * transform.Scale.x, bc2d.Size.y * transform.Scale.y);

				// b2FixtureDef fixtureDef;
				// fixtureDef.shape = &boxShape;
				// fixtureDef.density = bc2d.Density;
				// fixtureDef.friction = bc2d.Friction;
				// fixtureDef.restitution = bc2d.Restitution;
				// fixtureDef.restitutionThreshold = bc2d.RestitutionThreshold;
				// body->CreateFixture(&fixtureDef);
			}

			if (entity.HasComponent<CircleCollider2DComponentH2M>())
			{
				auto& cc2d = entity.GetComponent<CircleCollider2DComponentH2M>();

				// b2CircleShape circleShape;
				// circleShape.m_p = b2Vec2(cc2d.Offset.x, cc2d.Offset.y);
				// circleShape.m_radius = transform.Scale.x * cc2d.Radius;

				// b2FixtureDef fixtureDef;
				// fixtureDef.shape = &circleShape;
				// fixtureDef.density = cc2d.Density;
				// fixtureDef.friction = cc2d.Friction;
				// fixtureDef.restitution = cc2d.Restitution;
				// fixtureDef.restitutionThreshold = cc2d.RestitutionThreshold;
				// body->CreateFixture(&fixtureDef);
			}

		}

		// -----------------------------------------
		m_IsPlaying = true;
		s_ScriptEntityIDMap = &s_RuntimeEntityIDMap;

		Log::GetLogger()->info("SceneLegacy::OnRuntimeStart");
	}

	void SceneLegacy::OnRuntimeStop()
	{
		// delete m_PhysicsWorld;
		// m_PhysicsWorld = nullptr;

		// -----------------------------------------
		m_IsPlaying = false;
		delete[] m_PhysicsBodyEntityBuffer;

		s_ScriptEntityIDMap = &s_EntityIDMap;

		Log::GetLogger()->info("SceneLegacy::OnRuntimeStop");
	}

	void SceneLegacy::OnSimulationStart()
	{
		// TODO
		Log::GetLogger()->info("SceneLegacy::OnSimulationStart");
	}

	void SceneLegacy::OnSimulationEnd()
	{
		// TODO
		Log::GetLogger()->info("SceneLegacy::OnSimulationEnd");
	}

	void SceneLegacy::Init()
	{
		MoravaShaderSpecification moravaShaderSpec;

		switch (RendererAPI_H2M::Current())
		{
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPITypeH2M::OpenGL:
			moravaShaderSpec.ShaderType = MoravaShaderSpecification::ShaderType::MoravaShader;
			moravaShaderSpec.VertexShaderPath = SHADERS_DIR "/Hazel/Skybox.vs";
			moravaShaderSpec.FragmentShaderPath = SHADERS_DIR "/Hazel/Skybox.fs";
			break;
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPITypeH2M::Vulkan:
			moravaShaderSpec.ShaderType = MoravaShaderSpecification::ShaderType::HazelShader;
			moravaShaderSpec.HazelShaderPath = RESOURCE_SHADERS_DIR "/Skybox.glsl";
			break;
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPITypeH2M::DX11:
			moravaShaderSpec.ShaderType = MoravaShaderSpecification::ShaderType::DX11Shader;
			moravaShaderSpec.VertexShaderPath = SHADERS_DIR "/HLSL/UnlitVertexShader.hlsl";
			moravaShaderSpec.PixelShaderPath = SHADERS_DIR "/HLSL/UnlitPixelShader.hlsl";
			break;
#endif
		default: break;
		}
		moravaShaderSpec.ForceCompile = false;
		auto skyboxShader = MoravaShader::Create(moravaShaderSpec);

		m_SkyboxMaterial = MaterialLegacy::Create(skyboxShader);
		m_SkyboxMaterial->SetFlag(MaterialFlagH2M::DepthTest, false);

		// auto skyboxShader = HazelShader::Create("Resources/Shaders/Renderer2D.glsl");
		// HazelRenderer::GetShaderLibrary()->Load("Resources/Shaders/Skybox.glsl");
		// auto skyboxShader = HazelRenderer::GetShaderLibrary()->Get("Skybox"); // Spir-V method // Pre-load shaders in order to use Get
		// m_SkyboxMaterial = HazelMaterial::Create(skyboxShader);
		// m_SkyboxMaterial->SetFlag(HazelMaterialFlag::DepthTest, false);
	}

	// TODO: replaced by OnUpdateRuntime/OnUpdateEditor, should be removed
	// Merge OnUpdate/Render into one function?
	void SceneLegacy::OnUpdate(TimestepH2M ts)
	{
		// Box2D physics
		int32_t velocityIterations = 6;
		int32_t positionIterations = 2;

		{
			auto view = m_Registry.view<Rigidbody2DComponentH2M>();
			for (auto entity : view)
			{
				EntityH2M e = { entity, this };
				auto& tc = e.Transform();
				auto& rb2d = e.GetComponent<Rigidbody2DComponentH2M>();
				// b2Body* body = static_cast<b2Body*>(rb2d.RuntimeBody);

				// auto& position = body->GetPosition();
				auto [translation, rotationQuat, scale] = Math::GetTransformDecomposition(tc.GetTransform());
				glm::vec3 rotation = glm::eulerAngles(rotationQuat);

				// tc.GetTransform() = glm::translate(glm::mat4(1.0f), glm::vec3(position.x, position.y, tc.GetTransform()[3].z)) *
				// 	glm::toMat4(glm::quat(glm::vec3(rotation.x, rotation.y, body->GetAngle()))) *
				// 	glm::scale(glm::mat4(1.0f), scale);
			}
		}

		m_Registry.view<MeshComponentH2M>().each([=](auto entity, auto& mc)
			{
				auto mesh = mc.Mesh;
				if (mesh) {
					mesh->OnUpdate(ts, false);
				}
			});

		SceneRendererLegacy::BeginScene(this, { m_Camera, m_Camera.GetViewMatrix() });

		// Render entities
		m_Registry.view<MeshComponentH2M>().each([=](auto entity, auto& mc)
			{
				// TODO: Should we render (logically)
				if (s_SubmitEntity)
				{
					s_SubmitEntity(EntityH2M{ entity, this });
				}
			});

		SceneRendererLegacy::EndScene();

		// Render 2D
		CameraH2M* mainCamera = nullptr;
		glm::mat4 cameraTransform = glm::mat4(1.0f);
		{
			auto view = m_Registry.view<TransformComponentH2M, CameraComponentH2M>();

			// for (auto entity : view)
			// {
			// 	auto [transform, camera] = view.get<TransformComponentH2M, CameraComponentH2M>(entity);
			// 
			// 	if (camera.Primary)
			// 	{
			// 		mainCamera = &camera.Camera;
			// 		cameraTransform = transform.GetTransform();
			// 		break;
			// 	}
			// }
		}

		if (mainCamera)
		{
			// Renderer2D::BeginScene(mainCamera->GetProjectionMatrix(), *cameraTransform);

			auto group = m_Registry.group<TransformComponentH2M>(entt::get<SpriteRendererComponentH2M>);
			for (auto entity : group)
			{
				auto [transform, sprite] = group.get<TransformComponentH2M, SpriteRendererComponentH2M>(entity);

				// Renderer2D::DrawQuad(transform, sprite.Color);
			}

			// Renderer2D::EndScene();
		}
	}

	void SceneLegacy::OnUpdateRuntime(TimestepH2M ts)
	{
		// Update scripts
		{
			//	m_Registry.view<NativeScriptComponentH2M>().each([=](auto entity, auto& nsc)
			//	{
			//		// TODO: Move to scene::OnScenePlay
			//		if (!nsc.Instance)
			//		{
			//			nsc.Instance = nsc.InstantiateScript();
			//			nsc.Instance->m_Entity = EntityH2M{ entity, this };
			//			nsc.Instance->OnCreate();
			//		}
			//	
			//		nsc.Instance->OnUpdate(ts);
			//	});
		}

		// Physics 2D
		{
			const int32_t velocityIterations = 6;
			const int32_t positionIterations = 2;
			// m_PhysicsWorld->Step(ts, velocityIterations, positionIterations);

			// Retrieve transform from Box2D
			auto view = m_Registry.view<Rigidbody2DComponentH2M>();
			for (auto e : view)
			{
				EntityH2M entity = { e, this };
				auto& transform = entity.GetComponent<TransformComponentH2M>();
				auto& rb2d = entity.GetComponent<Rigidbody2DComponentH2M>();

				// b2Body* body = (b2Body*)rb2d.RuntimeBody;
				// const auto& position = body->GetPosition();
				// transform.Translation.x = position.x;
				// transform.Translation.y = position.y;
				// transform.Rotation.z = body->GetAngle();
			}
		}

		// Render 2D
		CameraH2M* mainCamera = nullptr;
		glm::mat4 cameraTransform;
		{
			auto view = m_Registry.view<TransformComponentH2M, CameraComponentH2M>();
			// for (auto entity : view)
			// {
			// 	auto [transform, camera] = view.get<TransformComponentH2M, CameraComponentH2M>(entity);
			// 
			// 	if (camera.Primary)
			// 	{
			// 		mainCamera = &camera.Camera;
			// 		cameraTransform = transform.GetTransform();
			// 		break;
			// 	}
			// }
		}

		if (mainCamera)
		{
			Renderer2D_H2M::BeginScene(*mainCamera, cameraTransform);

			// BEGIN Draw Sprites
			{
				auto group = m_Registry.group<TransformComponentH2M>(entt::get<SpriteRendererComponentH2M>);
				for (auto entity : group)
				{
					auto [transform, sprite] = group.get<TransformComponentH2M, SpriteRendererComponentH2M>(entity);

					Renderer2D_H2M::DrawSprite(transform.GetTransform(), sprite, (int)entity);
				}
			}
			// END Draw Sprites

			// BEGIN Draw Circles
			{
				auto view = m_Registry.view<TransformComponentH2M, CircleRendererComponentH2M>();
				// for (auto entity : view)
				// {
				// 	auto [transform, circle] = view.get<TransformComponentH2M, CircleRendererComponentH2M>(entity);
				// 
				// 	H2M::Renderer2D_H2M::DrawCircle(transform.GetTransform(), circle.Color, circle.Thickness, circle.Fade, (int)entity);
				// }
			}
			// END Draw Circles

			Renderer2D_H2M::EndScene();
		}
	}

	void SceneLegacy::OnUpdateEditor(TimestepH2M ts, EditorCameraH2M& camera)
	{
		Renderer2D_H2M::BeginScene(camera);

		// BEGIN Draw Sprites
		{
			auto group = m_Registry.group<TransformComponentH2M>(entt::get<SpriteRendererComponentH2M>);
			for (auto entity : group)
			{
				auto [transform, sprite] = group.get<TransformComponentH2M, SpriteRendererComponentH2M>(entity);

				Renderer2D_H2M::DrawSprite(transform.GetTransform(), sprite, (int)entity);
			}
		}
		// END Draw Sprites

		// BEGIN Draw Circles
		{
			auto view = m_Registry.view<TransformComponentH2M, CircleRendererComponentH2M>();
			// for (auto entity : view)
			// {
			// 	auto [transform, circle] = view.get<TransformComponentH2M, CircleRendererComponentH2M>(entity);
			// 
			// 	H2M::Renderer2D_H2M::DrawCircle(transform.GetTransform(), circle.Color, circle.Thickness, circle.Fade, (int)entity);
			// }
		}
		// END Draw Circles

		Renderer2D_H2M::EndScene();
	}

	void SceneLegacy::OnViewportResize(uint32_t width, uint32_t height)
	{
		SetViewportSize(width, height);

		// Resize our non-FixedAspectRatio cameras
		auto view = m_Registry.view<CameraComponentH2M>();
		for (auto entity : view)
		{
			auto& cameraComponent = view.get<CameraComponentH2M>(entity);
			if (!cameraComponent.FixedAspectRatio) {
				cameraComponent.Camera.SetViewportSize((float)width, (float)height);
			}
		}
	}

	EntityH2M SceneLegacy::GetPrimaryCameraEntity()
	{
		auto view = m_Registry.view<CameraComponentH2M>();
		for (auto entity : view)
		{
			const auto& camera = view.get<CameraComponentH2M>(entity);
			if (camera.Primary)
				return EntityH2M{ entity, this };
		}
		return {};
	}

	void SceneLegacy::OnRenderRuntime(RefH2M<SceneRendererLegacy> renderer, TimestepH2M ts)
	{
		/////////////////////////////////////////////////////////////////////
		// RENDER 3D SCENE
		/////////////////////////////////////////////////////////////////////

		EntityH2M cameraEntity = GetMainCameraEntity();
		if (!cameraEntity) return;

		// Process camera entity
		glm::mat4 cameraViewMatrix = glm::inverse(cameraEntity.GetComponent<TransformComponentH2M>().Transform);
		H2M_CORE_ASSERT(cameraEntity, "Scene does not contain any cameras!");
		SceneCameraH2M& camera = cameraEntity.GetComponent<CameraComponentH2M>();
		camera.SetViewportSize((float)m_ViewportWidth, (float)m_ViewportHeight);

		// Process lights
		{
			m_LightEnvironment = LightEnvironmentH2M();
			auto lights = m_Registry.group<DirectionalLightComponentH2M>(entt::get<TransformComponentH2M>);
			uint32_t directionalLightIndex = 0;
			for (auto entity : lights)
			{
				auto [transformComponent, lightComponent] = lights.get<TransformComponentH2M, DirectionalLightComponentH2M>(entity);
				glm::vec3 direction = -glm::normalize(glm::mat3(transformComponent.GetTransform()) * glm::vec3(1.0f));
				m_LightEnvironment.DirectionalLights[directionalLightIndex++] =
				{
					direction,
					lightComponent.Radiance,
					1.0f,
					lightComponent.CastShadows,
				};
			}
		}

		// TODO: only one sky light at the moment!
		{
			m_Environment = EnvironmentH2M();
			auto lights = m_Registry.group<SkyLightComponentH2M>(entt::get<TransformComponentH2M>);
			for (auto entity : lights)
			{
				auto [transformComponent, skyLightComponent] = lights.get<TransformComponentH2M, SkyLightComponentH2M>(entity);
				m_Environment = skyLightComponent.SceneEnvironment;
				SetSkybox(m_Environment.RadianceMap);
			}
		}
	}

	void SceneLegacy::OnRenderEditor(RefH2M<SceneRendererLegacy>, TimestepH2M ts, const EditorCameraH2M& editorCamera)
	{
		/////////////////////////////////////////////////////////////////////
		// RENDER 3D SCENE
		/////////////////////////////////////////////////////////////////////

#if defined(GRAPHICS_API_VULKAN)
		if (RendererAPI_H2M::Current() == RendererAPITypeH2M::Vulkan)
		{
			m_SkyboxMaterial->Set("u_Uniforms.TextureLod", m_SkyboxLod);

			auto group = m_Registry.group<MeshComponentH2M>(entt::get<TransformComponentH2M>);
			SceneRendererVulkanH2M::BeginScene(this, { editorCamera, editorCamera.GetViewMatrix() });
			for (auto entity : group)
			{
				auto [meshComponent, transformComponent] = group.get<MeshComponentH2M, TransformComponentH2M>(entity);
				if (meshComponent.Mesh)
				{
					meshComponent.Mesh->OnUpdate(ts);

					// TODO: Should we render (logically)

					if (m_SelectedEntity == entity)
					{
						SceneRendererVulkanH2M::SubmitSelectedMesh(meshComponent, transformComponent);
					}
					else {
						SceneRendererVulkanH2M::SubmitMesh(meshComponent, transformComponent);
					}
				}
			}
			SceneRendererVulkanH2M::EndScene();
		}
		else
#endif
		{
			// Process lights
			{
				m_LightEnvironment = LightEnvironmentH2M();
				auto lights = m_Registry.group<DirectionalLightComponentH2M>(entt::get<TransformComponentH2M>);
				uint32_t directionalLightIndex = 0;
				for (auto entity : lights)
				{
					auto [transformComponent, lightComponent] = lights.get<TransformComponentH2M, DirectionalLightComponentH2M>(entity);
					glm::vec3 direction = -glm::normalize(glm::mat3(transformComponent.GetTransform()) * glm::vec3(1.0f));
					m_LightEnvironment.DirectionalLights[directionalLightIndex++] =
					{
						direction,
						lightComponent.Radiance,
						1.0f,
						lightComponent.CastShadows,
					};
				}
			}

			// TODO: only one sky light at the moment!
			{
				m_Environment = EnvironmentH2M();
				auto lights = m_Registry.group<SkyLightComponentH2M>(entt::get<TransformComponentH2M>);
				for (auto entity : lights)
				{
					auto [transformComponent, skyLightComponent] = lights.get<TransformComponentH2M, SkyLightComponentH2M>(entity);
					m_Environment = skyLightComponent.SceneEnvironment;
					SetSkybox(m_Environment.RadianceMap);
				}
			}

			// Meshes are not submitted to SceneRendererLegacy here: it is not initialized for OpenGL
			// (SceneRendererLegacy::Init() is disabled), and OpenGL scenes draw their meshes with their own
			// renderer (e.g. EnvMapSceneRendererLegacy). Before May 2026 this submission only ran for Vulkan.
		}
	}

	void SceneLegacy::SetEnvironment(const EnvironmentH2M& environment)
	{
		m_Environment = environment;
		SetSkybox(environment.RadianceMap);
	}

	void SceneLegacy::SetSkybox(const RefH2M<TextureCubeH2M>& skybox)
	{
		m_SkyboxTexture = skybox;

		if (m_ShaderSkybox != nullptr)
		{
			m_ShaderSkybox->SetInt("u_Texture", skybox.Raw()->GetID());
		}

		m_SkyboxMaterial->Set("u_Texture", skybox);
	}

	EntityH2M SceneLegacy::GetMainCameraEntity()
	{
		auto view = m_Registry.view<CameraComponentH2M>();
		for (auto entity : view)
		{
			auto& comp = view.get<CameraComponentH2M>(entity);
			if (comp.Primary)
			{
				return { entity, this };
			}
		}
		return {};
	}

	EntityH2M SceneLegacy::FindEntityByUUID(UUID_H2M id)
	{
		auto view = m_Registry.view<IDComponentH2M>();
		for (auto entity : view)
		{
			auto& idComponent = m_Registry.get<IDComponentH2M>(entity);
			if (idComponent.ID == id)
				return EntityH2M(entity, this);
		}

		return EntityH2M{};
	}

	void SceneLegacy::ConvertToLocalSpace(EntityH2M entity)
	{
		EntityH2M parent = FindEntityByUUID(entity.GetParentUUID());

		if (!parent)
			return;

		auto& transform = entity.Transform();
		glm::mat4 parentTransform = GetWorldSpaceTransformMatrix(parent);

		glm::mat4 localTransform = glm::inverse(parentTransform) * transform.GetTransform();
		Math::DecomposeTransform(localTransform, transform.Translation, transform.Rotation, transform.Scale);
	}

	void SceneLegacy::ConvertToWorldSpace(EntityH2M entity)
	{
		EntityH2M parent = FindEntityByUUID(entity.GetParentUUID());

		if (!parent)
			return;

		glm::mat4 transform = GetTransformRelativeToParent(entity);
		auto& entityTransform = entity.Transform();
		Math::DecomposeTransform(transform, entityTransform.Translation, entityTransform.Rotation, entityTransform.Scale);
	}

	glm::mat4 SceneLegacy::GetTransformRelativeToParent(EntityH2M entity)
	{
		glm::mat4 transform(1.0f);

		EntityH2M parent = FindEntityByUUID(entity.GetParentUUID());
		if (parent)
			transform = GetTransformRelativeToParent(parent);

		return transform * entity.Transform().GetTransform();
	}

	glm::mat4 SceneLegacy::GetWorldSpaceTransformMatrix(EntityH2M entity)
	{
		glm::mat4 transform = entity.Transform().GetTransform();

		while (EntityH2M parent = FindEntityByUUID(entity.GetParentUUID()))
		{
			transform = parent.Transform().GetTransform() * transform;
			entity = parent;
		}

		return transform;
	}

	// TODO: Definitely cache this at some point
	TransformComponentH2M SceneLegacy::GetWorldSpaceTransform(EntityH2M entity)
	{
		glm::mat4 transform = GetWorldSpaceTransformMatrix(entity);
		TransformComponentH2M transformComponent;

		Math::DecomposeTransform(transform, transformComponent.Translation, transformComponent.Rotation, transformComponent.Scale);

		glm::quat rotationQuat = glm::quat(transformComponent.Rotation);
		transformComponent.Up = glm::normalize(glm::rotate(rotationQuat, glm::vec3(0.0f, 1.0f, 0.0f)));
		transformComponent.Right = glm::normalize(glm::rotate(rotationQuat, glm::vec3(1.0f, 0.0f, 0.0f)));
		transformComponent.Forward = glm::normalize(glm::rotate(rotationQuat, glm::vec3(0.0f, 0.0f, -1.0f)));

		return transformComponent;
	}

	void SceneLegacy::ParentEntity(EntityH2M entity, EntityH2M parent)
	{
		if (parent.IsDescendantOf(entity))
		{
			UnparentEntity(parent);

			EntityH2M newParent = FindEntityByUUID(entity.GetParentUUID());
			if (newParent)
			{
				UnparentEntity(entity);
				ParentEntity(parent, newParent);
			}
		}
		else
		{
			EntityH2M previousParent = FindEntityByUUID(entity.GetParentUUID());

			if (previousParent)
				UnparentEntity(entity);
		}

		entity.SetParentUUID(parent.GetUUID());
		parent.Children().push_back(entity.GetUUID());

		ConvertToLocalSpace(entity);
	}

	void SceneLegacy::UnparentEntity(EntityH2M entity, bool convertToWorldSpace)
	{
		EntityH2M parent = FindEntityByUUID(entity.GetParentUUID());
		if (!parent)
			return;

		auto& parentChildren = parent.Children();
		parentChildren.erase(std::remove(parentChildren.begin(), parentChildren.end(), entity.GetUUID()), parentChildren.end());

		if (convertToWorldSpace)
			ConvertToWorldSpace(entity);

		entity.SetParentUUID(0);
	}

	void SceneLegacy::OnEntitySelected(EntityH2M entity)
	{
		// TODO...
	}

	EntityH2M SceneLegacy::FindEntityByTag(const std::string& tag)
	{
		// TODO: If this becomes used often, consider indexing by tag
		auto view = m_Registry.view<TagComponentH2M>();
		for (auto entity : view)
		{
			auto& candidate = view.get<TagComponentH2M>(entity).Tag;
			if (candidate == tag)
			{
				return EntityH2M(entity, this);
			}
		}

		return EntityH2M{};
	}

	RefH2M<SceneLegacy> SceneLegacy::GetScene(UUID_H2M uuid)
	{
		if (s_ActiveScenes.find(uuid) != s_ActiveScenes.end()) {
			return s_ActiveScenes.at(uuid);
		}

		return {};
	}

	void SceneLegacy::SetPhysics2DGravity(float gravity)
	{
		// TODO
	}

	float SceneLegacy::GetPhysics2DGravity() const
	{
		return float{};
	}

	EntityH2M SceneLegacy::CloneEntity(EntityH2M entity)
	{
		EntityH2M entityClone = EntityH2M(m_Registry.create(), this);

		if (entity.HasComponent<IDComponentH2M>()) {
			entityClone.AddComponent<IDComponentH2M>(entity.GetComponent<IDComponentH2M>());
		}

		if (entity.HasComponent<TagComponentH2M>()) {
			entityClone.AddComponent<TagComponentH2M>(entity.GetComponent<TagComponentH2M>());
		}

		if (entity.HasComponent<RelationshipComponentH2M>()) {
			entityClone.AddComponent<RelationshipComponentH2M>(entity.GetComponent<RelationshipComponentH2M>());
		}

		if (entity.HasComponent<TransformComponentH2M>()) {
			entityClone.AddComponent<TransformComponentH2M>(entity.GetComponent<TransformComponentH2M>());
		}

		if (entity.HasComponent<MeshComponentH2M>()) {
			entityClone.AddComponent<MeshComponentH2M>(entity.GetComponent<MeshComponentH2M>());
		}

		if (entity.HasComponent<CameraComponentH2M>()) {
			entityClone.AddComponent<CameraComponentH2M>(entity.GetComponent<CameraComponentH2M>());
		}

		if (entity.HasComponent<NativeScriptComponentH2M>()) {
			entityClone.AddComponent<NativeScriptComponentH2M>(entity.GetComponent<NativeScriptComponentH2M>());
		}

		if (entity.HasComponent<MaterialComponentH2M>()) {
			entityClone.AddComponent<MaterialComponentH2M>(entity.GetComponent<MaterialComponentH2M>());
		}

		if (entity.HasComponent<DirectionalLightComponentH2M>()) {
			entityClone.AddComponent<DirectionalLightComponentH2M>(entity.GetComponent<DirectionalLightComponentH2M>());
		}

		if (entity.HasComponent<PointLightComponentH2M>()) {
			entityClone.AddComponent<PointLightComponentH2M>(entity.GetComponent<PointLightComponentH2M>());
		}

		if (entity.HasComponent<SpotLightComponentH2M>()) {
			entityClone.AddComponent<SpotLightComponentH2M>(entity.GetComponent<SpotLightComponentH2M>());
		}

		if (entity.HasComponent<SkyLightComponentH2M>()) {
			entityClone.AddComponent<SkyLightComponentH2M>(entity.GetComponent<SkyLightComponentH2M>());
		}

		if (entity.HasComponent<SpriteRendererComponentH2M>()) {
			entityClone.AddComponent<SpriteRendererComponentH2M>(entity.GetComponent<SpriteRendererComponentH2M>());
		}

		if (entity.HasComponent<CircleRendererComponentH2M>()) {
			entityClone.AddComponent<CircleRendererComponentH2M>(entity.GetComponent<CircleRendererComponentH2M>());
		}

		if (entity.HasComponent<Rigidbody2DComponentH2M>()) {
			entityClone.AddComponent<Rigidbody2DComponentH2M>(entity.GetComponent<Rigidbody2DComponentH2M>());
		}

		if (entity.HasComponent<BoxCollider2DComponentH2M>()) {
			entityClone.AddComponent<BoxCollider2DComponentH2M>(entity.GetComponent<BoxCollider2DComponentH2M>());
		}

		if (entity.HasComponent<CircleCollider2DComponentH2M>()) {
			entityClone.AddComponent<CircleCollider2DComponentH2M>(entity.GetComponent<CircleCollider2DComponentH2M>());
		}

		Log::GetLogger()->warn("Method SceneLegacy::CopyEntity implemented poorly [Tag: '{0}']", entity.GetComponent<TagComponentH2M>().Tag);

		return entityClone;
	}

	void SceneLegacy::OnEvent(EventH2M& e)
	{
	}

	void SceneLegacy::SetViewportSize(uint32_t width, uint32_t height)
	{
		m_ViewportWidth = width;
		m_ViewportHeight = height;
	}

	template<typename T>
	void SceneLegacy::OnComponentAdded(EntityH2M entity, T& component)
	{
		// static_assert(false);
	}

	template<>
	void SceneLegacy::OnComponentAdded<IDComponentH2M>(EntityH2M entity, IDComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<TagComponentH2M>(EntityH2M entity, TagComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<TransformComponentH2M>(EntityH2M entity, TransformComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<MeshComponentH2M>(EntityH2M entity, MeshComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<CameraComponentH2M>(EntityH2M entity, CameraComponentH2M& component)
	{
		component.Camera.SetViewportSize((float)m_ViewportWidth, (float)m_ViewportHeight);
	}

	template<>
	void SceneLegacy::OnComponentAdded<SpriteRendererComponentH2M>(EntityH2M entity, SpriteRendererComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<CircleRendererComponentH2M>(EntityH2M entity, CircleRendererComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<MaterialComponentH2M>(EntityH2M entity, MaterialComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<DirectionalLightComponentH2M>(EntityH2M entity, DirectionalLightComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<PointLightComponentH2M>(EntityH2M entity, PointLightComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<SpotLightComponentH2M>(EntityH2M entity, SpotLightComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<SkyLightComponentH2M>(EntityH2M entity, SkyLightComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<Rigidbody2DComponentH2M>(EntityH2M entity, Rigidbody2DComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<BoxCollider2DComponentH2M>(EntityH2M entity, BoxCollider2DComponentH2M& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<CircleCollider2DComponentH2M>(EntityH2M entity, CircleCollider2DComponentH2M& component)
	{
	}
}
