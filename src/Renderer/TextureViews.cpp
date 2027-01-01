#include "TextureViews.h"


#include "Camera/FlyCamera.h"
#include "Core/Log.h"
#include "Profiler.h"
#include "Scene/Scene.h"
#include "Scene/SceneData.h"
#include "Shadows.h"
#include "Upload.h"
#include "Water.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>


// A constant buffer of the given size, written at once (a buffer per frame slot: the slot's last frame is done with it)
static void CreateUniformBuffer(PassHelpers::MappedConstantBuffer& buffer, uint32_t size)
{
	buffer = PassHelpers::MappedConstantBuffer::Create(size, "Texture view uniforms");
}

static void WriteUniformBuffer(const PassHelpers::MappedConstantBuffer& buffer, const void* data, uint32_t size)
{
	buffer.WriteMapped(data, size);
}

// (Freed after the frames in flight that may read it)
static void DestroyUniformBuffer(PassHelpers::MappedConstantBuffer& buffer)
{
	buffer = PassHelpers::MappedConstantBuffer();
}

// RenderTextureComposite.glsl's Uniforms: exposure, hue preservation, pass-through (an HDR texture: the light as it is)
static constexpr uint32_t CompositeConstantsSize = 16;

void TextureViews::Create(Antialiasing* antialiasing)
{
	m_Antialiasing = antialiasing;

	// The composite's pass, for every view's composite target (a pipeline for each format, made the first time)
	RHI::BindingLayoutDesc layoutDesc;
	layoutDesc.Visibility = RHI::ShaderType::Fragment;
	layoutDesc.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, CompositeConstantsSize) };
	PassHelpers::AddSamplers(layoutDesc, { PassHelpers::SharedSampler::LinearClamp });
	m_CompositePass.Create("RenderTextureComposite", { layoutDesc }, PassHelpers::QuadRenderState());
}

void TextureViews::Destroy()
{
	for (auto& [entity, view] : m_Views)
	{
		DestroyView(view);
	}
	m_Views.clear();
	m_CompositePass.Destroy();
}

void TextureViews::CreateView(View& view)
{
	// Set 0: the frame set (Bindings). Camera and SceneData are the view's own; no ambient occlusion and no
	// ray-traced reflections (those images belong to the main view's pixels); the rest as in the main set (Update)
	// The Shadows block (binding 7) of a camera without shadows: zeros (u_ShadowsEnabled 0, no local shadow maps)
	CreateUniformBuffer(view.NoShadowsBuffer, ShadowsUBSize);
	const std::array<uint8_t, ShadowsUBSize> zeros = {};
	WriteUniformBuffer(view.NoShadowsBuffer, zeros.data(), ShadowsUBSize);
	for (View::Slot& slot : view.Slots)
	{
		CreateUniformBuffer(slot.CameraBuffer, sizeof(Bindings::CameraBlock));
		// The skybox's own camera (the skybox shader's buffer is the main view's); its set: Update
		CreateUniformBuffer(slot.SceneDataBuffer, sizeof(SceneDataGPU));
		CreateUniformBuffer(slot.SkyboxCameraBuffer, 2 * sizeof(glm::mat4)); // view-projection, its inverse
	}
}

// A view's scene pass at a share of its texture's size
static uint32_t ScaleSize(uint32_t size, float scale)
{
	return std::max((uint32_t)std::lround((float)size * scale), 1u);
}

void TextureViews::ResizeView(View& view, uint32_t width, uint32_t height, float scale, RenderTextureFormat format, const RHI::FramebufferInfo& sceneTarget)
{
	view.SceneWidth = ScaleSize(width, scale);
	view.SceneHeight = ScaleSize(height, scale);
	// The old textures are freed after the frames in flight that use them
	RHI::Device* device = RHI::GetDevice();
	RHI::TextureDesc desc;
	desc.Width = view.SceneWidth;
	desc.Height = view.SceneHeight;
	desc.IsRenderTarget = true;
	// The scene's color: sampled by the composite between command lists
	desc.Format = sceneTarget.ColorFormats.empty() ? RHI::Format::RGBA16_FLOAT : sceneTarget.ColorFormats[0];
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = "Texture view";
	view.SceneColor = device->CreateTexture(desc);
	// The picture, in the texture's format (copied into it bit for bit)
	desc.Format = format == RenderTextureFormat::HDR ? RHI::Format::RGBA32_FLOAT : RHI::Format::RGBA8_UNORM;
	desc.Width = width;
	desc.Height = height;
	desc.DebugName = "Texture view picture";
	view.Picture = device->CreateTexture(desc);
	Upload::InitializeTextures({ view.SceneColor.Get(), view.Picture.Get() });
	// The depth: only its scene pass's (cleared there)
	desc.Width = view.SceneWidth;
	desc.Height = view.SceneHeight;
	desc.Format = sceneTarget.DepthFormat;
	desc.InitialState = RHI::ResourceStates::Unknown;
	desc.KeepInitialState = false;
	desc.DebugName = "Texture view depth";
	view.SceneDepth = device->CreateTexture(desc);

	if (!view.Glass)
	{
		view.Glass = std::make_unique<Glass>();
		view.Glass->Create(sceneTarget, view.SceneWidth, view.SceneHeight);
	}
	view.Glass->Resize(view.SceneWidth, view.SceneHeight);
	view.Width = width;
	view.Height = height;
	view.Format = format;
	view.Draw.Color = view.SceneColor.Get();
	view.Draw.Depth = view.SceneDepth.Get();
	view.Draw.Glass = view.Glass.get();

	// The composite reads the new scene color
	RHI::BindingSetDesc compositeDesc;
	compositeDesc.Bindings = { RHI::BindingSetItem::Texture(0, view.SceneColor.Get()), RHI::BindingSetItem::DrawConstants(0, CompositeConstantsSize) };
	PassHelpers::AddSamplers(compositeDesc, { PassHelpers::SharedSampler::LinearClamp });
	view.CompositeSet = m_CompositePass.CreateBindingSet(compositeDesc);
}

void TextureViews::DestroyView(View& view)
{
	// (the RHI's textures and sets, and the buffers, are freed after the frames in flight that use them)
	for (View::Slot& slot : view.Slots)
	{
		DestroyUniformBuffer(slot.CameraBuffer);
		DestroyUniformBuffer(slot.SceneDataBuffer);
		DestroyUniformBuffer(slot.SkyboxCameraBuffer);
		slot.FrameSet.Reset();
		slot.SkyboxSet = nullptr;
		slot.SkyboxSetCube = nullptr;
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
	view.SceneColor = view.SceneDepth = view.Picture = nullptr;
	view.RenderTexture = nullptr;
}

void TextureViews::Update(const Scene& scene, const FrameInputs& inputs)
{
	m_Exposure = inputs.Exposure;
	m_HuePreservation = inputs.HuePreservation;
	m_ActiveViews = 0;
	for (auto& [entity, view] : m_Views)
	{
		view.Active = false;
	}

	scene.Each<CameraComponent>([&](EntityID entity, const CameraComponent& lens)
	{
		if (lens.Target.empty())
		{
			return;
		}
		auto [it, created] = m_Views.try_emplace(entity);
		View& view = it->second;
		if (created)
		{
			CreateView(view);
			view.Stagger = m_ViewsCreated++;
		}
		if (created || view.TargetFile != lens.Target)
		{
			// Loaded once per file: a file that can't be read is reported once, not every frame
			view.TargetFile = lens.Target;
			view.RenderTexture = RenderTexture::Get(lens.Target);
		}
		view.Enabled = lens.Enabled;
		if (!view.RenderTexture || !view.RenderTexture->GetTexture() || !inputs.SceneTarget)
		{
			return;
		}
		if (!lens.Enabled)
		{
			view.FramesUntilDraw = 0; // its texture keeps the last picture; enabled again, it draws at once
			return;
		}
		const RenderTextureSettings& settings = view.RenderTexture->GetSettings();
		if (settings.Width != view.Width || settings.Height != view.Height || settings.Format != view.Format || !view.SceneColor ||
			ScaleSize(settings.Width, inputs.Scale) != view.SceneWidth || ScaleSize(settings.Height, inputs.Scale) != view.SceneHeight)
		{
			ResizeView(view, settings.Width, settings.Height, inputs.Scale, settings.Format, *inputs.SceneTarget);
			view.FramesUntilDraw = 0; // a new texture: its picture at once
		}
		// Not TAA: a texture view has no G-buffer and no history
		view.Antialiasing = settings.Format == RenderTextureFormat::Color && lens.Antialiasing != AntialiasingMode::TAA ? lens.Antialiasing : AntialiasingMode::Off;
		m_Antialiasing->Prepare(view.AntialiasingTarget, view.Antialiasing, view.Width, view.Height);

		// Every DrawEvery frames (the texture keeps its picture in between). A new view draws at once; after that the views
		// made together are spread over the frames, so they don't all draw in the same one
		const uint32_t drawEvery = std::max({ lens.DrawEvery, inputs.Interval, 1u });
		view.FramesUntilDraw = std::min(view.FramesUntilDraw, 2 * (drawEvery - 1)); // Draw Every made smaller: no long wait
		if (view.FramesUntilDraw > 0)
		{
			view.FramesUntilDraw--;
			return;
		}
		view.FramesUntilDraw = (drawEvery - 1) + (view.Drawn ? 0 : view.Stagger % drawEvery);
		view.Drawn = true;
		View::Slot& slot = view.Slots[inputs.FrameSlot % view.Slots.size()];

		// The camera as the game camera is placed (PlaceGameCamera), with the texture's aspect ratio
		FlyCamera camera;
		SceneData::PlaceGameCamera(camera, scene, entity);
		camera.SetViewportSize((float)view.Width, (float)view.Height);
		// Vulkan's depth range, 0 to 1: the camera's own projection is OpenGL's (-1 to 1), whose nearer half Vulkan clips
		// away, so it would draw nothing nearer than 2 near far / (near + far): near 0.05, far 1000 draws from 0.1 m, but
		// a map's camera high above the level with its near clip at a floor's cut (Shooter 3.4: 150 m, far 180) only from
		// 164 m. The views unproject their depth with the inverse view-projection (the glass), so either range works there
		const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(camera.GetPerspectiveVerticalFOV()), (float)view.Width / (float)view.Height,
			camera.GetPerspectiveNearClip(), camera.GetPerspectiveFarClip());
		view.Draw.ViewProjection = projection * camera.GetViewMatrix();
		view.Draw.Position = camera.GetPosition();
		view.Draw.CutTerrain = lens.CutTerrain;

		const Bindings::CameraBlock cameraBlock = Bindings::CameraBlock::OfView(view.Draw.ViewProjection, view.Draw.Position);
		WriteUniformBuffer(slot.CameraBuffer, &cameraBlock, sizeof(cameraBlock));
		const glm::mat4 skyboxMatrices[2] = { view.Draw.ViewProjection, glm::inverse(view.Draw.ViewProjection) };
		WriteUniformBuffer(slot.SkyboxCameraBuffer, skyboxMatrices, sizeof(skyboxMatrices));
		SceneDataGPU sceneData;
		sceneData.CameraPosition = view.Draw.Position;
		sceneData.EnvMapRotation = inputs.EnvMapRotation;
		sceneData.DisplayTone = glm::vec4(inputs.Exposure, inputs.HuePreservation, 0.0f, inputs.SimpleLighting ? 1.0f : 0.0f); // its composite's (a Color texture)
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

		// The rest of set 0 as in the main per-frame set, as the water's reflection does (the light grid, 28, stays the main
		// view's: unused here, LightGridParams.w is 0). Made again only when that changed
		if (inputs.MainFrame)
		{
			Bindings::FrameContents frame = *inputs.MainFrame;
			frame.Set(Bindings::Camera, slot.CameraBuffer.Handle.Get());
			frame.Set(Bindings::SceneData, slot.SceneDataBuffer.Handle.Get());
			frame.Set(Bindings::AmbientOcclusion, inputs.WhiteAmbientOcclusion);
			frame.Set(Bindings::Reflections, inputs.NoReflections);
			if (!lens.Shadows)
			{
				frame.Set(Bindings::Shadows, view.NoShadowsBuffer.Handle.Get()); // a Shadows block of zeros
			}
			slot.FrameSet.Update(frame);
		}
		view.Draw.FrameSet = slot.FrameSet.Get();

		// The skybox's set: its camera and the environment's cube (made again when the environment has a new one)
		if ((!slot.SkyboxSet || slot.SkyboxSetCube != inputs.SkyboxCube) && inputs.CreateSkyboxSet)
		{
			slot.SkyboxSet = inputs.CreateSkyboxSet(slot.SkyboxCameraBuffer.Handle.Get());
			slot.SkyboxSetCube = inputs.SkyboxCube;
		}
		view.Draw.SkyboxSet = slot.SkyboxSet.Get();

		view.Active = true;
		m_ActiveViews++;
	});

	// The views of cameras that are gone (deleted, or without a target now)
	for (auto it = m_Views.begin(); it != m_Views.end();)
	{
		const CameraComponent* lens = scene.TryGet<CameraComponent>(it->first);
		if (!lens || lens->Target.empty())
		{
			DestroyView(it->second);
			it = m_Views.erase(it);
		}
		else
		{
			++it;
		}
	}
}

std::vector<EntityID> TextureViews::GetCameras() const
{
	std::vector<EntityID> cameras;
	for (const auto& [entity, view] : m_Views)
	{
		if (view.RenderTexture && view.Drawn && view.Enabled)
		{
			cameras.push_back(entity);
		}
	}
	return cameras;
}

std::string TextureViews::GetCameraLabel(EntityID camera)
{
	const std::string id = std::to_string(camera);
	return "Camera #" + (id.size() > 6 ? id.substr(id.size() - 6) : id);
}

void TextureViews::Record(RHI::CommandList* commandList, const std::function<void(RHI::CommandList*, const ViewDraw&)>& drawScene)
{
	for (auto& [entity, view] : m_Views)
	{
		if (!view.Active)
		{
			continue;
		}

		// Each camera's own scope in the profiler (inside the renderer's Render Textures): its time in the debug overlay
		Profiler::Scope cameraScope(commandList, GetCameraLabel(entity), "One camera that draws into a render texture "
			"(the last digits of its entity ID): its view, composite and copy into the texture.");

		// The scene: its pass leaves the color sampled
		drawScene(commandList, view.Draw);

		// Into the picture: a Color texture's exposed and tonemapped, an HDR one's light as it is
		const bool color = view.Format == RenderTextureFormat::Color;
		RHI::Texture* picture = view.Picture.Get();
		const bool antialiased = color && view.Antialiasing != AntialiasingMode::Off && view.AntialiasingTarget.Input;
		RHI::Texture* target = antialiased ? view.AntialiasingTarget.Input.Get() : picture;
		RHI::GraphicsPipeline* pipeline = m_CompositePass.GetPipeline(target->GetDesc().Format);
		commandList->SetResourceStatesForBindingSet(view.CompositeSet.Get());
		commandList->CommitBarriers();
		PassHelpers::BeginRenderPass(commandList, target, RHI::LoadOp::Clear, RHI::Color(0.0f, 0.0f, 0.0f, 0.0f), nullptr, "Texture view composite");
		Profiler::CountRenderPass(view.Width, view.Height);
		const float uniforms[4] = { m_Exposure, m_HuePreservation, color ? 0.0f : 1.0f, 0.0f };
		PassHelpers::DrawQuad(commandList, pipeline, { view.CompositeSet.Get() }, view.Width, view.Height, uniforms, sizeof(uniforms));
		Profiler::CountDraw(2);
		commandList->EndRenderPass();
		if (antialiased)
		{
			commandList->SetTextureState(target, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
			commandList->CommitBarriers();
			m_Antialiasing->RecordPrepasses(commandList, view.AntialiasingTarget, view.Antialiasing);
			m_Antialiasing->PrepareResolve(commandList, view.AntialiasingTarget, view.Antialiasing);
			PassHelpers::BeginRenderPass(commandList, picture, RHI::LoadOp::Clear, RHI::Color(0.0f, 0.0f, 0.0f, 0.0f), nullptr, "Texture view antialiasing");
			Profiler::CountRenderPass(view.Width, view.Height);
			m_Antialiasing->RecordResolve(commandList, view.AntialiasingTarget, view.Antialiasing, picture->GetDesc().Format, view.Width, view.Height);
			commandList->EndRenderPass();
		}

		RecordCopy(commandList, view);
	}
}

// The view's picture into the render texture's first mip level, then the smaller levels made from it again: what showed
// the texture before reads it again from the fragment and compute shaders (the materials, ray tracing, the UI). A Color
// picture's gamma encoded 8-bit values go into the sRGB texture as they are (sampled, they are decoded to linear light)
void TextureViews::RecordCopy(RHI::CommandList* commandList, View& view)
{
	RHI::Texture* texture = view.RenderTexture->GetTexture()->GetRHITexture();
	if (!texture)
	{
		return;
	}
	RHI::TextureRegion region;
	region.Width = view.Width;
	region.Height = view.Height;
	region.Depth = 1;
	commandList->CopyTexture(texture, region, view.Picture.Get(), region);
	if (texture->GetDesc().MipLevels > 1)
	{
		commandList->GenerateMips(texture);
	}
	commandList->SetTextureState(texture, RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}
