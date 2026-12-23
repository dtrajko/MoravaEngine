/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Legacy/Renderer/SceneRendererLegacy.h"
#include "Legacy/Scene/SceneLegacy.h"


namespace H2M
{

	class SceneRendererVulkanLegacy : public RefCounted
	{
	public:
		static void Init();
		static void Shutdown();

		static void SetViewportSize(uint32_t width, uint32_t height);

		static void BeginScene(const SceneLegacy* scene, const SceneRendererCamera& camera);
		static void EndScene();

		static void SubmitMesh(MeshComponentLegacy meshComponent, TransformComponentLegacy transformComponent);
		static void SubmitSelectedMesh(MeshComponentLegacy meshComponent, TransformComponentLegacy transformComponent);

		static void SubmitMesh(Ref<Model> mesh, const glm::mat4& transform = glm::mat4(1.0f), Ref<ShaderMaterial> overrideMaterial = Ref<ShaderMaterial>());
		static void SubmitSelectedMesh(Ref<Model> mesh, const glm::mat4& transform = glm::mat4(1.0f));

		static SceneRendererOptionsLegacy& GetOptions();

		// The light of the old Hazel Vulkan test scene (retired with RHI R2.3a: nothing edits it now)
		static glm::vec3& GetLightDirection();
private:
		static void FlushDrawList();
		static void GeometryPass();
		static void CompositePass();
		static void BloomBlurPass();
		static void ShadowMapPass();


	};

}
