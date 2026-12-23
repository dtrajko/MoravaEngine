#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Renderer/Resources/Camera.h"
#include "Renderer/Resources/Model.h"
#include "Renderer/Resources/RendererAPI.h"

#include "DX11Texture2D.h"
#include "DX11ConstantBuffer.h"
#include "DX11TestLayer.h"


#include "Core/Window.h"
#include "Framebuffer/MoravaFramebuffer.h"


__declspec(align(16))
struct DX11ConstantBufferLayout
{
	glm::mat4 Model          = glm::mat4(1.0f);
	glm::mat4 View           = glm::mat4(1.0f);
	glm::mat4 Projection     = glm::mat4(1.0f);
	glm::vec3 LightDirection = glm::vec3(0.0f);
	glm::vec3 CameraPosition = glm::vec3(0.0f);
	glm::vec3 LightPosition  = glm::vec3(0.0f);
	float LightRadius        = 0;
	uint32_t Time            = 0;
};


class DX11Renderer : public RendererAPI
{
public:
	virtual void Init() override;
	virtual void Shutdown() override;

	virtual void BeginFrame() override;
	virtual void EndFrame() override;

	virtual void BeginRenderPass(const Ref<RenderPass>& renderPass) override;
	virtual void EndRenderPass() override;
	virtual void SubmitFullscreenQuad(Ref<Pipeline> pipeline, Ref<ShaderMaterial> material) override;

	virtual void SetSceneEnvironment(Ref<Environment> environment, Ref<Image2D> shadow) override;

	virtual void RenderMesh(Ref<Pipeline> pipeline, Ref<::Model> mesh, const glm::mat4& transform) override;
	virtual void RenderMeshWithoutMaterial(Ref<Pipeline> pipeline, Ref<::Model> mesh, const glm::mat4& transform) override;
	virtual void RenderQuad(Ref<Pipeline> pipeline, Ref<ShaderMaterial> material, const glm::mat4& transform) override;

	virtual void DrawIndexed(uint32_t indexCount, PrimitiveType type, bool depthTest = true) override;
	virtual void DrawLines(Ref<VertexArray> vertexArray, uint32_t vertexCount) override;

	virtual void SetLineWidth(float width) override;

	virtual std::pair<Ref<TextureCube>, Ref<TextureCube>> CreateEnvironmentMap(const std::string& filepath) override;

	virtual RendererCapabilities GetCapabilities() override;

	static void Update();

	static void Draw(Camera* camera); // TODO: there should be no parameters
	static void OnResize(uint32_t width, uint32_t height);

	static void SubmitMesh(RenderObject renderObject);
	static void RenderMesh(RenderObject renderObject);
	static void RenderMeshDX11(RenderObject renderObject, const std::vector<Ref<DX11Material>>& listMaterials);
	static void RenderMeshesECS(); // the code is taken from SceneRendererOpenGLLegacy::GeometryPass()

	static void RenderImGui();
	static void UpdateImGuizmo();
	static void DrawEntityNode(const std::string name); // similar to SceneHierarchyPanel::DrawEntityNode
	static void DrawComponent(const std::string name); // similar to DrawComponent in SceneHierarchyPanel
	static void ShowExampleAppDockSpace(bool* p_open); // ImGui docking
	// from EditorLayerLegacy, previously in SceneHazelEnvMap
	static void SetupRenderFramebuffer();
	static void ResizeViewport(glm::vec2 viewportPanelSize, Ref<MoravaFramebuffer> renderFramebuffer);
	static void DisplaySubmeshMaterialSelector(bool* p_open);

	static void SelectEntity(EntityLegacy e);
	static void OnEntityDeleted(EntityLegacy e);

	static uint32_t GetViewportWidth();
	static uint32_t GetViewportHeight();

	// DirectX 11 drawing methods (moved from DX11Context)
	static void ClearRenderTargetColorSwapChain(float red, float green, float blue, float alpha);
	static void ClearRenderTargetColor(Ref<DX11Texture2D> renderTarget, float red, float green, float blue, float alpha);
	static void ClearDepthStencilSwapChain();
	static void ClearDepthStencil(Ref<DX11Texture2D> depthStencil);

	// this should probably be DX11Framebuffer->Bind()
	static void SetRenderTarget(Ref<DX11Texture2D> renderTarget, Ref<DX11Texture2D> depthStencil);

	static void DrawTriangleList(uint32_t vertexCount, uint32_t startVertexIndex);
	static void DrawIndexedTriangleList(uint32_t indexCount, uint32_t startVertexIndex, uint32_t startIndexLocation);
	static void DrawTriangleStrip(uint32_t vertexCount, uint32_t startVertexIndex);

	// we split DX11Renderer::Draw() to 2 stages
	static void DrawToFramebuffer(Camera* camera);
	static void DrawToScreen(Camera* camera);

	// helper methods
	static void CreateCube();
	static void CreateQuad();

};
