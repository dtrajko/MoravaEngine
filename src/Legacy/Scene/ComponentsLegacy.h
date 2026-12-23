/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

/**
 * IDComponentLegacy
 * TagComponentLegacy
 * RelationshipComponentLegacy
 * TransformComponentLegacy
 * MeshComponentLegacy
 * CameraComponentLegacy
 * NativeScriptComponentLegacy
 * MaterialComponentLegacy
 * DirectionalLightComponentLegacy
 * PointLightComponentLegacy
 * SpotLightComponentLegacy
 * SkyLightComponentLegacy
 * SpriteRendererComponentLegacy
 * CircleRendererComponentLegacy
 * Rigidbody2DComponentLegacy
 * BoxCollider2DComponentLegacy
 * CircleCollider2DComponentLegacy
 */

#pragma once

#include "Renderer/Resources/Camera.h"
#include "Renderer/Resources/Model.h"
#include "Renderer/Resources/SceneEnvironment.h"
#include "Scene/SceneCamera.h"

#include "EnvMap/PBRMaterialLegacy.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>


namespace H2M
{
	class Model;
	class SceneCamera;

	struct IDComponentLegacy
	{
		UUIDLegacy ID = 0;
	};

	struct TagComponentLegacy
	{
		std::string Tag;

		TagComponentLegacy() = default;

		TagComponentLegacy(const TagComponentLegacy&) = default;
		TagComponentLegacy(std::string tag)
			: Tag(tag) {};

		operator std::string& () { return Tag; };
		operator const std::string& () const { return Tag; };
	};

	struct RelationshipComponentLegacy
	{
		UUIDLegacy ParentHandle = 0;
		std::vector<UUIDLegacy> Children;

		RelationshipComponentLegacy() = default;
		RelationshipComponentLegacy(const RelationshipComponentLegacy& other) = default;
		RelationshipComponentLegacy(UUIDLegacy parent)
			: ParentHandle(parent) {}
	};

	struct TransformComponentLegacy
	{
		glm::mat4 Transform;

		glm::vec3 Translation = { 0.0f, 0.0f, 0.0f };
		glm::vec3 Rotation = { 0.0f, 0.0f, 0.0f };
		glm::vec3 Scale = { 1.0f, 1.0f, 1.0f };

		glm::vec3 Up = { 0.0f, 1.0f, 0.0f };
		glm::vec3 Right = { 1.0f, 0.0f, 0.0f };
		glm::vec3 Forward = { 0.0f, 0.0f, -1.0f };

		TransformComponentLegacy() = default;
		TransformComponentLegacy(const TransformComponentLegacy&) = default;
		TransformComponentLegacy(const glm::vec3& translation)
			: Translation(translation), Transform(glm::mat4(1.0f)) {}
		TransformComponentLegacy(const glm::mat4& transform)
			: Transform(transform) {}

		operator glm::mat4& () { CalculateTransform();  return Transform; }
		operator const glm::mat4& () { CalculateTransform(); return Transform; }
		glm::mat4 GetTransform() { CalculateTransform(); return Transform; }

		glm::mat4 CalculateTransform()
		{
			glm::mat4 rotation = glm::toMat4(glm::quat(Rotation));
			Transform = glm::translate(glm::mat4(1.0f), Translation) *
				rotation *
				glm::scale(glm::mat4(1.0f), Scale);
			return Transform;
		}
	};

	struct MeshComponentLegacy
	{
		std::string FilePath = "";

		bool CastShadows = true;    // MeshRenderer property in Unity
		bool ReceiveShadows = true; // MeshRenderer property in Unity

		Ref<Model> Mesh;

		MeshComponentLegacy() = default;
		MeshComponentLegacy(const MeshComponentLegacy& other) = default;
		MeshComponentLegacy(const Ref<Model>& mesh)
			: Mesh(mesh) {}

		operator Ref<Model>() { return Mesh; }
	};

	struct CameraComponentLegacy
	{
		H2M::Camera Camera;
		bool Primary = true; // TODO: think about moving to Scene
		bool FixedAspectRatio = false;

		CameraComponentLegacy() = default;
		CameraComponentLegacy(const CameraComponentLegacy& other) = default;

		CameraComponentLegacy(H2M::Camera camera)
			: Camera(camera) {};

		operator H2M::Camera& () { return Camera; }
		operator const H2M::Camera& () const { return Camera; }

		operator SceneCamera& () { return (SceneCamera&)Camera; }
		operator const SceneCamera& () const { return (SceneCamera&)Camera; }
	};

	// Forward declaration
	class ScriptableEntityLegacy;

	struct NativeScriptComponentLegacy
	{
		ScriptableEntityLegacy* Instance = nullptr;

		ScriptableEntityLegacy* (*InstantiateScript)();
		void (*DestroyScript)(NativeScriptComponentLegacy*);

		template<typename T>
		void Bind()
		{
			InstantiateScript = []() { return static_cast<ScriptableEntityLegacy*>(new T()); };
			// Deleted as T: ScriptableEntityLegacy is only declared here, and T is the type it was created as
			DestroyScript = [](NativeScriptComponentLegacy* nsc) { delete static_cast<T*>(nsc->Instance); nsc->Instance = nullptr; };
		}
	};

	struct MaterialComponentLegacy
	{
		Ref<PBRMaterialLegacy> Material = Ref<PBRMaterialLegacy>();

		MaterialComponentLegacy() = default;
		MaterialComponentLegacy(const MaterialComponentLegacy& other) = default;
	};

	struct DirectionalLightComponentLegacy
	{
		glm::vec3 Radiance = { 1.0f, 1.0f, 1.0f };
		float Intensity = 1.0f;
		bool CastShadows = true;
		bool SoftShadows = true;
		float LightSize = 0.5f; // For PCSS
	};

	struct PointLightComponentLegacy
	{
		bool Enabled = true;
		glm::vec3 Color = { 1.0f, 1.0f, 1.0f };
		// glm::vec3 Position = { 0.0f, 0.0f, 0.0f };
		float AmbientIntensity = 2.0f;
		float DiffuseIntensity = 1.0f;
		float Constant = 4.0f;
		float Linear = 2.0f;
		float Exponent = 1.0f;
		float FarPlane = 1000.0f;
	};

	struct SpotLightComponentLegacy
	{
		bool Enabled = true;
		glm::vec3 Color = { 1.0f, 1.0f, 1.0f };
		// glm::vec3 Position = { 0.0f, 0.0f, 0.0f };
		// glm::vec3 Direction = { 0.0f, -1.0f, 0.0f };
		float AmbientIntensity = 2.0f;
		float DiffuseIntensity = 1.0f;
		float Constant = 4.0f;
		float Linear = 2.0f;
		float Exponent = 1.0f;
		float Edge = 0.0f;
		float EdgeProcessed = 0.0f;
		float FarPlane = 1000.0f;
	};

	struct SkyLightComponentLegacy
	{
		Environment SceneEnvironment;
		float Intensity = 1.0f;
		float Angle = 0.0f;
	};

	struct SpriteRendererComponentLegacy
	{
		glm::vec4 Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		Ref<Texture2D> Texture;
		float TilingFactor = 1.0f;

		SpriteRendererComponentLegacy() = default;
		SpriteRendererComponentLegacy(const SpriteRendererComponentLegacy&) = default;
		SpriteRendererComponentLegacy(const glm::vec4& color)
			: Color(color) {};
	};

	struct CircleRendererComponentLegacy
	{
		// Attributes
		glm::vec4 Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		float Thickness = 1.0f;
		float Fade = 0.0f;

		CircleRendererComponentLegacy() = default;
		CircleRendererComponentLegacy(const CircleRendererComponentLegacy&) = default;
	};

	// Physics

	struct Rigidbody2DComponentLegacy
	{
		enum class BodyType { Static = 0, Dynamic, Kinematic };
		BodyType Type = BodyType::Static;
		bool FixedRotation = false;

		// Storage for runtime
		void* RuntimeBody = nullptr;

		Rigidbody2DComponentLegacy() = default;
		Rigidbody2DComponentLegacy(const Rigidbody2DComponentLegacy& other) = default;
	};

	struct BoxCollider2DComponentLegacy
	{
		glm::vec2 Offset = { 0.0f, 0.0f  };
		glm::vec2 Size = { 0.5f, 0.5f };

		// TODO (Yan): move into physics material in the future maybe
		float Density = 1.0f;
		float Friction = 0.2f;
		float Restitution = 0.8f;
		float RestitutionThreshold = 2.0f;

		// Storage for runtime
		void* RuntimeFixture = nullptr;

		BoxCollider2DComponentLegacy() = default;
		BoxCollider2DComponentLegacy(const BoxCollider2DComponentLegacy& other) = default;
	};

	struct CircleCollider2DComponentLegacy
	{
		glm::vec2 Offset = { 0.0f, 0.0f };
		float Radius = 0.5f;

		// TODO (Yan): move into physics material in the future maybe
		float Density = 1.0f;
		float Friction = 0.2f;
		float Restitution = 0.8f;
		float RestitutionThreshold = 2.0f;

		// Storage for runtime
		void* RuntimeFixture = nullptr;

		CircleCollider2DComponentLegacy() = default;
		CircleCollider2DComponentLegacy(const CircleCollider2DComponentLegacy& other) = default;
	};

}
