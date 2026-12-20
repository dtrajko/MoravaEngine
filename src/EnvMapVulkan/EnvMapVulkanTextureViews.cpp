#include "EnvMapVulkanTextureViews.h"

#include "RHI/Vulkan/VulkanRHI.h"

#include "H2M/Platform/Vulkan/VulkanAllocatorH2M.h"
#include "H2M/Platform/Vulkan/VulkanContextH2M.h"
#include "H2M/Platform/Vulkan/VulkanFramebufferH2M.h"
#include "H2M/Platform/Vulkan/VulkanIndexBufferH2M.h"
#include "H2M/Platform/Vulkan/VulkanPipelineH2M.h"
#include "H2M/Platform/Vulkan/VulkanTextureH2M.h"
#include "H2M/Platform/Vulkan/VulkanVertexBufferH2M.h"
#include "H2M/Renderer/FramebufferH2M.h"
#include "H2M/Renderer/PipelineH2M.h"
#include "H2M/Renderer/RenderPassH2M.h"
#include "H2M/Renderer/RendererH2M.h"

#include "Camera/Camera.h"
#include "Core/Log.h"
#include "EnvMapVulkanProfiler.h"
#include "EnvMapVulkanScene.h"
#include "EnvMapVulkanSceneData.h"
#include "EnvMapVulkanWater.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>


static constexpr uint32_t FrameSet = 0; // the PBR shaders' per-frame set

// A uniform buffer of the given size (an RHI constant buffer: VulkanShaderH2M::CreateUniformBuffer), written at once
static void CreateUniformBuffer(H2M::VulkanShaderH2M::UniformBufferH2M& buffer, uint32_t size)
{
	H2M::VulkanShaderH2M::CreateUniformBuffer(buffer, size, "Texture view uniforms");
}

static void WriteUniformBuffer(const H2M::VulkanShaderH2M::UniformBufferH2M& buffer, const void* data, uint32_t size)
{
	if (buffer.Mapped)
	{
		std::memcpy(buffer.Mapped, data, std::min(size, buffer.Size));
	}
}

// (Freed after the frames in flight that may read it)
static void DestroyUniformBuffer(H2M::VulkanShaderH2M::UniformBufferH2M& buffer)
{
	buffer = H2M::VulkanShaderH2M::UniformBufferH2M();
}

static VkImageMemoryBarrier ImageBarrier(VkImage image, uint32_t baseMip, uint32_t mipCount, VkImageLayout oldLayout, VkImageLayout newLayout,
	VkAccessFlags srcAccess, VkAccessFlags dstAccess)
{
	VkImageMemoryBarrier barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	barrier.srcAccessMask = srcAccess;
	barrier.dstAccessMask = dstAccess;
	barrier.oldLayout = oldLayout;
	barrier.newLayout = newLayout;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image;
	barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, baseMip, mipCount, 0, 1 };
	return barrier;
}

static H2M::RefH2M<H2M::VulkanShaderH2M> GetShader(const char* name)
{
	return H2M::RendererH2M::GetShaderLibrary()->Get(name).As<H2M::VulkanShaderH2M>();
}

static H2M::RefH2M<H2M::FramebufferH2M> CreateFramebuffer(H2M::ImageFormatH2M colorFormat, uint32_t width, uint32_t height, const char* name)
{
	H2M::FramebufferSpecificationH2M spec;
	// The scene's: as the main view's framebuffer (a compatible render pass for the mesh and skybox pipelines)
	spec.Attachments = { colorFormat, H2M::ImageFormatH2M::Depth };
	spec.Width = width;
	spec.Height = height;
	spec.CopySource = true; // copied into the render texture
	spec.DebugName = name;
	return H2M::FramebufferH2M::Create(spec);
}

static constexpr uint32_t CompositeConstantsSize = 16; // RenderTextureComposite.glsl's Uniforms: exposure, hue preservation

void EnvMapVulkanTextureViews::Create(EnvMapVulkanAntialiasing* antialiasing)
{
	m_Antialiasing = antialiasing;

	// The composite's pass, for every view's composite target (a pipeline for each format, made the first time)
	RHI::BindingLayoutDesc layoutDesc;
	layoutDesc.Visibility = RHI::ShaderType::Fragment;
	layoutDesc.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, CompositeConstantsSize) };
	EnvMapVulkanRHI::AddSamplers(layoutDesc, { EnvMapVulkanRHI::SharedSampler::LinearClamp });
	m_CompositePass.Create("RenderTextureComposite", { layoutDesc }, EnvMapVulkanRHI::QuadRenderState());
}

void EnvMapVulkanTextureViews::Destroy()
{
	for (auto& [entity, view] : m_Views)
	{
		DestroyView(view);
	}
	m_Views.clear();
	m_CompositePass.Destroy();
}

void EnvMapVulkanTextureViews::CreateView(View& view, const FrameInputs& inputs)
{
	// Set 0: the PBR shaders' per-frame layout. Camera and SceneData are the view's own; no ambient occlusion and no
	// ray-traced reflections (those images belong to the main view's pixels); the rest is copied from the main set (Update)
	H2M::RefH2M<H2M::VulkanShaderH2M> pbrShader = GetShader("HazelPBR_Static");
	H2M::RefH2M<H2M::VulkanShaderH2M> skyboxShader = GetShader("Skybox");
	// The Shadows block (binding 7, 704 bytes) of a camera without shadows: zeros (u_ShadowsEnabled 0, no local shadow maps)
	static constexpr uint32_t ShadowsBlockSize = 704;
	CreateUniformBuffer(view.NoShadowsBuffer, ShadowsBlockSize);
	const std::array<uint8_t, ShadowsBlockSize> zeros = {};
	WriteUniformBuffer(view.NoShadowsBuffer, zeros.data(), ShadowsBlockSize);
	for (View::Slot& slot : view.Slots)
	{
		slot.FrameSet = pbrShader->CreateDescriptorSets(FrameSet);
		CreateUniformBuffer(slot.CameraBuffer, 2 * sizeof(glm::mat4)); // the Camera block: view-projection, previous view-projection
		CreateUniformBuffer(slot.SceneDataBuffer, sizeof(EnvMapVulkanSceneDataGPU));
		std::array<VkWriteDescriptorSet, 4> writes;
		const char* names[4] = { "Camera", "SceneData", "u_AOImage", "u_ReflectionImage" };
		for (size_t i = 0; i < writes.size(); i++)
		{
			writes[i] = *pbrShader->GetDescriptorSet(names[i], FrameSet);
			writes[i].dstSet = slot.FrameSet.DescriptorSets[0];
			writes[i].descriptorCount = 1;
		}
		writes[0].pBufferInfo = &slot.CameraBuffer.Descriptor;
		writes[1].pBufferInfo = &slot.SceneDataBuffer.Descriptor;
		writes[2].pImageInfo = &inputs.WhiteAmbientOcclusion;
		writes[3].pImageInfo = &inputs.NoReflections;
		vkUpdateDescriptorSets(H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice(), (uint32_t)writes.size(), writes.data(), 0, nullptr);

		// The skybox's set: its own camera (the skybox shader's buffer is the main view's); the cube map is written in Update
		slot.SkyboxSet = skyboxShader->CreateDescriptorSets();
		CreateUniformBuffer(slot.SkyboxCameraBuffer, 2 * sizeof(glm::mat4)); // view-projection, its inverse
		VkWriteDescriptorSet skyboxWrite = *skyboxShader->GetDescriptorSet("Camera");
		skyboxWrite.dstSet = slot.SkyboxSet.DescriptorSets[0];
		skyboxWrite.descriptorCount = 1;
		skyboxWrite.pBufferInfo = &slot.SkyboxCameraBuffer.Descriptor;
		vkUpdateDescriptorSets(H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice(), 1, &skyboxWrite, 0, nullptr);
		slot.SkyboxEnvironmentVersion = 0;
	}
}

void EnvMapVulkanTextureViews::ResizeView(View& view, uint32_t width, uint32_t height)
{
	if (view.SceneFramebuffer)
	{
		view.SceneFramebuffer->Resize(width, height); // waits for the device
		view.CompositeFramebuffer->Resize(width, height);
	}
	else
	{
		view.SceneFramebuffer = CreateFramebuffer(H2M::ImageFormatH2M::RGBA16F, width, height, "TextureView");
		view.CompositeFramebuffer = CreateFramebuffer(H2M::ImageFormatH2M::RGBA, width, height, "TextureViewComposite");
		view.Glass = std::make_unique<EnvMapVulkanGlass>();
		view.Glass->Create(view.SceneFramebuffer);
	}
	view.Glass->Resize(width, height);
	view.Width = width;
	view.Height = height;
	view.Draw.SceneFramebuffer = view.SceneFramebuffer;
	view.Draw.Glass = view.Glass.get();

	// The composite reads the scene framebuffer's new image
	RHI::BindingSetDesc compositeDesc;
	compositeDesc.Bindings = { RHI::BindingSetItem::Texture(0, view.SceneFramebuffer.As<H2M::VulkanFramebufferH2M>()->GetColorTexture()),
		RHI::BindingSetItem::DrawConstants(0, CompositeConstantsSize) };
	EnvMapVulkanRHI::AddSamplers(compositeDesc, { EnvMapVulkanRHI::SharedSampler::LinearClamp });
	view.CompositeSet = m_CompositePass.CreateBindingSet(compositeDesc);
}

void EnvMapVulkanTextureViews::DestroyView(View& view)
{
	for (View::Slot& slot : view.Slots)
	{
		DestroyUniformBuffer(slot.CameraBuffer);
		DestroyUniformBuffer(slot.SceneDataBuffer);
		DestroyUniformBuffer(slot.SkyboxCameraBuffer);
		slot.FrameSet = H2M::VulkanShaderH2M::ShaderMaterialDescriptorSet();
		slot.SkyboxSet = H2M::VulkanShaderH2M::ShaderMaterialDescriptorSet();
	}
	DestroyUniformBuffer(view.NoShadowsBuffer);
	view.CompositeSet = nullptr;
	if (view.Glass)
	{
		view.Glass->Destroy();
		view.Glass.reset();
	}
	view.Draw = ViewDraw();
	m_Antialiasing->Release(view.AntialiasingTarget);
	view.SceneFramebuffer = {};
	view.CompositeFramebuffer = {};
	view.RenderTexture = nullptr;
}

void EnvMapVulkanTextureViews::Update(const EnvMapVulkanScene& scene, const FrameInputs& inputs)
{
	m_Exposure = inputs.Exposure;
	m_HuePreservation = inputs.HuePreservation;
	m_ActiveViews = 0;
	for (auto& [entity, view] : m_Views)
	{
		view.Active = false;
	}

	scene.Each<CameraComponent>([&](EnvMapVulkanEntityID entity, const CameraComponent& lens)
	{
		if (lens.Target.empty())
		{
			return;
		}
		auto [it, created] = m_Views.try_emplace(entity);
		View& view = it->second;
		if (created)
		{
			CreateView(view, inputs);
			view.Stagger = m_ViewsCreated++;
		}
		if (created || view.TargetFile != lens.Target)
		{
			// Loaded once per file: a file that can't be read is reported once, not every frame
			view.TargetFile = lens.Target;
			view.RenderTexture = EnvMapVulkanRenderTexture::Get(lens.Target);
		}
		view.Enabled = lens.Enabled;
		if (!view.RenderTexture || !view.RenderTexture->GetTexture())
		{
			return;
		}
		if (!lens.Enabled)
		{
			view.FramesUntilDraw = 0; // its texture keeps the last picture; enabled again, it draws at once
			return;
		}
		const RenderTextureSettings& settings = view.RenderTexture->GetSettings();
		if (settings.Width != view.Width || settings.Height != view.Height)
		{
			ResizeView(view, settings.Width, settings.Height);
			view.FramesUntilDraw = 0; // a new texture: its picture at once
		}
		// Not TAA: a texture view has no G-buffer and no history
		view.Antialiasing = settings.Format == RenderTextureFormat::Color && lens.Antialiasing != AntialiasingMode::TAA ? lens.Antialiasing : AntialiasingMode::Off;
		m_Antialiasing->Prepare(view.AntialiasingTarget, view.Antialiasing, view.Width, view.Height);

		// Every DrawEvery frames (the texture keeps its picture in between). A new view draws at once; after that the views
		// made together are spread over the frames, so they don't all draw in the same one
		const uint32_t drawEvery = std::max(lens.DrawEvery, 1u);
		view.FramesUntilDraw = std::min(view.FramesUntilDraw, 2 * (drawEvery - 1)); // Draw Every made smaller: no long wait
		if (view.FramesUntilDraw > 0)
		{
			view.FramesUntilDraw--;
			return;
		}
		view.FramesUntilDraw = (drawEvery - 1) + (view.Drawn ? 0 : view.Stagger % drawEvery);
		view.Drawn = true;
		View::Slot& slot = view.Slots[inputs.FrameSlot % view.Slots.size()];
		view.Draw.FrameSet = slot.FrameSet.DescriptorSets[0];
		view.Draw.SkyboxSet = slot.SkyboxSet.DescriptorSets[0];

		// The camera as the game camera is placed (PlaceGameCamera), with the texture's aspect ratio
		Camera camera;
		EnvMapVulkanSceneData::PlaceGameCamera(camera, scene, entity);
		camera.SetViewportSize((float)view.Width, (float)view.Height);
		// Vulkan's depth range, 0 to 1: the camera's own projection is OpenGL's (-1 to 1), whose nearer half Vulkan clips
		// away, so it would draw nothing nearer than 2 near far / (near + far): near 0.05, far 1000 draws from 0.1 m, but
		// a map's camera high above the level with its near clip at a floor's cut (Shooter 3.4: 150 m, far 180) from 200 m,
		// nothing. The views unproject their depth with the inverse view-projection (the glass), so either range works there
		const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(camera.GetPerspectiveVerticalFOV()), (float)view.Width / (float)view.Height,
			camera.GetPerspectiveNearClip(), camera.GetPerspectiveFarClip());
		view.Draw.ViewProjection = projection * camera.GetViewMatrix();
		view.Draw.Position = camera.GetPosition();
		view.Draw.CutTerrain = lens.CutTerrain;

		// The view writes no motion: its previous view-projection is this frame's
		const glm::mat4 cameraMatrices[2] = { view.Draw.ViewProjection, view.Draw.ViewProjection };
		WriteUniformBuffer(slot.CameraBuffer, cameraMatrices, sizeof(cameraMatrices));
		const glm::mat4 skyboxMatrices[2] = { view.Draw.ViewProjection, glm::inverse(view.Draw.ViewProjection) };
		WriteUniformBuffer(slot.SkyboxCameraBuffer, skyboxMatrices, sizeof(skyboxMatrices));
		EnvMapVulkanSceneDataGPU sceneData;
		sceneData.CameraPosition = view.Draw.Position;
		sceneData.EnvMapRotation = inputs.EnvMapRotation;
		sceneData.DisplayTone = glm::vec4(inputs.Exposure, inputs.HuePreservation, 0.0f, 0.0f); // its composite's (a Color texture)
		sceneData.HazeParams = inputs.HazeParams;
		if (!lens.Haze)
		{
			sceneData.HazeParams.x = 0.0f; // (its density: none, Include/Haze.glslh)
		}
		if (inputs.Water)
		{
			FillWaterSceneData(*inputs.Water, view.Draw.Position, inputs.SunDirection, sceneData);
		}
		WriteUniformBuffer(slot.SceneDataBuffer, &sceneData, sizeof(sceneData));

		// The rest of set 0 as in the main per-frame set (environment maps, BRDF LUT, lights, shadows, caustics: bindings 2
		// to 10, the probe volume: 11 to 14, and the material buffer: 17), as the water's reflection does
		const uint32_t copiedBindings[] = { 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 17, 22, 23, 24, 25, 26, 27, 28 }; // 22 to 27: tinted glass, 28: the light grid (unused here: LightGridParams.w is 0)
		std::array<VkCopyDescriptorSet, 21> copies;
		for (uint32_t i = 0; i < (uint32_t)copies.size(); i++)
		{
			VkCopyDescriptorSet& copy = copies[i];
			copy = {};
			copy.sType = VK_STRUCTURE_TYPE_COPY_DESCRIPTOR_SET;
			copy.srcSet = inputs.MainFrameSet;
			copy.srcBinding = copiedBindings[i];
			copy.dstSet = slot.FrameSet.DescriptorSets[0];
			copy.dstBinding = copiedBindings[i];
			copy.descriptorCount = 1;
		}
		vkUpdateDescriptorSets(H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice(), 0, nullptr, (uint32_t)copies.size(), copies.data());
		if (!lens.Shadows)
		{
			// The Shadows block of zeros in place of the main view's (after the copies: a write in the same call goes first)
			VkWriteDescriptorSet write = *GetShader("HazelPBR_Static")->GetDescriptorSet("Shadows", FrameSet);
			write.dstSet = slot.FrameSet.DescriptorSets[0];
			write.descriptorCount = 1;
			write.pBufferInfo = &view.NoShadowsBuffer.Descriptor;
			vkUpdateDescriptorSets(H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice(), 1, &write, 0, nullptr);
		}

		// The skybox's cube map, when the environment has new cube maps
		if (slot.SkyboxEnvironmentVersion != inputs.EnvironmentVersion)
		{
			VkWriteDescriptorSet write = *GetShader("Skybox")->GetDescriptorSet("u_Texture");
			write.dstSet = slot.SkyboxSet.DescriptorSets[0];
			write.descriptorCount = 1;
			write.pImageInfo = &inputs.SkyboxCube;
			vkUpdateDescriptorSets(H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice(), 1, &write, 0, nullptr);
			slot.SkyboxEnvironmentVersion = inputs.EnvironmentVersion;
		}

		view.Active = true;
		m_ActiveViews++;
	});

	// The views of cameras that are gone (deleted, or without a target now)
	for (auto it = m_Views.begin(); it != m_Views.end();)
	{
		const CameraComponent* lens = scene.TryGet<CameraComponent>(it->first);
		if (!lens || lens->Target.empty())
		{
			vkDeviceWaitIdle(H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice());
			DestroyView(it->second);
			it = m_Views.erase(it);
		}
		else
		{
			++it;
		}
	}
}

std::vector<EnvMapVulkanEntityID> EnvMapVulkanTextureViews::GetCameras() const
{
	std::vector<EnvMapVulkanEntityID> cameras;
	for (const auto& [entity, view] : m_Views)
	{
		if (view.RenderTexture && view.Drawn && view.Enabled)
		{
			cameras.push_back(entity);
		}
	}
	return cameras;
}

std::string EnvMapVulkanTextureViews::GetCameraLabel(EnvMapVulkanEntityID camera)
{
	const std::string id = std::to_string(camera);
	return "Camera #" + (id.size() > 6 ? id.substr(id.size() - 6) : id);
}

void EnvMapVulkanTextureViews::Record(RHI::CommandList* commandList, const std::function<void(VkCommandBuffer, const ViewDraw&)>& drawScene)
{
	VkCommandBuffer commandBuffer = RHI::Vulkan::GetVkCommandBuffer(commandList); // (the scene's Vulkan passes, the copy, the profiler)
	for (auto& [entity, view] : m_Views)
	{
		if (!view.Active)
		{
			continue;
		}

		// Each camera's own scope in the profiler (inside the renderer's Render Textures): its time in the debug overlay
		EnvMapVulkanProfiler::Scope cameraScope(commandBuffer, GetCameraLabel(entity), "One camera that draws into a render texture "
			"(the last digits of its entity ID): its view, composite and copy into the texture.");

		// The scene: cleared to black (the skybox covers what no mesh does)
		H2M::RefH2M<H2M::VulkanFramebufferH2M> framebuffer = view.SceneFramebuffer.As<H2M::VulkanFramebufferH2M>();
		VkClearValue clearValues[2];
		clearValues[0].color = { { 0.0f, 0.0f, 0.0f, 1.0f } };
		clearValues[1].depthStencil = { 1.0f, 0 };
		VkRenderPassBeginInfo beginInfo = {};
		beginInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
		beginInfo.renderPass = framebuffer->GetRenderPass();
		beginInfo.framebuffer = framebuffer->GetVulkanFramebuffer();
		beginInfo.renderArea.extent = { view.Width, view.Height };
		beginInfo.clearValueCount = 2;
		beginInfo.pClearValues = clearValues;
		vkCmdBeginRenderPass(commandBuffer, &beginInfo, VK_SUBPASS_CONTENTS_INLINE);
		EnvMapVulkanProfiler::CountRenderPass(view.Width, view.Height);
		const VkViewport viewport = { 0.0f, 0.0f, (float)view.Width, (float)view.Height, 0.0f, 1.0f };
		vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
		const VkRect2D scissor = { { 0, 0 }, { view.Width, view.Height } };
		vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
		view.Draw.BeginInfo = &beginInfo;
		view.Draw.Viewport = viewport;
		view.Draw.Scissor = scissor;
		drawScene(commandBuffer, view.Draw);
		view.Draw.BeginInfo = nullptr;
		vkCmdEndRenderPass(commandBuffer); // leaves the color image in SHADER_READ_ONLY (the continue render pass too)

		// A Color texture: exposed and tonemapped into the composite framebuffer, through the RHI (R2.3b)
		if (view.RenderTexture->GetSettings().Format == RenderTextureFormat::Color)
		{
			RHI::Texture* sceneColor = framebuffer->GetColorTexture();
			RHI::Texture* pictureColor = view.CompositeFramebuffer.As<H2M::VulkanFramebufferH2M>()->GetColorTexture();
			const bool antialiased = view.Antialiasing != AntialiasingMode::Off && view.AntialiasingTarget.Input;
			RHI::Texture* target = antialiased ? view.AntialiasingTarget.Input.Get() : pictureColor;
			RHI::GraphicsPipeline* pipeline = m_CompositePass.GetPipeline(target->GetDesc().Format);
			// The scene as its render pass leaves it; the picture as the last copy left it (cleared: only the copy waited for)
			commandList->BeginTrackingTextureState(sceneColor, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
			commandList->BeginTrackingTextureState(pictureColor, RHI::AllSubresources, RHI::ResourceStates::CopySource);
			commandList->SetResourceStatesForBindingSet(view.CompositeSet.Get());
			commandList->CommitBarriers();

			EnvMapVulkanRHI::BeginRenderPass(commandList, target, RHI::LoadOp::Clear, RHI::Color(0.0f, 0.0f, 0.0f, 0.0f), nullptr, "Texture view composite");
			EnvMapVulkanProfiler::CountRenderPass(view.Width, view.Height);
			const float uniforms[4] = { m_Exposure, m_HuePreservation, 0.0f, 0.0f };
			EnvMapVulkanRHI::DrawQuad(commandList, pipeline, { view.CompositeSet.Get() }, view.Width, view.Height, uniforms, sizeof(uniforms));
			EnvMapVulkanProfiler::CountDraw(2);
			commandList->EndRenderPass();
			if (antialiased)
			{
				commandList->SetTextureState(target, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
				commandList->CommitBarriers();
				m_Antialiasing->RecordPrepasses(commandList, view.AntialiasingTarget, view.Antialiasing);
				m_Antialiasing->PrepareResolve(commandList, view.AntialiasingTarget, view.Antialiasing);
				EnvMapVulkanRHI::BeginRenderPass(commandList, pictureColor, RHI::LoadOp::Clear, RHI::Color(0.0f, 0.0f, 0.0f, 0.0f), nullptr, "Texture view antialiasing");
				EnvMapVulkanProfiler::CountRenderPass(view.Width, view.Height);
				m_Antialiasing->RecordResolve(commandList, view.AntialiasingTarget, view.Antialiasing, pictureColor->GetDesc().Format, view.Width, view.Height);
				commandList->EndRenderPass();
			}
			// SHADER_READ_ONLY, as RecordCopy expects its source
			commandList->SetTextureState(pictureColor, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
			commandList->CommitBarriers();
		}

		RecordCopy(commandBuffer, view);
	}
}

// The view's picture into the render texture's first mip level, then the smaller levels made from it again (as
// VulkanTexture2D_H2M::GenerateMips does): what showed the texture before reads it again from the fragment and compute
// shaders (the materials, ray tracing, the UI)
void EnvMapVulkanTextureViews::RecordCopy(VkCommandBuffer commandBuffer, View& view)
{
	H2M::RefH2M<H2M::VulkanTexture2D_H2M> texture = view.RenderTexture->GetTexture().As<H2M::VulkanTexture2D_H2M>();
	const VkImage image = texture->GetVulkanImage();
	const uint32_t mipCount = std::max(texture->GetMipLevelCount(), 1u);
	const bool color = view.RenderTexture->GetSettings().Format == RenderTextureFormat::Color;
	const VkImage source = (color ? view.CompositeFramebuffer : view.SceneFramebuffer).As<H2M::VulkanFramebufferH2M>()->GetColorVulkanImage();

	// The source from its render pass (SHADER_READ_ONLY), the texture from what read it (every level SHADER_READ_ONLY)
	const VkImageMemoryBarrier toTransfer[2] = {
		ImageBarrier(source, 0, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT),
		ImageBarrier(image, 0, mipCount, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT) };
	vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
		VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2, toTransfer);

	if (color)
	{
		// Gamma encoded 8-bit values into the sRGB texture as they are: sampled, they are decoded to linear light
		VkImageCopy region = {};
		region.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		region.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		region.extent = { view.Width, view.Height, 1 };
		vkCmdCopyImage(commandBuffer, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
	}
	else
	{
		// Half floats into the texture's floats: a blit converts them (the same size: nothing is filtered)
		VkImageBlit region = {};
		region.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		region.srcOffsets[1] = { (int32_t)view.Width, (int32_t)view.Height, 1 };
		region.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		region.dstOffsets[1] = { (int32_t)view.Width, (int32_t)view.Height, 1 };
		vkCmdBlitImage(commandBuffer, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, VK_FILTER_NEAREST);
	}

	// Each smaller level from the one before it
	for (uint32_t level = 1; level < mipCount; level++)
	{
		const VkImageMemoryBarrier previous = ImageBarrier(image, level - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
		vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &previous);
		VkImageBlit region = {};
		region.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1 };
		region.srcOffsets[1] = { (int32_t)std::max(view.Width >> (level - 1), 1u), (int32_t)std::max(view.Height >> (level - 1), 1u), 1 };
		region.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1 };
		region.dstOffsets[1] = { (int32_t)std::max(view.Width >> level, 1u), (int32_t)std::max(view.Height >> level, 1u), 1 };
		vkCmdBlitImage(commandBuffer, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, VK_FILTER_LINEAR);
	}

	// Every level back to SHADER_READ_ONLY: the last from TRANSFER_DST, the others from TRANSFER_SRC
	std::vector<VkImageMemoryBarrier> toRead;
	if (mipCount > 1)
	{
		toRead.push_back(ImageBarrier(image, 0, mipCount - 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT));
	}
	toRead.push_back(ImageBarrier(image, mipCount - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT));
	vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
		0, 0, nullptr, 0, nullptr, (uint32_t)toRead.size(), toRead.data());
}
