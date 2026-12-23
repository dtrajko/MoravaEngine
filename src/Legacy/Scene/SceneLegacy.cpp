/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "SceneLegacy.h"
#include "Core/EnginePaths.h"

#include "Core/Base.h"
#if defined(GRAPHICS_API_VULKAN)
#endif
#include "Renderer/Resources/Model.h"
#include "Renderer/Resources/Renderer2D.h"
#include "Renderer/Resources/RenderServices.h"
#include "Legacy/Renderer/SceneRendererLegacy.h"
#if defined(GRAPHICS_API_VULKAN)
#include "Legacy/Renderer/SceneRendererVulkanLegacy.h"
#endif
#include "Legacy/Scene/EntityLegacy.h"
#include "Legacy/Scene/ScriptableEntityLegacy.h"

#include "Core/Math.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>

#include <string>
#include <unordered_map>


namespace H2M
{

	static const std::string DefaultEntityName = "Entity";

	std::unordered_map<UUIDLegacy, SceneLegacy*> s_ActiveScenes;
	std::unordered_map<UUIDLegacy, EntityLegacy> s_EntityIDMap;
	std::unordered_map<UUIDLegacy, EntityLegacy> s_RuntimeEntityIDMap;
	std::unordered_map<UUIDLegacy, EntityLegacy>* s_ScriptEntityIDMap = &s_EntityIDMap;

	struct SceneComponent
	{
		UUIDLegacy SceneID;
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

	static b2BodyType Rigidbody2DTypeToBox2DBody(Rigidbody2DComponentLegacy::BodyType bodyType)
	{
		switch (bodyType)
		{
		case Rigidbody2DComponentLegacy::BodyType::Static:		return b2_staticBody;
		case Rigidbody2DComponentLegacy::BodyType::Dynamic:	return b2_dynamicBody;
		case Rigidbody2DComponentLegacy::BodyType::Kinematic:	return b2_kinematicBody;
		}
		MORAVA_CORE_ASSERT(false, "Unknown body type!");
		return b2_staticBody;
	}

	template<typename T>
	static void CopyComponent(entt::registry& srcRegistry, entt::registry& dstRegistry, std::unordered_map<UUIDLegacy, entt::entity>& enttMap)
	{
		auto components = srcRegistry.view<T>();
		for (auto srcEntity : components)
		{
			entt::entity destEntity = enttMap.at(srcRegistry.get<IDComponentLegacy>(srcEntity).ID);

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
	static void CopyComponentHazel2D(entt::registry& dst, entt::registry& src, const std::unordered_map<UUIDLegacy, entt::entity>& enttMap)
	{
		auto view = src.view<Component>();
		for (auto e : view)
		{
			UUIDLegacy uuid = src.get<IDComponentLegacy>(e).ID;
			MORAVA_CORE_ASSERT(enttMap.find(uuid) != enttMap.end());
			entt::entity dstEnttID = enttMap.at(uuid);

			auto& component = src.get<Component>(e);
			dst.emplace_or_replace<Component>(dstEnttID, component);
		}
	}

	template<typename Component>
	static void CopyComponentIfExistsHazel2D(EntityLegacy dst, EntityLegacy src)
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

	Ref<SceneLegacy> SceneLegacy::Copy(Ref<SceneLegacy> other)
	{
		Ref<SceneLegacy> newScene = Ref<SceneLegacy>::Create();

		newScene->m_ViewportWidth = other->m_ViewportWidth;
		newScene->m_ViewportHeight = other->m_ViewportHeight;

		auto& srcSceneRegistry = other->m_Registry;
		auto& dstSceneRegistry = newScene->m_Registry;
		std::unordered_map<UUIDLegacy, entt::entity> enttMap;

		// Create entities in new scene
		auto idView = srcSceneRegistry.view<IDComponentLegacy>();
		for (auto e : idView)
		{
			UUIDLegacy uuid = srcSceneRegistry.get<IDComponentLegacy>(e).ID;
			const auto& name = srcSceneRegistry.get<TagComponentLegacy>(e).Tag;
			EntityLegacy newEntity = newScene->CreateEntityWithUUID(uuid, name);
			enttMap[uuid] = (entt::entity)newEntity;
		}

		// Copy components (except IDComponentLegacy and TagComponentLegacy)
		CopyComponentHazel2D<RelationshipComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<TransformComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<MeshComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<CameraComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<NativeScriptComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<MaterialComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<DirectionalLightComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<PointLightComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<SpotLightComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<SkyLightComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<SpriteRendererComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<CircleRendererComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<Rigidbody2DComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<BoxCollider2DComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);
		CopyComponentHazel2D<CircleCollider2DComponentLegacy>(dstSceneRegistry, srcSceneRegistry, enttMap);

		return newScene;
	}

	void SceneLegacy::DuplicateEntity(EntityLegacy entity)
	{
		EntityLegacy newEntity;
		if (entity.HasComponent<TagComponentLegacy>())
		{
			newEntity = CreateEntity(entity.GetComponent<TagComponentLegacy>().Tag);
		}
		else
		{
			newEntity = CreateEntity();
		}

		CopyComponentIfExists<RelationshipComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<TransformComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<MeshComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<CameraComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<NativeScriptComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<MaterialComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<DirectionalLightComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<PointLightComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<SpotLightComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<SkyLightComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<SpriteRendererComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<CircleRendererComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<Rigidbody2DComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<BoxCollider2DComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
		CopyComponentIfExists<CircleCollider2DComponentLegacy>(newEntity.m_EntityHandle, entity.m_EntityHandle, m_Registry);
	}

	/**
	 * Working on Hazel LIVE! #14
	 *
	 * Copy to runtime
	 */
	void SceneLegacy::CopyTo(Ref<SceneLegacy>& target)
	{
		// Environment
		target->m_Light = m_Light;
		target->m_LightMultiplier = m_LightMultiplier;

		target->m_Environment = m_Environment;
		target->m_SkyboxTexture = m_SkyboxTexture;
		target->m_SkyboxMaterial = m_SkyboxMaterial;
		target->m_SkyboxLod = m_SkyboxLod;

		std::unordered_map<UUIDLegacy, entt::entity> enttMap;
		auto idComponents = m_Registry.view<IDComponentLegacy>();
		for (auto entity : idComponents)
		{
			auto uuid = m_Registry.get<IDComponentLegacy>(entity).ID;
			EntityLegacy e = target->CreateEntityWithUUID(uuid, "Entity", true);
		}

		CopyComponent<TagComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<RelationshipComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<TransformComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<MeshComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<CameraComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<NativeScriptComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<MaterialComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<DirectionalLightComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<PointLightComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<SpotLightComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<SkyLightComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<SpriteRendererComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<CircleRendererComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<Rigidbody2DComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<BoxCollider2DComponentLegacy>(target->m_Registry, m_Registry, enttMap);
		CopyComponent<CircleCollider2DComponentLegacy>(target->m_Registry, m_Registry, enttMap);

		target->SetPhysics2DGravity(GetPhysics2DGravity());
	}

	EntityLegacy SceneLegacy::CreateEntity(const std::string& name, Ref<SceneLegacy> scene)
	{
		EntityLegacy entity = CreateEntity(name);
		entity.m_Scene = scene.Raw();

		return entity;
	}

	EntityLegacy SceneLegacy::CreateEntity(const std::string& name)
	{
#if 1 // New -- not working for point/spot lights in EditorLayerLegacy

		return CreateEntityWithUUID(UUIDLegacy(), name);

#else // Old -- working for point/spot lights in EditorLayerLegacy

		const std::string& entityName = name.empty() ? DefaultEntityName : name;

		// ECS
		auto entity = EntityLegacy{ m_Registry.create(), this };
		auto& idComponent = entity.AddComponent<IDComponentLegacy>();

		entity.AddComponent<TransformComponentLegacy>(glm::vec3(0.0f)); // glm::mat4(1.0f)

		// auto& tag = entity.AddComponent<TagComponentLegacy>();
		// tag.Tag = name.empty() ? "Entity" : name;
		entity.AddComponent<TagComponentLegacy>(name.empty() ? "Entity" : name);

		Log::GetLogger()->debug("CreateEntity name = '{0}'", name);

		s_EntityIDMap[idComponent.ID] = entity;
		return entity;

#endif
	}

	EntityLegacy SceneLegacy::CreateEntityWithUUID(UUIDLegacy uuid, const std::string& name, bool runtimeMap)
	{
		const std::string& entityName = name.empty() ? DefaultEntityName : name;

		// ECS
		auto entity = EntityLegacy{ m_Registry.create(), this };
		auto& idComponent = entity.AddComponent<IDComponentLegacy>();
		idComponent.ID = uuid;

		entity.AddComponent<TransformComponentLegacy>(glm::vec3(0.0f)); // glm::mat4(1.0f)

		entity.AddComponent<TagComponentLegacy>(name);

		Log::GetLogger()->debug("CreateEntityWithID uuid = '{0}', name = '{1}'", static_cast<int>(uuid), name);

		// MORAVA_CORE_ASSERT(EntityMapLegacy.find(uuid) == EntityMapLegacy.end());
		auto& entityMap = runtimeMap ? s_RuntimeEntityIDMap : s_EntityIDMap;
		entityMap[uuid] = entity;
		return entity;
	}

	void SceneLegacy::DestroyEntity(EntityLegacy entity)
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

		auto view = m_Registry.view<Rigidbody2DComponentLegacy>();
		for (auto e : view)
		{
			EntityLegacy entity = { e, this };
			auto& transform = entity.GetComponent<TransformComponentLegacy>();
			auto& rb2d = entity.GetComponent<Rigidbody2DComponentLegacy>();

			b2BodyDef bodyDef;
			bodyDef.type = Rigidbody2DTypeToBox2DBody(rb2d.Type);
			// bodyDef.position = b2Vec2(transform.Translation.x, transform.Translation.y);
			// bodyDef.angle = transform.Rotation.z;

			// b2Body* body = m_PhysicsWorld->CreateBody(&bodyDef);
			// body->SetFixedRotation(rb2d.FixedRotation);
			// rb2d.RuntimeBody = body;

			if (entity.HasComponent<BoxCollider2DComponentLegacy>())
			{
				auto& bc2d = entity.GetComponent<BoxCollider2DComponentLegacy>();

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

			if (entity.HasComponent<CircleCollider2DComponentLegacy>())
			{
				auto& cc2d = entity.GetComponent<CircleCollider2DComponentLegacy>();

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

		switch (RendererAPI::Current())
		{
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL:
			moravaShaderSpec.ShaderType = MoravaShaderSpecification::ShaderType::MoravaShader;
			moravaShaderSpec.VertexShaderPath = SHADERS_DIR "/Hazel/Skybox.vs";
			moravaShaderSpec.FragmentShaderPath = SHADERS_DIR "/Hazel/Skybox.fs";
			break;
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan:
			moravaShaderSpec.ShaderType = MoravaShaderSpecification::ShaderType::HazelShader;
			moravaShaderSpec.HazelShaderPath = RESOURCE_SHADERS_DIR "/Skybox.glsl";
			break;
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:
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
		m_SkyboxMaterial->SetFlag(MaterialFlag::DepthTest, false);

		// auto skyboxShader = HazelShader::Create("Resources/Shaders/Renderer2D.glsl");
		// HazelRenderer::GetShaderLibrary()->Load("Resources/Shaders/Skybox.glsl");
		// auto skyboxShader = HazelRenderer::GetShaderLibrary()->Get("Skybox"); // Spir-V method // Pre-load shaders in order to use Get
		// m_SkyboxMaterial = HazelMaterial::Create(skyboxShader);
		// m_SkyboxMaterial->SetFlag(HazelMaterialFlag::DepthTest, false);
	}

	// TODO: replaced by OnUpdateRuntime/OnUpdateEditor, should be removed
	// Merge OnUpdate/Render into one function?
	void SceneLegacy::OnUpdate(Timestep ts)
	{
		// Box2D physics
		int32_t velocityIterations = 6;
		int32_t positionIterations = 2;

		{
			auto view = m_Registry.view<Rigidbody2DComponentLegacy>();
			for (auto entity : view)
			{
				EntityLegacy e = { entity, this };
				auto& tc = e.Transform();
				auto& rb2d = e.GetComponent<Rigidbody2DComponentLegacy>();
				// b2Body* body = static_cast<b2Body*>(rb2d.RuntimeBody);

				// auto& position = body->GetPosition();
				auto [translation, rotationQuat, scale] = Math::GetTransformDecomposition(tc.GetTransform());
				glm::vec3 rotation = glm::eulerAngles(rotationQuat);

				// tc.GetTransform() = glm::translate(glm::mat4(1.0f), glm::vec3(position.x, position.y, tc.GetTransform()[3].z)) *
				// 	glm::toMat4(glm::quat(glm::vec3(rotation.x, rotation.y, body->GetAngle()))) *
				// 	glm::scale(glm::mat4(1.0f), scale);
			}
		}

		m_Registry.view<MeshComponentLegacy>().each([=](auto entity, auto& mc)
			{
				auto mesh = mc.Mesh;
				if (mesh) {
					mesh->OnUpdate(ts, false);
				}
			});

		SceneRendererLegacy::BeginScene(this, { m_Camera, m_Camera.GetViewMatrix() });

		// Render entities
		m_Registry.view<MeshComponentLegacy>().each([=](auto entity, auto& mc)
			{
				// TODO: Should we render (logically)
				if (s_SubmitEntity)
				{
					s_SubmitEntity(EntityLegacy{ entity, this });
				}
			});

		SceneRendererLegacy::EndScene();

		// Render 2D
		Camera* mainCamera = nullptr;
		glm::mat4 cameraTransform = glm::mat4(1.0f);
		{
			auto view = m_Registry.view<TransformComponentLegacy, CameraComponentLegacy>();

			// for (auto entity : view)
			// {
			// 	auto [transform, camera] = view.get<TransformComponentLegacy, CameraComponentLegacy>(entity);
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

			auto group = m_Registry.group<TransformComponentLegacy>(entt::get<SpriteRendererComponentLegacy>);
			for (auto entity : group)
			{
				auto [transform, sprite] = group.get<TransformComponentLegacy, SpriteRendererComponentLegacy>(entity);

				// Renderer2D::DrawQuad(transform, sprite.Color);
			}

			// Renderer2D::EndScene();
		}
	}

	void SceneLegacy::OnUpdateRuntime(Timestep ts)
	{
		// Update scripts
		{
			//	m_Registry.view<NativeScriptComponentLegacy>().each([=](auto entity, auto& nsc)
			//	{
			//		// TODO: Move to scene::OnScenePlay
			//		if (!nsc.Instance)
			//		{
			//			nsc.Instance = nsc.InstantiateScript();
			//			nsc.Instance->m_Entity = EntityLegacy{ entity, this };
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
			auto view = m_Registry.view<Rigidbody2DComponentLegacy>();
			for (auto e : view)
			{
				EntityLegacy entity = { e, this };
				auto& transform = entity.GetComponent<TransformComponentLegacy>();
				auto& rb2d = entity.GetComponent<Rigidbody2DComponentLegacy>();

				// b2Body* body = (b2Body*)rb2d.RuntimeBody;
				// const auto& position = body->GetPosition();
				// transform.Translation.x = position.x;
				// transform.Translation.y = position.y;
				// transform.Rotation.z = body->GetAngle();
			}
		}

		// Render 2D
		Camera* mainCamera = nullptr;
		glm::mat4 cameraTransform;
		{
			auto view = m_Registry.view<TransformComponentLegacy, CameraComponentLegacy>();
			// for (auto entity : view)
			// {
			// 	auto [transform, camera] = view.get<TransformComponentLegacy, CameraComponentLegacy>(entity);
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
			Renderer2D::BeginScene(*mainCamera, cameraTransform);

			// BEGIN Draw Sprites
			{
				auto group = m_Registry.group<TransformComponentLegacy>(entt::get<SpriteRendererComponentLegacy>);
				for (auto entity : group)
				{
					auto [transform, sprite] = group.get<TransformComponentLegacy, SpriteRendererComponentLegacy>(entity);

					Renderer2D::DrawSprite(transform.GetTransform(), sprite, (int)entity);
				}
			}
			// END Draw Sprites

			// BEGIN Draw Circles
			{
				auto view = m_Registry.view<TransformComponentLegacy, CircleRendererComponentLegacy>();
				// for (auto entity : view)
				// {
				// 	auto [transform, circle] = view.get<TransformComponentLegacy, CircleRendererComponentLegacy>(entity);
				// 
				// 	H2M::Renderer2D::DrawCircle(transform.GetTransform(), circle.Color, circle.Thickness, circle.Fade, (int)entity);
				// }
			}
			// END Draw Circles

			Renderer2D::EndScene();
		}
	}

	void SceneLegacy::OnUpdateEditor(Timestep ts, EditorCameraLegacy& camera)
	{
		Renderer2D::BeginScene(camera);

		// BEGIN Draw Sprites
		{
			auto group = m_Registry.group<TransformComponentLegacy>(entt::get<SpriteRendererComponentLegacy>);
			for (auto entity : group)
			{
				auto [transform, sprite] = group.get<TransformComponentLegacy, SpriteRendererComponentLegacy>(entity);

				Renderer2D::DrawSprite(transform.GetTransform(), sprite, (int)entity);
			}
		}
		// END Draw Sprites

		// BEGIN Draw Circles
		{
			auto view = m_Registry.view<TransformComponentLegacy, CircleRendererComponentLegacy>();
			// for (auto entity : view)
			// {
			// 	auto [transform, circle] = view.get<TransformComponentLegacy, CircleRendererComponentLegacy>(entity);
			// 
			// 	H2M::Renderer2D::DrawCircle(transform.GetTransform(), circle.Color, circle.Thickness, circle.Fade, (int)entity);
			// }
		}
		// END Draw Circles

		Renderer2D::EndScene();
	}

	void SceneLegacy::OnViewportResize(uint32_t width, uint32_t height)
	{
		SetViewportSize(width, height);

		// Resize our non-FixedAspectRatio cameras
		auto view = m_Registry.view<CameraComponentLegacy>();
		for (auto entity : view)
		{
			auto& cameraComponent = view.get<CameraComponentLegacy>(entity);
			if (!cameraComponent.FixedAspectRatio) {
				cameraComponent.Camera.SetViewportSize((float)width, (float)height);
			}
		}
	}

	EntityLegacy SceneLegacy::GetPrimaryCameraEntity()
	{
		auto view = m_Registry.view<CameraComponentLegacy>();
		for (auto entity : view)
		{
			const auto& camera = view.get<CameraComponentLegacy>(entity);
			if (camera.Primary)
				return EntityLegacy{ entity, this };
		}
		return {};
	}

	void SceneLegacy::OnRenderRuntime(Ref<SceneRendererLegacy> renderer, Timestep ts)
	{
		/////////////////////////////////////////////////////////////////////
		// RENDER 3D SCENE
		/////////////////////////////////////////////////////////////////////

		EntityLegacy cameraEntity = GetMainCameraEntity();
		if (!cameraEntity) return;

		// Process camera entity
		glm::mat4 cameraViewMatrix = glm::inverse(cameraEntity.GetComponent<TransformComponentLegacy>().Transform);
		MORAVA_CORE_ASSERT(cameraEntity, "Scene does not contain any cameras!");
		SceneCamera& camera = cameraEntity.GetComponent<CameraComponentLegacy>();
		camera.SetViewportSize((float)m_ViewportWidth, (float)m_ViewportHeight);

		// Process lights
		{
			m_LightEnvironment = LightEnvironmentLegacy();
			auto lights = m_Registry.group<DirectionalLightComponentLegacy>(entt::get<TransformComponentLegacy>);
			uint32_t directionalLightIndex = 0;
			for (auto entity : lights)
			{
				auto [transformComponent, lightComponent] = lights.get<TransformComponentLegacy, DirectionalLightComponentLegacy>(entity);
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
			m_Environment = Environment();
			auto lights = m_Registry.group<SkyLightComponentLegacy>(entt::get<TransformComponentLegacy>);
			for (auto entity : lights)
			{
				auto [transformComponent, skyLightComponent] = lights.get<TransformComponentLegacy, SkyLightComponentLegacy>(entity);
				m_Environment = skyLightComponent.SceneEnvironment;
				SetSkybox(m_Environment.RadianceMap);
			}
		}
	}

	void SceneLegacy::OnRenderEditor(Ref<SceneRendererLegacy>, Timestep ts, const EditorCameraLegacy& editorCamera)
	{
		/////////////////////////////////////////////////////////////////////
		// RENDER 3D SCENE
		/////////////////////////////////////////////////////////////////////

#if defined(GRAPHICS_API_VULKAN)
		if (RendererAPI::Current() == RendererAPIType::Vulkan)
		{
			m_SkyboxMaterial->Set("u_Uniforms.TextureLod", m_SkyboxLod);

			auto group = m_Registry.group<MeshComponentLegacy>(entt::get<TransformComponentLegacy>);
			SceneRendererVulkanLegacy::BeginScene(this, { editorCamera, editorCamera.GetViewMatrix() });
			for (auto entity : group)
			{
				auto [meshComponent, transformComponent] = group.get<MeshComponentLegacy, TransformComponentLegacy>(entity);
				if (meshComponent.Mesh)
				{
					meshComponent.Mesh->OnUpdate(ts);

					// TODO: Should we render (logically)

					if (m_SelectedEntity == entity)
					{
						SceneRendererVulkanLegacy::SubmitSelectedMesh(meshComponent, transformComponent);
					}
					else {
						SceneRendererVulkanLegacy::SubmitMesh(meshComponent, transformComponent);
					}
				}
			}
			SceneRendererVulkanLegacy::EndScene();
		}
		else
#endif
		{
			// Process lights
			{
				m_LightEnvironment = LightEnvironmentLegacy();
				auto lights = m_Registry.group<DirectionalLightComponentLegacy>(entt::get<TransformComponentLegacy>);
				uint32_t directionalLightIndex = 0;
				for (auto entity : lights)
				{
					auto [transformComponent, lightComponent] = lights.get<TransformComponentLegacy, DirectionalLightComponentLegacy>(entity);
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
				m_Environment = Environment();
				auto lights = m_Registry.group<SkyLightComponentLegacy>(entt::get<TransformComponentLegacy>);
				for (auto entity : lights)
				{
					auto [transformComponent, skyLightComponent] = lights.get<TransformComponentLegacy, SkyLightComponentLegacy>(entity);
					m_Environment = skyLightComponent.SceneEnvironment;
					SetSkybox(m_Environment.RadianceMap);
				}
			}

			// Meshes are not submitted to SceneRendererLegacy here: it is not initialized for OpenGL
			// (SceneRendererLegacy::Init() is disabled), and OpenGL scenes draw their meshes with their own
			// renderer (e.g. EnvMapSceneRendererLegacy). Before May 2026 this submission only ran for Vulkan.
		}
	}

	void SceneLegacy::SetEnvironment(const Environment& environment)
	{
		m_Environment = environment;
		SetSkybox(environment.RadianceMap);
	}

	void SceneLegacy::SetSkybox(const Ref<TextureCube>& skybox)
	{
		m_SkyboxTexture = skybox;

		if (m_ShaderSkybox != nullptr)
		{
			m_ShaderSkybox->SetInt("u_Texture", skybox.Raw()->GetID());
		}

		m_SkyboxMaterial->Set("u_Texture", skybox);
	}

	EntityLegacy SceneLegacy::GetMainCameraEntity()
	{
		auto view = m_Registry.view<CameraComponentLegacy>();
		for (auto entity : view)
		{
			auto& comp = view.get<CameraComponentLegacy>(entity);
			if (comp.Primary)
			{
				return { entity, this };
			}
		}
		return {};
	}

	EntityLegacy SceneLegacy::FindEntityByUUID(UUIDLegacy id)
	{
		auto view = m_Registry.view<IDComponentLegacy>();
		for (auto entity : view)
		{
			auto& idComponent = m_Registry.get<IDComponentLegacy>(entity);
			if (idComponent.ID == id)
				return EntityLegacy(entity, this);
		}

		return EntityLegacy{};
	}

	void SceneLegacy::ConvertToLocalSpace(EntityLegacy entity)
	{
		EntityLegacy parent = FindEntityByUUID(entity.GetParentUUID());

		if (!parent)
			return;

		auto& transform = entity.Transform();
		glm::mat4 parentTransform = GetWorldSpaceTransformMatrix(parent);

		glm::mat4 localTransform = glm::inverse(parentTransform) * transform.GetTransform();
		Math::DecomposeTransform(localTransform, transform.Translation, transform.Rotation, transform.Scale);
	}

	void SceneLegacy::ConvertToWorldSpace(EntityLegacy entity)
	{
		EntityLegacy parent = FindEntityByUUID(entity.GetParentUUID());

		if (!parent)
			return;

		glm::mat4 transform = GetTransformRelativeToParent(entity);
		auto& entityTransform = entity.Transform();
		Math::DecomposeTransform(transform, entityTransform.Translation, entityTransform.Rotation, entityTransform.Scale);
	}

	glm::mat4 SceneLegacy::GetTransformRelativeToParent(EntityLegacy entity)
	{
		glm::mat4 transform(1.0f);

		EntityLegacy parent = FindEntityByUUID(entity.GetParentUUID());
		if (parent)
			transform = GetTransformRelativeToParent(parent);

		return transform * entity.Transform().GetTransform();
	}

	glm::mat4 SceneLegacy::GetWorldSpaceTransformMatrix(EntityLegacy entity)
	{
		glm::mat4 transform = entity.Transform().GetTransform();

		while (EntityLegacy parent = FindEntityByUUID(entity.GetParentUUID()))
		{
			transform = parent.Transform().GetTransform() * transform;
			entity = parent;
		}

		return transform;
	}

	// TODO: Definitely cache this at some point
	TransformComponentLegacy SceneLegacy::GetWorldSpaceTransform(EntityLegacy entity)
	{
		glm::mat4 transform = GetWorldSpaceTransformMatrix(entity);
		TransformComponentLegacy transformComponent;

		Math::DecomposeTransform(transform, transformComponent.Translation, transformComponent.Rotation, transformComponent.Scale);

		glm::quat rotationQuat = glm::quat(transformComponent.Rotation);
		transformComponent.Up = glm::normalize(glm::rotate(rotationQuat, glm::vec3(0.0f, 1.0f, 0.0f)));
		transformComponent.Right = glm::normalize(glm::rotate(rotationQuat, glm::vec3(1.0f, 0.0f, 0.0f)));
		transformComponent.Forward = glm::normalize(glm::rotate(rotationQuat, glm::vec3(0.0f, 0.0f, -1.0f)));

		return transformComponent;
	}

	void SceneLegacy::ParentEntity(EntityLegacy entity, EntityLegacy parent)
	{
		if (parent.IsDescendantOf(entity))
		{
			UnparentEntity(parent);

			EntityLegacy newParent = FindEntityByUUID(entity.GetParentUUID());
			if (newParent)
			{
				UnparentEntity(entity);
				ParentEntity(parent, newParent);
			}
		}
		else
		{
			EntityLegacy previousParent = FindEntityByUUID(entity.GetParentUUID());

			if (previousParent)
				UnparentEntity(entity);
		}

		entity.SetParentUUID(parent.GetUUID());
		parent.Children().push_back(entity.GetUUID());

		ConvertToLocalSpace(entity);
	}

	void SceneLegacy::UnparentEntity(EntityLegacy entity, bool convertToWorldSpace)
	{
		EntityLegacy parent = FindEntityByUUID(entity.GetParentUUID());
		if (!parent)
			return;

		auto& parentChildren = parent.Children();
		parentChildren.erase(std::remove(parentChildren.begin(), parentChildren.end(), entity.GetUUID()), parentChildren.end());

		if (convertToWorldSpace)
			ConvertToWorldSpace(entity);

		entity.SetParentUUID(0);
	}

	void SceneLegacy::OnEntitySelected(EntityLegacy entity)
	{
		// TODO...
	}

	EntityLegacy SceneLegacy::FindEntityByTag(const std::string& tag)
	{
		// TODO: If this becomes used often, consider indexing by tag
		auto view = m_Registry.view<TagComponentLegacy>();
		for (auto entity : view)
		{
			auto& candidate = view.get<TagComponentLegacy>(entity).Tag;
			if (candidate == tag)
			{
				return EntityLegacy(entity, this);
			}
		}

		return EntityLegacy{};
	}

	Ref<SceneLegacy> SceneLegacy::GetScene(UUIDLegacy uuid)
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

	EntityLegacy SceneLegacy::CloneEntity(EntityLegacy entity)
	{
		EntityLegacy entityClone = EntityLegacy(m_Registry.create(), this);

		if (entity.HasComponent<IDComponentLegacy>()) {
			entityClone.AddComponent<IDComponentLegacy>(entity.GetComponent<IDComponentLegacy>());
		}

		if (entity.HasComponent<TagComponentLegacy>()) {
			entityClone.AddComponent<TagComponentLegacy>(entity.GetComponent<TagComponentLegacy>());
		}

		if (entity.HasComponent<RelationshipComponentLegacy>()) {
			entityClone.AddComponent<RelationshipComponentLegacy>(entity.GetComponent<RelationshipComponentLegacy>());
		}

		if (entity.HasComponent<TransformComponentLegacy>()) {
			entityClone.AddComponent<TransformComponentLegacy>(entity.GetComponent<TransformComponentLegacy>());
		}

		if (entity.HasComponent<MeshComponentLegacy>()) {
			entityClone.AddComponent<MeshComponentLegacy>(entity.GetComponent<MeshComponentLegacy>());
		}

		if (entity.HasComponent<CameraComponentLegacy>()) {
			entityClone.AddComponent<CameraComponentLegacy>(entity.GetComponent<CameraComponentLegacy>());
		}

		if (entity.HasComponent<NativeScriptComponentLegacy>()) {
			entityClone.AddComponent<NativeScriptComponentLegacy>(entity.GetComponent<NativeScriptComponentLegacy>());
		}

		if (entity.HasComponent<MaterialComponentLegacy>()) {
			entityClone.AddComponent<MaterialComponentLegacy>(entity.GetComponent<MaterialComponentLegacy>());
		}

		if (entity.HasComponent<DirectionalLightComponentLegacy>()) {
			entityClone.AddComponent<DirectionalLightComponentLegacy>(entity.GetComponent<DirectionalLightComponentLegacy>());
		}

		if (entity.HasComponent<PointLightComponentLegacy>()) {
			entityClone.AddComponent<PointLightComponentLegacy>(entity.GetComponent<PointLightComponentLegacy>());
		}

		if (entity.HasComponent<SpotLightComponentLegacy>()) {
			entityClone.AddComponent<SpotLightComponentLegacy>(entity.GetComponent<SpotLightComponentLegacy>());
		}

		if (entity.HasComponent<SkyLightComponentLegacy>()) {
			entityClone.AddComponent<SkyLightComponentLegacy>(entity.GetComponent<SkyLightComponentLegacy>());
		}

		if (entity.HasComponent<SpriteRendererComponentLegacy>()) {
			entityClone.AddComponent<SpriteRendererComponentLegacy>(entity.GetComponent<SpriteRendererComponentLegacy>());
		}

		if (entity.HasComponent<CircleRendererComponentLegacy>()) {
			entityClone.AddComponent<CircleRendererComponentLegacy>(entity.GetComponent<CircleRendererComponentLegacy>());
		}

		if (entity.HasComponent<Rigidbody2DComponentLegacy>()) {
			entityClone.AddComponent<Rigidbody2DComponentLegacy>(entity.GetComponent<Rigidbody2DComponentLegacy>());
		}

		if (entity.HasComponent<BoxCollider2DComponentLegacy>()) {
			entityClone.AddComponent<BoxCollider2DComponentLegacy>(entity.GetComponent<BoxCollider2DComponentLegacy>());
		}

		if (entity.HasComponent<CircleCollider2DComponentLegacy>()) {
			entityClone.AddComponent<CircleCollider2DComponentLegacy>(entity.GetComponent<CircleCollider2DComponentLegacy>());
		}

		Log::GetLogger()->warn("Method SceneLegacy::CopyEntity implemented poorly [Tag: '{0}']", entity.GetComponent<TagComponentLegacy>().Tag);

		return entityClone;
	}

	void SceneLegacy::OnEvent(Event& e)
	{
	}

	void SceneLegacy::SetViewportSize(uint32_t width, uint32_t height)
	{
		m_ViewportWidth = width;
		m_ViewportHeight = height;
	}

	template<typename T>
	void SceneLegacy::OnComponentAdded(EntityLegacy entity, T& component)
	{
		// static_assert(false);
	}

	template<>
	void SceneLegacy::OnComponentAdded<IDComponentLegacy>(EntityLegacy entity, IDComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<TagComponentLegacy>(EntityLegacy entity, TagComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<TransformComponentLegacy>(EntityLegacy entity, TransformComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<MeshComponentLegacy>(EntityLegacy entity, MeshComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<CameraComponentLegacy>(EntityLegacy entity, CameraComponentLegacy& component)
	{
		component.Camera.SetViewportSize((float)m_ViewportWidth, (float)m_ViewportHeight);
	}

	template<>
	void SceneLegacy::OnComponentAdded<SpriteRendererComponentLegacy>(EntityLegacy entity, SpriteRendererComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<CircleRendererComponentLegacy>(EntityLegacy entity, CircleRendererComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<MaterialComponentLegacy>(EntityLegacy entity, MaterialComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<DirectionalLightComponentLegacy>(EntityLegacy entity, DirectionalLightComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<PointLightComponentLegacy>(EntityLegacy entity, PointLightComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<SpotLightComponentLegacy>(EntityLegacy entity, SpotLightComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<SkyLightComponentLegacy>(EntityLegacy entity, SkyLightComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<Rigidbody2DComponentLegacy>(EntityLegacy entity, Rigidbody2DComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<BoxCollider2DComponentLegacy>(EntityLegacy entity, BoxCollider2DComponentLegacy& component)
	{
	}

	template<>
	void SceneLegacy::OnComponentAdded<CircleCollider2DComponentLegacy>(EntityLegacy entity, CircleCollider2DComponentLegacy& component)
	{
	}
}
