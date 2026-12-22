/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "H2M/Renderer/SceneRendererLegacy.h"
#include "H2M/Scene/SceneLegacy.h"


namespace H2M
{

	class SceneRendererVulkanH2M : public RefCountedH2M
	{
	public:
		static void Init();
		static void Shutdown();

		static void SetViewportSize(uint32_t width, uint32_t height);

		static void BeginScene(const SceneLegacy* scene, const SceneRendererCameraH2M& camera);
		static void EndScene();

		static void SubmitMesh(MeshComponentH2M meshComponent, TransformComponentH2M transformComponent);
		static void SubmitSelectedMesh(MeshComponentH2M meshComponent, TransformComponentH2M transformComponent);

		static void SubmitMesh(RefH2M<ModelH2M> mesh, const glm::mat4& transform = glm::mat4(1.0f), RefH2M<MaterialH2M> overrideMaterial = RefH2M<MaterialH2M>());
		static void SubmitSelectedMesh(RefH2M<ModelH2M> mesh, const glm::mat4& transform = glm::mat4(1.0f));

		static SceneRendererOptionsH2M& GetOptions();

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
