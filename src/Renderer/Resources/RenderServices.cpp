/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "RenderServices.h"
#include "Core/EnginePaths.h"

#include "Core/Assertions.h"
#include "Renderer/Resources/Renderer2D.h"
#include "Legacy/Renderer/SceneRendererLegacy.h"

#include "Core/Application.h"
#include "Legacy/Renderer/RendererBasic.h"
#include "RHI/RHIDevice.h"


static std::unordered_map<size_t, Ref<Pipeline>> s_PipelineCache;

static RendererAPI* s_RendererAPI = nullptr;

struct ShaderDependencies
{
	std::vector<Ref<Pipeline>> Pipelines;
	std::vector<Ref<ShaderMaterial>> Materials;
};
static std::unordered_map<size_t, ShaderDependencies> s_ShaderDependencies;

void RenderServices::RegisterShaderDependency(Ref<Shader> shader, Ref<Pipeline> pipeline)
{
	s_ShaderDependencies[shader->GetHash()].Pipelines.push_back(pipeline);
}

void RenderServices::RegisterShaderDependency(Ref<Shader> shader, Ref<ShaderMaterial> material)
{
	s_ShaderDependencies[shader->GetHash()].Materials.push_back(material);
}

void RenderServices::OnShaderReloaded(size_t hash)
{
	if (s_ShaderDependencies.find(hash) != s_ShaderDependencies.end())
	{
		auto& dependencies = s_ShaderDependencies.at(hash);
		for (auto& pipeline : dependencies.Pipelines)
		{
			pipeline->Invalidate();
		}

		for (auto& material : dependencies.Materials)
		{
			material->Invalidate();
		}
	}
}

void RendererAPI::SetAPI(RendererAPIType api)
{
	// TODO: make sure this is called at a valid time
	s_CurrentRendererAPI = api;
}

struct RendererData
{
	RendererConfig Config;

	Ref<RenderPass> m_ActiveRenderPass;
	RenderCommandQueue m_CommandQueue;
	Ref<ShaderLibrary> m_ShaderLibrary;

	Ref<VertexBuffer> FullscreenQuadVertexBuffer; // TODO: remove from RenderServices
	Ref<IndexBuffer> FullscreenQuadIndexBuffer;   // TODO: remove from RenderServices
	Ref<Pipeline> FullscreenQuadPipeline;         // TODO: remove from RenderServices
	PipelineSpecification FullscreenQuadPipelineSpec;

	Ref<Texture2D> WhiteTexture;
	Ref<Texture2D> BlackTexture;
	Ref<Texture2D> BRDFLutTexture;
	Ref<TextureCube> BlackCubeTexture;
	Ref<Environment> EmptyEnvironment;
};

static RendererData* s_Data = new RendererData();
static RenderCommandQueue* s_CommandQueue = nullptr;
static RenderCommandQueue s_ResourceFreeQueue[3];

// static std::unordered_map<size_t, Ref<Pipeline>> s_PipelineCache;

// The executable chooses the renderer (ApplicationClient::CreateRendererAPI): the editor's scenes have their own
static RendererAPI* InitRendererAPI()
{
	RendererAPI* rendererAPI = Application::Get()->GetClient()->CreateRendererAPI();
	if (!rendererAPI)
	{
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
	}
	return rendererAPI;
}

void RenderServices::Init()
{
	s_Data = new RendererData();
	s_CommandQueue = new RenderCommandQueue();
	s_RendererAPI = InitRendererAPI();

	s_Data->m_ShaderLibrary = Ref<ShaderLibrary>::Create();

	//...

	// Compute shaders
	if (RendererAPI::Current() == RendererAPIType::Vulkan)
	{
		// RenderServices::GetShaderLibrary()->Load("Resources/Shaders/ClearCubeMap.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/EquirectangularToCubeMap.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/EnvironmentMipFilter.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/EnvironmentIrradiance.glsl");

		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/GpuSpeedTest.glsl"); // (GpuSpeedTest loads it itself: here the editor puts it into the cache)

		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Grid.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/SceneComposite.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ViewportComposite.glsl"); // EditorAppScene: composite with bloom
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Present.glsl");           // EditorAppScene: the composite into the window
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ImGui.glsl");             // the editor's windows drawn through the RHI (WebGPU)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ImGuiDepth.glsl");        // the same: a depth texture in them
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/RenderTextureComposite.glsl"); // EditorAppScene: a texture camera's view, tonemapped
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/AntialiasingSMAAEdges.glsl");   // EditorAppScene: antialiasing of the composite
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/AntialiasingSMAAWeights.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/AntialiasingSMAABlend.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/AntialiasingFXAA.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/AntialiasingTAAResolve.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/AntialiasingTAASharpen.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/UpscaleSpatial.glsl");    // EditorAppScene: the render scale (Upscaler)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/UpscaleSharpen.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/UpscaleSimple.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ViewportOverlay.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/UI.glsl");                // EditorAppScene: the game UI over the composite
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/BloomPass.glsl");         // EditorAppScene: bloom downsample/upsample chain
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/HazelPBR_Static.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/HazelPBR_Anim.glsl"); // skinned meshes (EditorAppScene)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/HazelPBR_Cutout_Static.glsl"); // EditorAppScene: cutout materials without the prepass (the water's reflection)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/HazelPBR_Cutout_Anim.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/HazelPBR_Terrain.glsl"); // EditorAppScene: a terrain's layers (TerrainRenderer)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Glass_Static.glsl"); // EditorAppScene: meshes with a glass material
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/GBufferPrepass_Static.glsl"); // EditorAppScene: the G-buffer prepass
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/GBufferPrepass_Anim.glsl");   // EditorAppScene: the G-buffer prepass (skinned)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/GBufferPrepass_Cutout_Static.glsl"); // EditorAppScene: the prepass of cutout materials
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/GBufferPrepass_Cutout_Anim.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/GBufferPrepass_Terrain.glsl"); // EditorAppScene: the prepass of a terrain
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/HazelPBR_Instanced.glsl");              // EditorAppScene: the foliage's copies
		// EditorAppScene: the depth of each kind, first in the scene pass of a frame without the prepass
		for (const char* shader : { "Static", "Anim", "Instanced", "Cutout_Static", "Cutout_Anim", "Cutout_Instanced" })
		{
			RenderServices::GetShaderLibrary()->Load(std::string(RESOURCE_SHADERS_DIR "/DepthOnly_") + shader + ".glsl");
		}
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/GBufferPrepass_Instanced.glsl");        // EditorAppScene: their prepass
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/GBufferPrepass_Cutout_Instanced.glsl"); // EditorAppScene: the same, cut out (leaves)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Water.glsl");         // EditorAppScene: the water plane
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/WaterFog.glsl");      // EditorAppScene: the water volume (underwater fog)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/WaterCaustics.glsl"); // EditorAppScene: the light the waves focus under the water
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/WaterWireframe.glsl"); // EditorAppScene: the water surface's grid as lines
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Outline.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/EditorOverlay.glsl");      // EditorAppScene: wireframe, bounding boxes, selection mask
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/EditorOverlay_Anim.glsl"); // EditorAppScene: the same for skinned meshes
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/EditorVectors.glsl");      // EditorAppScene: normal, tangent and bitangent lines
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/EditorVectors_Anim.glsl"); // EditorAppScene: the same for skinned meshes
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ShadowDepth.glsl");      // EditorAppScene: shadow map cascades
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ShadowDepth_Anim.glsl"); // EditorAppScene: the same for skinned meshes
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ShadowDepth_Cutout.glsl");      // EditorAppScene: shadows of cutout materials
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ShadowDepth_Cutout_Anim.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ShadowDepth_Instanced.glsl");        // EditorAppScene: the foliage's shadows
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ShadowDepth_Cutout_Instanced.glsl"); // EditorAppScene: the same, cut out (leaves)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ShadowTransmittance.glsl"); // EditorAppScene: light through tinted glass
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ShadowMapView.glsl");    // EditorAppScene: spot / point shadow map viewer
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ProbeEnvFill.glsl");     // EditorAppScene: the probe volume, filled from the environment
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ProbeSpheres.glsl");     // EditorAppScene: the probes shown as balls
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ParticleUpdate.glsl");   // EditorAppScene: the particles moved and aged
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ParticleSpawn.glsl");    // EditorAppScene: an emitter's new particles
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ParticleLight.glsl");    // EditorAppScene: the light each particle gets
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Particles.glsl");        // EditorAppScene: the particles drawn
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Trails.glsl");           // EditorAppScene: the trails' marks (skid marks)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Decals.glsl");           // EditorAppScene: the decals (bullet holes, stains)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/DebugDraw.glsl");        // EditorAppScene: the debug views' drawings in the world (the navmesh)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ProbeCapture_Static.glsl");   // EditorAppScene: the probe update: the meshes into a cube around a probe
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ProbeCapture_Anim.glsl");     // EditorAppScene: the same for skinned meshes
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ProbeResample.glsl");         // EditorAppScene: the probe update: the cubes into the ray buffer
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ProbeBlendIrradiance.glsl");  // EditorAppScene: the probe update: the rays into the irradiance atlas
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ProbeBlendVisibility.glsl");  // EditorAppScene: the probe update: the rays into the visibility atlas
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ProbeBorders.glsl");          // EditorAppScene: the probe update: the border texels of the updated tiles
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ProbeRelocate.glsl");         // EditorAppScene: the probe update: probes moved out of the meshes
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/EyeHistogram.glsl");          // EditorAppScene: the eye adaptation's measurement
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/VolumetricLight.glsl");       // EditorAppScene: volumetric light: the rays through the air
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/VolumetricLightBlur.glsl");   // EditorAppScene: volumetric light: the noise blurred away
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/VolumetricLightBlend.glsl");  // EditorAppScene: volumetric light: added to the scene
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/OcclusionDepth.glsl");        // EditorAppScene: occlusion culling: each block's farthest depth and edges
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/LightGrid.glsl");             // EditorAppScene: the light grid (clustered lighting)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/SSAODepth.glsl");             // EditorAppScene: ambient occlusion: the depth buffer to linear depth
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/SSAODepthMip.glsl");          // EditorAppScene: ambient occlusion: the linear depth's smaller levels
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/SSAOGTAO.glsl");              // EditorAppScene: ambient occlusion: GTAO
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/SSAODenoise.glsl");           // EditorAppScene: ambient occlusion: the blur that keeps edges
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/SSAOUpsample.glsl");          // EditorAppScene: ambient occlusion: to the viewport's size
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/TemporalFilter_R8.glsl");     // EditorAppScene: the temporal filter (one-channel images)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/TemporalFilter_RGBA16F.glsl"); // EditorAppScene: the temporal filter (four-channel float images)
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ReflectionScreenSpace.glsl"); // EditorAppScene: reflections without ray tracing: looked up in the picture
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/ReflectionResolve.glsl");     // EditorAppScene: reflections: to the viewport's size
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Skybox.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Texture.glsl");

		// Renderer2D
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Renderer2D.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Renderer2D_Line.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Renderer2D_Circle.glsl");
		RenderServices::GetShaderLibrary()->Load(RESOURCE_SHADERS_DIR "/Renderer2D_Text.glsl");
	}

	// Compile shaders
	RenderServices::WaitAndRender();
	SceneRendererLegacy::Init();

	std::function<void()> initFunc;

	switch (RendererAPI::Current())
	{
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL:
		// initFunc = OpenGLRenderer::Init;
		break;
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan:
		// initFunc = VulkanRenderer::Init;
		break;
#endif
	default: break;
	}

	// initFunc();

	s_RendererAPI->Init(); // this method is currently OpenGL-specific

	// Create fullscreen quad
	float x = -1;
	float y = -1;
	float width = 2;
	float height = 2;
	struct QuadVertex
	{
		glm::vec3 Position;
		glm::vec2 TexCoord;
	};

	QuadVertex* data = new QuadVertex[4];

	data[0].Position = glm::vec3(x, y, 0.1f);
	data[0].TexCoord = glm::vec2(0, 0);

	data[1].Position = glm::vec3(x + width, y, 0.1f);
	data[1].TexCoord = glm::vec2(1, 0);

	data[2].Position = glm::vec3(x + width, y + height, 0.1f);
	data[2].TexCoord = glm::vec2(1, 1);

	data[3].Position = glm::vec3(x, y + height, 0.1f);
	data[3].TexCoord = glm::vec2(0, 1);

	s_Data->FullscreenQuadVertexBuffer = VertexBuffer::Create(data, 4 * sizeof(QuadVertex));
	uint32_t indices[6] = { 0, 1, 2, 2, 3, 0 };
	s_Data->FullscreenQuadIndexBuffer = IndexBuffer::Create(indices, 6 * sizeof(uint32_t));

	// ...

	uint32_t whiteTextureData = 0xffffffff;
	s_Data->WhiteTexture = Texture2D::Create(ImageFormat::RGBA, 1, 1, &whiteTextureData);

	uint32_t blackTextureData[6] = { 0xff000000, 0xff000000, 0xff000000, 0xff000000, 0xff000000, 0xff000000 };
	s_Data->BlackCubeTexture = TextureCube::Create(ImageFormat::RGBA, 1, 1, &blackTextureData);

	s_Data->EmptyEnvironment = Ref<Environment>::Create(s_Data->BlackCubeTexture, s_Data->BlackCubeTexture);

	//...

}

RendererCapabilities RenderServices::GetCapabilities()
{
	return s_RendererAPI->GetCapabilities();
}

Ref<ShaderLibrary>& RenderServices::GetShaderLibrary()
{
	return s_Data->m_ShaderLibrary;
}

/**** BEGIN to be removed from HazelRenderer ****/
void RenderServices::Clear()
{
	// HazelRenderer::Submit([]() {});
	{
#if defined(GRAPHICS_API_OPENGL)
		RendererAPI::Clear(0.0f, 0.0f, 0.0f, 1.0f);
#endif
	}
}
/**** END to be removed from HazelRenderer ****/

/**** BEGIN to be removed from HazelRenderer ****/
void RenderServices::Clear(float r, float g, float b, float a)
{
	// HazelRenderer::Submit([=]() {});
	{
#if defined(GRAPHICS_API_OPENGL)
		RendererAPI::Clear(r, g, b, a);
#endif
	}
}
/**** END to be removed from HazelRenderer ****/

/**** BEGIN to be removed from HazelRenderer ****/
void RenderServices::ClearMagenta()
{
	Clear(1, 0, 1);
}
/**** END to be removed from HazelRenderer ****/

/**** BEGIN to be removed from HazelRenderer ****/
void RenderServices::SetClearColor(float r, float g, float b, float a)
{
}
/**** END to be removed from HazelRenderer ****/

/**** BEGIN to be removed from HazelRenderer ****/
void RenderServices::DrawIndexed(uint32_t count, PrimitiveType type, bool depthTest)
{
	// HazelRenderer::Submit([=]() {});
	{
		s_RendererAPI->DrawIndexed(count, type, depthTest);
	}
}
/**** END to be removed from HazelRenderer ****/

/**** BEGIN to be removed from HazelRenderer ****/
void RenderServices::SetLineThickness(float thickness)
{
	Log::GetLogger()->warn("HazelRenderer::SetLineThickness({0}): method not implemented!", thickness);

	// HazelRenderer::Submit([=]() {});
	{
#if defined(GRAPHICS_API_OPENGL)
		RendererAPI::SetLineThickness(thickness);
#endif
	}
}
/**** END to be removed from HazelRenderer ****/

void RenderServices::WaitAndRender()
{
	s_Data->m_CommandQueue.Execute();
}

void RenderServices::BeginRenderPass(Ref<RenderPass> renderPass, bool clear)
{
	MORAVA_CORE_ASSERT(renderPass, "Render pass cannot be null!");

	/**** BEGIN the new code ****/
	{
		// s_RendererAPI->BeginRenderPass(renderCommandBuffer, renderPass, explicitClear);
		s_RendererAPI->BeginRenderPass(renderPass);
	}
	/**** END the new code ****/

	/**** BEGIN The obsolete code moved to OpenGLRenderer ****
	{
		// TODO: Convert all of this into a render command buffer
		s_Data->m_ActiveRenderPass = renderPass;

		renderPass->GetSpecification().TargetFramebuffer->Bind();
		if (clear)
		{
			const glm::vec4& clearColor = renderPass->GetSpecification().TargetFramebuffer->GetSpecification().ClearColor;
			// RenderServices::Submit([=]() {});
			{
				RendererAPI::Clear(clearColor.r, clearColor.g, clearColor.b, clearColor.a);
			}
		}
	}
	 **** END The obsolete code moved to OpenGLRenderer ****/
}

void RenderServices::EndRenderPass()
{
	s_RendererAPI->EndRenderPass();

	/**** BEGIN the old version of the method ****

	HZ_CORE_ASSERT(s_Data->m_ActiveRenderPass, "No active render pass! Have you called Renderer::EndRenderPass twice?");
	s_Data->m_ActiveRenderPass->GetSpecification().TargetFramebuffer->Unbind();
	s_Data->m_ActiveRenderPass = nullptr;

	 **** END the old version of the method ****/
}

// Used by OpenGLRenderer
void RenderServices::SetSceneEnvironment(Ref<Environment> environment, Ref<Image2D> shadow)
{
	s_RendererAPI->SetSceneEnvironment(environment, shadow);
}

std::pair<Ref<TextureCube>, Ref<TextureCube>> RenderServices::CreateEnvironmentMap(const std::string& filepath)
{
	return s_RendererAPI->CreateEnvironmentMap(filepath);
}

void RenderServices::SubmitQuad(Ref<ShaderMaterial> material, const glm::mat4& transform)
{
	bool depthTest = true;
	if (material)
	{
		material->Bind();
		depthTest = material->GetFlag(MaterialFlag::DepthTest);

		auto shader = material->GetShader();
		shader->SetUniformBuffer("Transform", &transform, sizeof(glm::mat4));
	}

	s_Data->FullscreenQuadVertexBuffer->Bind();
	s_Data->FullscreenQuadPipeline->Bind();
	s_Data->FullscreenQuadIndexBuffer->Bind();

	DrawIndexed(6, PrimitiveType::Triangles, depthTest);
}

void RenderServices::SubmitFullscreenQuad(Ref<Pipeline> pipeline, Ref<ShaderMaterial> material)
{
	s_RendererAPI->SubmitFullscreenQuad(pipeline, material);

	/**** BEGIN the old version of the method ****

	// Retrieve pipeline from cache
	auto& shader = material->GetShader();
	auto hash = shader->GetHash();
	if (s_PipelineCache.find(hash) == s_PipelineCache.end())
	{
		// Create pipeline
		PipelineSpecification spec = s_Data->FullscreenQuadPipelineSpec;
		spec.Shader = shader;
		spec.DebugName = "Renderer-FullscreenQuad-" + shader->GetName();
		s_PipelineCache[hash] = Pipeline::Create(spec);
	}

	auto& pipelineLocal = s_PipelineCache[hash];

	bool depthTest = true;
	if (material)
	{
		material->Bind();
		depthTest = material->GetFlag(HazelMaterialFlag::DepthTest);
	}

	s_Data->FullscreenQuadVertexBuffer->Bind();
	s_Data->FullscreenQuadPipeline->Bind();
	s_Data->FullscreenQuadIndexBuffer->Bind();

	RenderServices::DrawIndexed(6, PrimitiveType::Triangles, depthTest);

	 **** END the old version of the method ****/
}

void RenderServices::SubmitMesh(Ref<Model> mesh, const glm::mat4& transform, Ref<MaterialInstance> overrideMaterial)
{
	// auto material = overrideMaterial ? overrideMaterial : mesh->GetMaterialInstance();
	// auto shader = material->GetShader();
	// TODO: Sort this out
	mesh->GetVertexBuffer()->Bind();
	mesh->GetPipeline()->Bind();
	mesh->GetIndexBuffer()->Bind();

	auto& materials = mesh->GetMaterials();
	for (Ref<MeshPart> submesh : mesh->GetMeshes())
	{
		// Material
		// The callers pass ShaderMaterial overrides (converted to the parameter type on the way in)
		Ref<ShaderMaterial> material = overrideMaterial ? overrideMaterial.As<ShaderMaterial>() : materials[submesh->MaterialIndex];
		auto shader = material->GetShader();
		material->Bind();

		if (false && mesh->IsAnimated())
		{
			for (size_t i = 0; i < mesh->GetBoneTransforms().size(); i++)
			{
				std::string uniformName = std::string("u_BoneTransforms[") + std::to_string(i) + std::string("]");
				mesh->GetMeshShader()->SetMat4(uniformName, mesh->GetBoneTransforms()[i]);
			}
		}

		auto transformUniform = transform * submesh->Transform;
		shader->SetUniformBuffer("Transform", &transformUniform, sizeof(glm::mat4));

		// RenderServices::Submit([submesh, material]() {});
		{
			if (material->GetFlag(MaterialFlag::DepthTest))
			{
				glEnable(GL_DEPTH_TEST);
			}
			else
			{
				glDisable(GL_DEPTH_TEST);
			}

			glDrawElementsBaseVertex(GL_TRIANGLES, submesh->IndexCount, GL_UNSIGNED_INT, (void*)(sizeof(uint32_t) * submesh->BaseIndex), submesh->BaseVertex);
		}
	}
}

void RenderServices::SubmitMeshWithShader(Ref<Model> mesh, const glm::mat4& transform, Ref<Shader> shader)
{
	mesh->GetVertexBuffer()->Bind();
	mesh->GetPipeline()->Bind();
	mesh->GetIndexBuffer()->Bind();

	for (Ref<MeshPart> submesh : mesh->GetMeshes())
	{
		if (mesh->IsAnimated())
		{
			for (size_t i = 0; i < mesh->GetBoneTransforms().size(); i++)
			{
				std::string uniformName = std::string("u_BoneTransforms[") + std::to_string(i) + std::string("]");
				shader->SetMat4(uniformName, mesh->GetBoneTransforms()[i]);
			}
		}
		shader->SetMat4("u_Transform", transform * submesh->Transform);

		// RenderServices::Submit([submesh]() {});
		glDrawElementsBaseVertex(GL_TRIANGLES, submesh->IndexCount, GL_UNSIGNED_INT, (void*)(sizeof(uint32_t) * submesh->BaseIndex), submesh->BaseVertex);
	}
}

void RenderServices::DrawAABB(Ref<Model> mesh, const glm::mat4& transform, const glm::vec4& color)
{
	for (Ref<MeshPart> submesh : mesh->GetMeshes())
	{
		auto& aabb = submesh->BoundingBox;
		auto aabbTransform = transform * submesh->Transform;
		DrawAABB(aabb, aabbTransform);
	}
}

void RenderServices::DrawAABB(const AABB& aabb, const glm::mat4& transform, const glm::vec4& color /*= glm::vec4(1.0f)*/)
{
	glm::vec4 min = { aabb.Min.x, aabb.Min.y, aabb.Min.z, 1.0f };
	glm::vec4 max = { aabb.Max.x, aabb.Max.y, aabb.Max.z, 1.0f };

	glm::vec4 corners[8] =
	{
		transform * glm::vec4 { aabb.Min.x, aabb.Min.y, aabb.Max.z, 1.0f },
		transform * glm::vec4 { aabb.Min.x, aabb.Max.y, aabb.Max.z, 1.0f },
		transform * glm::vec4 { aabb.Max.x, aabb.Max.y, aabb.Max.z, 1.0f },
		transform * glm::vec4 { aabb.Max.x, aabb.Min.y, aabb.Max.z, 1.0f },

		transform * glm::vec4 { aabb.Min.x, aabb.Min.y, aabb.Min.z, 1.0f },
		transform * glm::vec4 { aabb.Min.x, aabb.Max.y, aabb.Min.z, 1.0f },
		transform * glm::vec4 { aabb.Max.x, aabb.Max.y, aabb.Min.z, 1.0f },
		transform * glm::vec4 { aabb.Max.x, aabb.Min.y, aabb.Min.z, 1.0f }
	};

	for (uint32_t i = 0; i < 4; i++)
	{
		Renderer2D::DrawLine(corners[i], corners[(i + 1) % 4], color);
	}

	for (uint32_t i = 0; i < 4; i++)
	{
		Renderer2D::DrawLine(corners[i + 4], corners[((i + 1) % 4) + 4], color);
	}

	for (uint32_t i = 0; i < 4; i++)
	{
		Renderer2D::DrawLine(corners[i], corners[i + 4], color);
	}
}

RenderCommandQueue& RenderServices::GetRenderCommandQueue()
{
	return s_Data->m_CommandQueue;
}

// ---------------------------------------------------------------

// Used by OpenGLRenderer
Ref<Environment> RenderServices::GetEmptyEnvironment()
{
	// return s_Data->EmptyEnvironment;
	return Ref<Environment>();
}

uint32_t RenderServices::GetCurrentFrameIndex()
{
#if defined(GRAPHICS_API_VULKAN)
	RHI::Swapchain* swapchain = RHI::GetDevice() ? RHI::GetDevice()->GetSwapchain() : nullptr;
	return swapchain ? swapchain->GetCurrentBackBufferIndex() : 0;
#else
	return uint32_t(); // frames in flight are Vulkan's
#endif
}

Ref<RendererContext> RenderServices::GetContext()
{
	return Application::Get()->GetWindow()->GetRenderContext();
}

void RenderServices::Shutdown()
{
	s_ShaderDependencies.clear();
	SceneRendererLegacy::Shutdown();
	s_RendererAPI->Shutdown();
	s_PipelineCache.clear();

	delete s_Data;
	s_Data = nullptr;
	delete s_CommandQueue;
	s_CommandQueue = nullptr;
	Shader::s_AllShaders.clear();
}

#if 0

void RendererLegacy::SubmitFullscreenQuad(Ref<MaterialLegacy> material)
{
	// Retrieve pipeline from cache
	auto& shader = material->GetShader();
	auto hash = shader->GetHash();
	if (s_PipelineCache.find(hash) == s_PipelineCache.end())
	{
		// Create pipeline
		PipelineSpecification spec = s_Data->m_FullscreenQuadPipelineSpec;
		spec.Shader = shader;
		spec.DebugName = "Renderer-FullscreenQuad-" + shader->GetName();
		s_PipelineCache[hash] = Pipeline::Create(spec);
	}

	auto& pipeline = s_PipelineCache[hash];

	bool depthTest = true;
	bool cullFace = true;
	if (material)
	{
		// material->Bind();
		depthTest = material->GetFlag(MaterialFlagLegacy::DepthTest);
		cullFace = !material->GetFlag(MaterialFlagLegacy::TwoSided);
	}

	s_Data->FullscreenQuadVertexBuffer->Bind();
	pipeline->Bind();
	s_Data->FullscreenQuadIndexBuffer->Bind();

	RendererLegacy::DrawIndexed(6, PrimitiveType::Triangles, depthTest);
}

void RenderServices::BeginFrame()
{
	s_RendererAPI->BeginFrame();
}

void RenderServices::EndFrame()
{
	s_RendererAPI->EndFrame();
}

void RenderServices::RenderMeshWithoutMaterial(Ref<Pipeline> pipeline, Ref<Model> mesh, const glm::mat4& transform)
{
	s_RendererAPI->RenderMeshWithoutMaterial(pipeline, mesh, transform);
}

#endif

void RenderServices::RenderMesh(Ref<Pipeline> pipeline, Ref<Model> mesh, const glm::mat4& transform)
{
	s_RendererAPI->RenderMesh(pipeline, mesh, transform);
}

void RenderServices::RenderQuad(Ref<Pipeline> pipeline, Ref<ShaderMaterial> material, const glm::mat4& transform)
{
	s_RendererAPI->RenderQuad(pipeline, material, transform);
}

Ref<Texture2D> RenderServices::GetWhiteTexture()
{
	return s_Data->WhiteTexture;
}

// disabled in some versions of Hazel-dev
Ref<TextureCube> RenderServices::GetBlackCubeTexture()
{
	return s_Data->BlackCubeTexture;
}

RendererAPI* RenderServices::GetRendererAPI()
{
	return s_RendererAPI;
}

RenderCommandQueue& RenderServices::GetRenderResourceReleaseQueue(uint32_t index)
{
	return s_ResourceFreeQueue[index % std::size(s_ResourceFreeQueue)]; // (a window may have more images than there are queues)
}

// disabled in some versions of Hazel-dev
RendererConfig& RenderServices::GetConfig()
{
	static RendererConfig config;
	return config;
}
