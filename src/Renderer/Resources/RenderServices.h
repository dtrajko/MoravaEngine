/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */
#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "pch.h"

#include "Renderer/Resources/RendererContext.h"
#include "Renderer/Resources/RenderCommandQueue.h"
#include "Renderer/Resources/RendererAPI.h"
#include "Renderer/Resources/RendererCapabilities.h"


namespace H2M
{

	class ShaderLibrary;

	struct RendererConfig
	{
		uint32_t FramesInFlight = 3;

		// "Experimental" features
		bool ComputeEnvironmentMaps = true;

		// Tiering settings
		uint32_t EnvironmentMapResolution = 512; // 1024;
		uint32_t IrradianceMapComputeSamples = 512;
	};

	class RenderServices
	{
	public:
		typedef void(*RenderCommandFn)(void*);

		static Ref<RendererContext> GetContext();

		static void Init();
		static void Shutdown();

		static void BeginFrame();
		static void EndFrame();

		// ~Actual~ Renderer here... TODO: remove confusion later
		static void BeginRenderPass(Ref<RenderPass> renderPass, bool clear = true);
		static void EndRenderPass();
		static void SubmitFullscreenQuad(Ref<Pipeline> pipeline, Ref<ShaderMaterial> material);

		static void SetSceneEnvironment(Ref<Environment> environment, Ref<Image2D> shadow);

		static void RenderMesh(Ref<Pipeline> pipeline, Ref<Model> mesh, const glm::mat4& transform);
		static void RenderMeshWithoutMaterial(Ref<Pipeline> pipeline, Ref<Model> mesh, const glm::mat4& transform);
		static void RenderQuad(Ref<Pipeline> pipeline, Ref<ShaderMaterial> material, const glm::mat4& transform);

		static std::pair<Ref<TextureCube>, Ref<TextureCube>> CreateEnvironmentMap(const std::string& filepath);

		static RendererCapabilities GetCapabilities();

		static void Clear();                                                                   // TODO: to be removed from HazelRenderer
		static void Clear(float r, float g, float b, float a = 1.0f);                          // TODO: to be removed from HazelRenderer
		static void SetClearColor(float r, float g, float b, float a);                         // TODO: to be removed from HazelRenderer
		static void DrawIndexed(uint32_t count, PrimitiveType type, bool depthTest = true); // TODO: to be removed from HazelRenderer
		static void SetLineThickness(float thickness); // For OpenGL                           // TODO: to be removed from HazelRenderer
		static void ClearMagenta();                                                            // TODO: to be removed from HazelRenderer

		static Ref<ShaderLibrary>& GetShaderLibrary();

		template<typename FuncT>
		static void Submit(FuncT&& func)
		{
#if 1
			// dtrajko: call lambda immediately instead of storing it to the render command buffer
			func();
#else
			// dtrajko: disable the following code because render command buffer is still not in use
			auto renderCmd = [](void* ptr) {
				auto pFunc = (FuncT*)ptr;
				(*pFunc)();

				// NOTE: Instead of destroying we could try and enforce all items to be trivally destructible
				// however some items like uniforms which contain std::strings still exist for now
				// static_assert(std::is_trivially_destructible_v<FuncT>, "FuncT must be trivially destructible");
				pFunc->~FuncT();
			};
			auto storageBuffer = GetRenderCommandQueue().Allocate(renderCmd, sizeof(func));
			new (storageBuffer) FuncT(std::forward<FuncT>(func));
#endif
		}

		/*static void* Submit(RenderCommandFn fn, unsigned int size)
		{
			return s_Instance->m_CommandQueue.Allocate(fn, size);
		}*/

		template<typename FuncT>
		static void SubmitResourceFree(FuncT&& func)
		{
			auto renderCmd = [](void* ptr) {
				auto pFunc = (FuncT*)ptr;
				(*pFunc)();

				// NOTE: Instead of destroying we could try and enforce all items to be trivally destructible
				// however some items like uniforms which contain std::strings still exist for now
				// static_assert(std::is_trivially_destructible_v<FuncT>, "FuncT must be trivially destructible");
				pFunc->~FuncT();
			};

			Submit([renderCmd, func]()
			{
				const uint32_t index = RenderServices::GetCurrentFrameIndex();
				auto storageBuffer = GetRenderResourceReleaseQueue(index).Allocate(renderCmd, sizeof(func));
				new (storageBuffer) FuncT(std::forward<FuncT>((FuncT&&)func));
			});
		}

		static void WaitAndRender();

		static void SubmitQuad(Ref<ShaderMaterial> material, const glm::mat4& transform = glm::mat4(1.0f));
		static void SubmitMesh(Ref<Model> mesh, const glm::mat4& transform, Ref<MaterialInstance> overrideMaterial = Ref<MaterialInstance>());
		static void SubmitMeshWithShader(Ref<Model> mesh, const glm::mat4& transform, Ref<Shader> shader);

		static void DrawAABB(Ref<Model> mesh, const glm::mat4& transform, const glm::vec4& color = glm::vec4(1.0f));
		static void DrawAABB(const AABB& aabb, const glm::mat4& transform, const glm::vec4& color = glm::vec4(1.0f));

		static Ref<Texture2D> GetWhiteTexture();
		static Ref<TextureCube> GetBlackCubeTexture();
		static Ref<Environment> GetEmptyEnvironment();

		static void RegisterShaderDependency(Ref<Shader> shader, Ref<Pipeline> pipeline);
		static void RegisterShaderDependency(Ref<Shader> shader, Ref<ShaderMaterial> material);
		static void OnShaderReloaded(size_t hash);

		static uint32_t GetCurrentFrameIndex();

		static RendererConfig& GetConfig();

		static RenderCommandQueue& GetRenderResourceReleaseQueue(uint32_t index);

		static RendererAPI* GetRendererAPI();

	private:
		static RenderCommandQueue& GetRenderCommandQueue();

	};

	namespace Utils {

		inline void DumpGPUInfo()
		{
			auto caps = RenderServices::GetCapabilities();
			Log::GetLogger()->trace("GPU Info:");
			Log::GetLogger()->trace("  Vendor: {0}", caps.Vendor);
			Log::GetLogger()->trace("  Device: {0}", caps.Device);
			Log::GetLogger()->trace("  Version: {0}", caps.Version);
		}
	}

}
