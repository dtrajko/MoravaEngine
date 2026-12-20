#include "EnvMapVulkanWater.h"
#include "EnvMapVulkanRHIPass.h"
#include "EnvMapVulkanUpload.h"
#include "Core/EnginePaths.h"

#include "H2M/Platform/Vulkan/VulkanIndexBufferH2M.h"
#include "H2M/Platform/Vulkan/VulkanTextureH2M.h"
#include "H2M/Platform/Vulkan/VulkanVertexBufferH2M.h"
#include "H2M/Renderer/RendererH2M.h"

#include "Core/Log.h"
#include "EnvMapVulkanProfiler.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>


// std140 layout of the WaterSettings uniform block in Water.glsl (set 1, binding 1)
struct WaterSettingsUB
{
	glm::vec4 WaveOffsets;
	glm::vec3 ScatterColor;
	float Roughness;
	float WaveScale1;
	float WaveScale2;
	float WaveStrength;
	float ReflectionStrength;
	glm::vec4 DepthParams;     // depth -> view distance: distance = -y / (depth * z - x); w = the water height
	glm::vec3 Absorption;      // per meter, per color (Beer-Lambert)
	float RefractionStrength;
	float EdgeSoftness;
	float FoamAmount;
	float FoamWidth;
	float PlanarReflection;    // 1: the planar reflection image of this frame is valid
	float ReflectionDistortion;
	float TransparencyFromBelow;
	float WaterRotation;       // radians around Y
	float Padding;
	glm::mat4 InverseViewProjection; // the camera's clip space -> world (the volume pass rebuilds positions from depth)
	glm::vec4 WaterBounds;           // the rectangle: center x, center z, half size x, half size z
	glm::vec4 GerstnerParams;        // x = the number of Gerstner waves
	glm::vec4 GerstnerWaves[8];      // per wave: (direction x, direction z, wave number, amplitude), (phase, steepness, 0, 0)
};
static_assert(sizeof(WaterSettingsUB) == 336, "WaterSettingsUB must match the std140 layout of WaterSettings in Include/WaterSettings.glslh");

// The swell (Gerstner waves): the longest wave goes along WaveDirection; the others are shorter and turned off it, so the
// crests cross and the pattern doesn't repeat visibly. Their heights are in proportion to their lengths (the same
// steepness), together SwellHeight.
static constexpr int SwellWaveCount = 4;
static constexpr float SwellLengths[SwellWaveCount] = { 1.0f, 0.61f, 0.37f, 0.23f }; // of SwellLength
static constexpr float SwellAngles[SwellWaveCount] = { 0.0f, 32.0f, -41.0f, 67.0f }; // degrees off WaveDirection

// The surface's grid: cells per side over the water rectangle (the waves move its vertices)
static constexpr uint32_t WaterGridCells = 256;

static constexpr uint32_t WaterSet = 1; // the water's own descriptor set (set 0 is the per-frame set)


// A uniform buffer of the given size (an RHI constant buffer: VulkanShaderH2M::CreateUniformBuffer), written at once
static void CreateUniformBuffer(H2M::VulkanShaderH2M::UniformBufferH2M& buffer, uint32_t size)
{
	H2M::VulkanShaderH2M::CreateUniformBuffer(buffer, size, "Water reflection uniforms");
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

// Beer-Lambert: Transmittance is left after Clarity meters, so the absorption per meter is -ln(Transmittance) / Clarity
static glm::vec3 GetAbsorption(const EnvMapVulkanWaterSettings& settings)
{
	return -glm::log(glm::clamp(settings.Transmittance, glm::vec3(0.001f), glm::vec3(1.0f))) / std::max(settings.Clarity, 0.01f);
}

static constexpr uint32_t CausticsResolution = 1024; // texels per side of the caustics map
// Grid cells per side over the map (a margin is added around it): a cell is a few texels, so a triangle stays wider than a
// texel until the waves squeeze it a lot (a smaller one lands on a single texel, or on none: bright dots and gaps)
static constexpr uint32_t CausticsGridCells = 384;

static bool IsCausticsOn(const EnvMapVulkanWaterSettings& settings, const glm::vec3& sunDirection)
{
	return settings.Caustics && settings.CausticsStrength > 0.0f && sunDirection.y > 0.01f;
}

// The caustics map's square: centered on the camera and kept over the water (on the water's center along a side shorter
// than the square), its corner snapped to the grid's cell size, so the grid samples the waves at the same places while the
// camera moves (no shimmering). Returns the corner (x, z), the size and the cell size.
static glm::vec4 GetCausticsRegion(const EnvMapVulkanWaterSettings& settings, const glm::vec3& cameraPosition)
{
	glm::vec2 halfExtents = settings.GetWorldHalfExtents(); // the square is aligned with the world: kept inside the water's bounding box
	float size = std::max(std::min(settings.CausticsArea, 2.0f * std::max(halfExtents.x, halfExtents.y)), 0.5f);
	float cellSize = size / (float)CausticsGridCells;
	glm::vec2 camera = glm::vec2(cameraPosition.x, cameraPosition.z);
	glm::vec2 center;
	for (int axis = 0; axis < 2; axis++)
	{
		float freedom = halfExtents[axis] - size * 0.5f; // how far the square's center can be from the water's
		center[axis] = freedom > 0.0f ? glm::clamp(camera[axis], settings.Center[axis] - freedom, settings.Center[axis] + freedom) : settings.Center[axis];
	}
	glm::vec2 corner = glm::floor((center - size * 0.5f) / cellSize) * cellSize;
	return glm::vec4(corner, size, cellSize);
}

void FillWaterSceneData(const EnvMapVulkanWaterSettings& settings, const glm::vec3& cameraPosition, const glm::vec3& sunDirection,
	EnvMapVulkanSceneDataGPU& data)
{
	if (!settings.Enabled)
	{
		return;
	}
	data.WaterVolumeBounds = glm::vec4(settings.Center.x, settings.Center.y, settings.Size.x * 0.5f, settings.Size.y * 0.5f);
	data.WaterVolumeParams = glm::vec4(settings.Height, 0.0f, 1.0f, glm::radians(settings.Rotation));
	data.WaterVolumeAbsorption = glm::vec4(GetAbsorption(settings), 0.0f);
	data.WaterVolumeScatter = glm::vec4(settings.ScatterColor, 0.0f);
	if (IsCausticsOn(settings, sunDirection))
	{
		glm::vec4 region = GetCausticsRegion(settings, cameraPosition);
		data.CausticsRegion = glm::vec4(region.x, region.y, 1.0f / region.z, 10.0f); // fades out over the outer tenth
		data.CausticsParams = glm::vec4(settings.CausticsStrength, std::max(settings.CausticsFocus, 0.05f), 0.0f, 0.0f);
	}
}

glm::mat4 EnvMapVulkanWaterSettings::GetTransform() const
{
	return glm::translate(glm::mat4(1.0f), glm::vec3(Center.x, Height, Center.y)) *
		glm::rotate(glm::mat4(1.0f), glm::radians(Rotation), glm::vec3(0.0f, 1.0f, 0.0f)) *
		glm::scale(glm::mat4(1.0f), glm::vec3(Size.x, 1.0f, Size.y));
}

glm::vec2 EnvMapVulkanWaterSettings::GetWorldHalfExtents() const
{
	float c = std::abs(std::cos(glm::radians(Rotation)));
	float s = std::abs(std::sin(glm::radians(Rotation)));
	return glm::vec2(c * Size.x + s * Size.y, s * Size.x + c * Size.y) * 0.5f;
}

void EnvMapVulkanWater::Create(const RHI::FramebufferInfo& target, uint32_t width, uint32_t height)
{
	m_Shader = H2M::RendererH2M::GetShaderLibrary()->Get("Water").As<H2M::VulkanShaderH2M>();

	// Set 1 (Include/WaterCommon.glslh, Include/WaterSettings.glslh), the same in the three shaders
	RHI::BindingLayoutDesc set;
	set.Visibility = RHI::ShaderType::All;
	set.RegisterSpace = WaterSet;
	set.Bindings = {
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0),        // u_WaterNormalMap
		RHI::BindingLayoutItem::Make(RHI::ResourceType::ConstantBuffer, 1), // WaterSettings
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 2),        // u_SceneColor
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 3),        // u_SceneDepth
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 4),        // u_ReflectionTexture
	};
	m_SetLayout = RHI::GetDevice()->CreateBindingLayout(set);

	// A position per vertex: the surface's grid, the volume pass's triangle
	RHI::VertexAttributeDesc position;
	position.Name = "a_Position";
	position.Format = RHI::Format::RGB32_FLOAT;
	position.ElementStride = sizeof(glm::vec3);
	position.Location = 0;
	RHI::VertexInputLayoutHandle positions = RHI::GetDevice()->CreateVertexInputLayout(&position, 1, nullptr);
	auto pipeline = [&](const char* shaderName, const RHI::RenderState& state) -> RHI::GraphicsPipelineHandle
	{
		RHI::GraphicsPipelineDesc desc;
		if (!EnvMapVulkanRHI::LoadShaders(shaderName, desc))
		{
			return nullptr;
		}
		desc.VertexInputLayout = positions;
		desc.BindingLayouts = { EnvMapVulkanBindings::GetFrameLayout(), m_SetLayout, EnvMapVulkanBindings::GetDrawLayout() };
		desc.RenderState = state;
		return EnvMapVulkanRHI::CreatePipeline(desc, target, shaderName);
	};
	// The surface: seen from above and from below (no culling)
	RHI::RenderState state = EnvMapVulkanRHI::BlendedRenderState();
	m_Pipeline = pipeline("Water", state);

	// The volume pass: a full-screen triangle over the whole image (no depth test: it rewrites every pixel from the copy)
	state.DepthStencilState.DepthTestEnable = false;
	state.DepthStencilState.DepthWriteEnable = false;
	m_VolumePipeline = pipeline("WaterFog", state);
	glm::vec3 triangle[3] = { { -1.0f, -1.0f, 0.0f }, { 3.0f, -1.0f, 0.0f }, { -1.0f, 3.0f, 0.0f } };
	m_FullscreenTriangle = H2M::VertexBufferH2M::Create(triangle, sizeof(triangle));

	// The wireframe: the surface's triangles as lines, over the surface (pulled toward the camera by a depth bias, so the
	// lines win against the surface they lie on), not hiding anything
	state.DepthStencilState.DepthTestEnable = true;
	state.RasterState.FillMode = RHI::RasterFillMode::Wireframe;
	state.RasterState.DepthBias = -4.0f;
	state.RasterState.SlopeScaledDepthBias = -2.0f;
	m_WireframePipeline = pipeline("WaterWireframe", state);

	// A grid over the unit square in XZ, facing up (counter-clockwise seen from above): the waves move its vertices
	const uint32_t verticesPerSide = WaterGridCells + 1;
	std::vector<glm::vec3> vertices;
	vertices.reserve(verticesPerSide * verticesPerSide);
	for (uint32_t z = 0; z < verticesPerSide; z++)
	{
		for (uint32_t x = 0; x < verticesPerSide; x++)
		{
			vertices.push_back({ (float)x / WaterGridCells - 0.5f, 0.0f, (float)z / WaterGridCells - 0.5f });
		}
	}
	std::vector<uint32_t> indices;
	indices.reserve(WaterGridCells * WaterGridCells * 6);
	for (uint32_t z = 0; z < WaterGridCells; z++)
	{
		for (uint32_t x = 0; x < WaterGridCells; x++)
		{
			uint32_t corner = z * verticesPerSide + x; // the cell's corner at the smallest x and z
			uint32_t cell[6] = { corner, corner + verticesPerSide, corner + verticesPerSide + 1, corner + verticesPerSide + 1, corner + 1, corner };
			indices.insert(indices.end(), cell, cell + 6);
		}
	}
	m_VertexBuffer = H2M::VertexBufferH2M::Create(vertices.data(), (uint32_t)(vertices.size() * sizeof(glm::vec3)));
	m_IndexBuffer = H2M::IndexBufferH2M::Create(indices.data(), (uint32_t)(indices.size() * sizeof(uint32_t)));
	m_IndexCount = (uint32_t)indices.size();

	// Linear data (the slopes of the waves), not sRGB color
	m_NormalMap = H2M::Texture2D_H2M::Create(TEXTURES_DIR "/water/waterNormal.png", false);

	// The scene copies and the reflection: the scene's formats (a copy is between equal formats)
	m_ColorFormat = target.ColorFormats.empty() ? RHI::Format::UNKNOWN : target.ColorFormats[0];
	m_DepthFormat = target.DepthFormat;

	CreateReflection();
	CreateCaustics();
	Resize(width, height);
}

void EnvMapVulkanWater::CreateCaustics()
{
	RHI::Device* device = RHI::GetDevice();

	// The map: one channel, the light relative to a flat surface (drawn into, then sampled by the PBR shaders); 1 (the light
	// of a flat surface) before the first caustics pass
	RHI::TextureDesc desc;
	desc.Width = desc.Height = CausticsResolution;
	desc.Format = RHI::Format::R16_FLOAT;
	desc.IsRenderTarget = true;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = "Water caustics";
	m_CausticsTexture = device->CreateTexture(desc);
	EnvMapVulkanUpload::ClearTextures({ m_CausticsTexture.Get() }, 1.0f);

	// Set 0: the normal map and the settings (for the swell), the water's own; the shared samplers
	using EnvMapVulkanRHI::SharedSampler;
	RHI::BindingLayoutDesc layout;
	layout.Visibility = RHI::ShaderType::All;
	layout.Bindings = { RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0), RHI::BindingLayoutItem::Make(RHI::ResourceType::ConstantBuffer, 1) };
	EnvMapVulkanRHI::AddSamplers(layout, { SharedSampler::LinearRepeat, SharedSampler::LinearClamp, SharedSampler::NearestClamp, SharedSampler::ShadowCompare });
	m_CausticsLayout = device->CreateBindingLayout(layout); // (its set: RecordCaustics, once the normal map has its texture)

	// The pipeline: no vertex buffer (the grid comes from the vertex index), no culling (the waves can fold a triangle
	// over), no depth, additive blending (the light of all the triangles that land on a texel adds up)
	RHI::GraphicsPipelineDesc pipeline;
	if (!EnvMapVulkanRHI::LoadShaders("WaterCaustics", pipeline))
	{
		return;
	}
	pipeline.BindingLayouts = { m_CausticsLayout, EnvMapVulkanBindings::GetDrawLayout() };
	pipeline.RenderState.RasterState.CullMode = RHI::RasterCullMode::None;
	pipeline.RenderState.DepthStencilState.DepthTestEnable = false;
	pipeline.RenderState.DepthStencilState.DepthWriteEnable = false;
	RHI::BlendState::RenderTarget& blend = pipeline.RenderState.BlendState.Targets[0];
	blend.BlendEnable = true;
	blend.SrcBlend = blend.DestBlend = blend.SrcBlendAlpha = blend.DestBlendAlpha = RHI::BlendFactor::One;
	blend.ColorWriteMask = RHI::ColorMask::Red;
	RHI::FramebufferInfo target;
	target.ColorFormats = { desc.Format };
	m_CausticsPipeline = EnvMapVulkanRHI::CreatePipeline(pipeline, target, "WaterCaustics");
}

void EnvMapVulkanWater::DestroyCaustics()
{
	// (freed after the frames in flight that use them)
	m_CausticsPipeline = nullptr;
	m_CausticsSet = nullptr;
	m_CausticsLayout = nullptr;
	m_CausticsTexture = nullptr;
	m_CausticsActive = false;
}

void EnvMapVulkanWater::CreateReflection()
{
	// Set 0 of the reflection: its own Camera and SceneData (the mirrored camera); the rest as in the main per-frame set
	// (see UpdateReflectionFrameSet). Its images: ResizeReflection
	CreateUniformBuffer(m_ReflectionCamera, 2 * sizeof(glm::mat4)); // the Camera block: view-projection, previous view-projection
	CreateUniformBuffer(m_ReflectionSceneData, sizeof(EnvMapVulkanSceneDataGPU));
}

void EnvMapVulkanWater::UpdateReflectionFrameSet(const EnvMapVulkanBindings::FrameContents& frame, RHI::Texture* whiteAmbientOcclusion, RHI::Texture* noReflections)
{
	if (!m_ReflectionActive)
	{
		return;
	}
	// The light grid (28) stays the main view's: unused here (SceneData's LightGridParams.w is 0)
	EnvMapVulkanBindings::FrameContents reflection = frame;
	reflection.Set(EnvMapVulkanBindings::Camera, m_ReflectionCamera.Handle.Get());
	reflection.Set(EnvMapVulkanBindings::SceneData, m_ReflectionSceneData.Handle.Get());
	reflection.Set(EnvMapVulkanBindings::AmbientOcclusion, whiteAmbientOcclusion);
	reflection.Set(EnvMapVulkanBindings::Reflections, noReflections);
	m_ReflectionFrameSet.Update(reflection);
}

void EnvMapVulkanWater::ResizeReflection()
{
	if (m_CopyWidth == 0 || m_CopyHeight == 0)
	{
		return;
	}
	const uint32_t divisor = std::max(m_ReflectionDivisor, 1u);
	RHI::TextureDesc desc;
	desc.Width = std::max(m_CopyWidth / divisor, 1u);
	desc.Height = std::max(m_CopyHeight / divisor, 1u);
	desc.IsRenderTarget = true;
	// The color: sampled by the water between command lists, also in the frames that don't draw the reflection (their
	// settings tell the shader to ignore it)
	desc.Format = m_ColorFormat;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = "Water reflection";
	m_ReflectionColor = RHI::GetDevice()->CreateTexture(desc);
	EnvMapVulkanUpload::InitializeTextures({ m_ReflectionColor.Get() });
	// The depth: only its pass's (cleared there)
	desc.Format = m_DepthFormat;
	desc.InitialState = RHI::ResourceStates::Unknown;
	desc.KeepInitialState = false;
	desc.DebugName = "Water reflection depth";
	m_ReflectionDepth = RHI::GetDevice()->CreateTexture(desc);
	m_Set = nullptr; // (made again with the new image)
}

RHI::BindingSet* EnvMapVulkanWater::GetSet()
{
	RHI::Texture* reflection = m_ReflectionColor.Get();
	RHI::Texture* normalMap = m_NormalMap ? m_NormalMap.As<H2M::VulkanTexture2D_H2M>()->GetTexture() : nullptr;
	if (!m_Set && m_SetLayout && m_Shader && m_SceneColor && m_SceneDepth && reflection && normalMap)
	{
		RHI::BindingSetDesc desc;
		desc.Bindings = {
			RHI::BindingSetItem::Texture(0, normalMap),
			RHI::BindingSetItem::ConstantBuffer(1, m_Shader->GetUniformBuffer(1, WaterSet).Handle.Get()),
			RHI::BindingSetItem::Texture(2, m_SceneColor.Get()),
			RHI::BindingSetItem::Texture(3, m_SceneDepth.Get()),
			RHI::BindingSetItem::Texture(4, reflection),
		};
		m_Set = RHI::GetDevice()->CreateBindingSet(desc, m_SetLayout.Get());
	}
	return m_Set.Get();
}

void EnvMapVulkanWater::Destroy()
{
	// (the RHI's textures, buffers, sets and pipelines are freed after the frames in flight that use them)
	m_SceneColor = m_SceneDepth = nullptr;
	DestroyCaustics();
	DestroyUniformBuffer(m_ReflectionCamera);
	DestroyUniformBuffer(m_ReflectionSceneData);
	m_ReflectionFrameSet.Reset();
	m_ReflectionColor = m_ReflectionDepth = nullptr;
	m_Pipeline = m_VolumePipeline = m_WireframePipeline = nullptr;
	m_Set = nullptr;
	m_SetLayout = nullptr;
	m_Shader = H2M::RefH2M<H2M::VulkanShaderH2M>();
	m_FullscreenTriangle = H2M::RefH2M<H2M::VertexBufferH2M>();
	m_VertexBuffer = H2M::RefH2M<H2M::VertexBufferH2M>();
	m_IndexBuffer = H2M::RefH2M<H2M::IndexBufferH2M>();
	m_NormalMap = H2M::RefH2M<H2M::Texture2D_H2M>();
	m_CopyWidth = m_CopyHeight = 0;
}

void EnvMapVulkanWater::Resize(uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0 || (width == m_CopyWidth && height == m_CopyHeight && m_SceneColor))
	{
		return;
	}
	m_CopyWidth = width;
	m_CopyHeight = height;
	// Sampled between command lists (KeepInitialState): CopyScene fills them, the water reads them
	RHI::TextureDesc desc;
	desc.Width = width;
	desc.Height = height;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.Format = m_ColorFormat;
	desc.DebugName = "Water scene color copy";
	m_SceneColor = RHI::GetDevice()->CreateTexture(desc);
	desc.Format = m_DepthFormat;
	desc.DebugName = "Water scene depth copy";
	m_SceneDepth = RHI::GetDevice()->CreateTexture(desc);
	EnvMapVulkanUpload::InitializeTextures({ m_SceneColor.Get(), m_SceneDepth.Get() });
	m_Set = nullptr; // (made again with the new copies)
	ResizeReflection();
}

void EnvMapVulkanWater::Update(const EnvMapVulkanWaterSettings& settings, float deltaTime, const glm::mat4& view, const glm::mat4& projection,
	const glm::vec3& cameraPosition, float envMapRotation, const glm::vec3& sunDirection, const glm::vec4& displayTone, const glm::vec4& hazeParams)
{
	// Planar reflection: from above the water what is above the surface; from under the water what is under it (the
	// surface is a mirror there outside Snell's window)
	const bool cameraBelow = cameraPosition.y < settings.Height;
	m_ReflectionActive = settings.PlanarReflection;
	if (m_ReflectionActive)
	{
		uint32_t divisor = settings.ReflectionDivisor == 1 || settings.ReflectionDivisor == 4 ? settings.ReflectionDivisor : 2;
		if (divisor != m_ReflectionDivisor)
		{
			m_ReflectionDivisor = divisor;
			ResizeReflection();
		}

		// The camera mirrored in the water plane: the view of the world mirrored (y -> 2 h - y)
		const float h = settings.Height;
		glm::mat4 mirror = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, h, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, -1.0f, 1.0f)) *
			glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -h, 0.0f));
		glm::mat4 reflectedView = view * mirror;

		// Oblique near plane (Lengyel, "Oblique View Frustum Depth Projection and Clipping"): the near plane becomes the
		// water plane, so nothing on the camera's side of the water gets into the reflection. Vulkan clips at depth 0, so
		// the plane goes to clip z = 0; the far plane is kept through the far corner of the frustum on the side the plane
		// faces. The plane is a few centimeters past the surface, so things standing in the water reflect to the waterline.
		glm::vec4 plane = cameraBelow ? glm::vec4(0.0f, -1.0f, 0.0f, h + 0.03f)  // keeps y <= h + 0.03
		                              : glm::vec4(0.0f, 1.0f, 0.0f, -(h - 0.03f)); // keeps y >= h - 0.03
		glm::vec4 C = glm::transpose(glm::inverse(reflectedView)) * plane; // in the mirrored camera's view space
		glm::mat4 obliqueProjection = projection;
		auto signOf = [](float v) { return v >= 0.0f ? 1.0f : -1.0f; };
		glm::vec4 q = glm::inverse(projection) * glm::vec4(signOf(C.x * projection[0][0]), signOf(C.y * projection[1][1]), 1.0f, 1.0f);
		float cq = glm::dot(C, q);
		if (cq > 1e-6f)
		{
			glm::vec4 row3 = glm::vec4(projection[0][3], projection[1][3], projection[2][3], projection[3][3]);
			glm::vec4 row2 = C * (glm::dot(row3, q) / cq);
			obliqueProjection[0][2] = row2.x;
			obliqueProjection[1][2] = row2.y;
			obliqueProjection[2][2] = row2.z;
			obliqueProjection[3][2] = row2.w;
		}
		// Flipped vertically: the mirror reversed the triangles' winding, the flip turns it back (and the water samples
		// the image flipped)
		glm::mat4 viewProjection = glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, -1.0f, 1.0f)) * obliqueProjection * reflectedView;
		// The reflection writes no motion: its previous view-projection is this frame's
		glm::mat4 cameraMatrices[2] = { viewProjection, viewProjection };
		WriteUniformBuffer(m_ReflectionCamera, cameraMatrices, sizeof(cameraMatrices));
		// The mirrored camera and the water (the light under it as in the scene pass, the caustics around the real camera);
		// under the water also the water volume, so the PBR shaders dim each mirrored mesh by the water between it and the
		// surface (the rays of the mirrored camera, above the surface, cross exactly that water)
		EnvMapVulkanSceneDataGPU sceneData;
		sceneData.CameraPosition = glm::vec3(cameraPosition.x, 2.0f * h - cameraPosition.y, cameraPosition.z);
		sceneData.EnvMapRotation = envMapRotation;
		sceneData.DisplayTone = displayTone; // the reflection is seen through the main view's composite
		sceneData.HazeParams = hazeParams;   // the distance haze, from the mirrored camera
		FillWaterSceneData(settings, cameraPosition, sunDirection, sceneData);
		if (cameraBelow)
		{
			sceneData.WaterVolumeParams.y = 1.0f;
		}
		WriteUniformBuffer(m_ReflectionSceneData, &sceneData, sizeof(sceneData));
	}

	// Each layer scrolls at WaveSpeed world units per second (the ripples a bit slower), in its own direction; the
	// offsets are in normal map tiles, so they wrap at 1 (no precision loss over time)
	float angle1 = glm::radians(settings.WaveDirection);
	float angle2 = glm::radians(settings.WaveDirection + 70.0f);
	glm::vec2 velocity1 = glm::vec2(std::cos(angle1), std::sin(angle1)) * settings.WaveSpeed / std::max(settings.WaveScale1, 0.01f);
	glm::vec2 velocity2 = glm::vec2(std::cos(angle2), std::sin(angle2)) * settings.WaveSpeed * 0.7f / std::max(settings.WaveScale2, 0.01f);
	m_WaveOffsets += glm::vec4(velocity1, velocity2) * deltaTime;
	m_WaveOffsets = m_WaveOffsets - glm::floor(m_WaveOffsets);

	WaterSettingsUB ub;
	ub.WaveOffsets = m_WaveOffsets;
	ub.ScatterColor = settings.ScatterColor;
	ub.Roughness = settings.Roughness;
	ub.WaveScale1 = std::max(settings.WaveScale1, 0.01f);
	ub.WaveScale2 = std::max(settings.WaveScale2, 0.01f);
	ub.WaveStrength = settings.WaveStrength;
	ub.ReflectionStrength = settings.ReflectionStrength;
	// A perspective projection: depth = (A z + B) / (C z), z the view space depth (negative in front of the camera), so
	// z = B / (depth C - A). The depth buffer holds the normalized device depth as it is (Vulkan doesn't remap it).
	ub.DepthParams = glm::vec4(projection[2][2], projection[3][2], projection[2][3], settings.Height);
	// Beer-Lambert: Transmittance is left after Clarity meters, so the absorption per meter is -ln(Transmittance) / Clarity
	ub.Absorption = GetAbsorption(settings);
	ub.RefractionStrength = settings.RefractionStrength;
	ub.EdgeSoftness = std::max(settings.EdgeSoftness, 0.001f);
	ub.FoamAmount = settings.FoamAmount;
	ub.FoamWidth = std::max(settings.FoamWidth, 0.001f);
	ub.PlanarReflection = m_ReflectionActive ? 1.0f : 0.0f;
	ub.ReflectionDistortion = settings.ReflectionDistortion;
	ub.TransparencyFromBelow = glm::clamp(settings.TransparencyFromBelow, 0.0f, 1.0f);
	ub.WaterRotation = glm::radians(settings.Rotation);
	ub.Padding = 0.0f;
	ub.InverseViewProjection = glm::inverse(projection * view);
	ub.WaterBounds = glm::vec4(settings.Center.x, settings.Center.y, settings.Size.x * 0.5f, settings.Size.y * 0.5f);

	// The swell. Each wave travels at the speed of a deep water wave of its length (angular frequency sqrt(g k): a wave
	// twice as long is 1.4x faster); its phase is kept in 0..2 pi, so it doesn't lose precision over time. The steepness
	// is shared: Q k A of all the waves adds up to SwellSteepness, so at 1 the sharpest crests just close (no loops).
	std::memset(ub.GerstnerWaves, 0, sizeof(ub.GerstnerWaves));
	ub.GerstnerParams = glm::vec4(0.0f);
	if (settings.SwellHeight > 0.0f && settings.SwellLength > 0.0f)
	{
		float lengthSum = 0.0f;
		for (float ratio : SwellLengths)
		{
			lengthSum += ratio;
		}
		const float gravity = 9.81f;
		const float steepness = glm::clamp(settings.SwellSteepness, 0.0f, 1.0f);
		for (int i = 0; i < SwellWaveCount; i++)
		{
			float wavelength = std::max(settings.SwellLength * SwellLengths[i], 0.1f);
			float k = glm::two_pi<float>() / wavelength;
			float amplitude = settings.SwellHeight * SwellLengths[i] / lengthSum;
			float angle = glm::radians(settings.WaveDirection + SwellAngles[i]);
			m_SwellPhases[i] = std::fmod(m_SwellPhases[i] - std::sqrt(gravity * k) * deltaTime, glm::two_pi<float>()); // moves along the direction
			ub.GerstnerWaves[2 * i] = glm::vec4(std::cos(angle), std::sin(angle), k, amplitude);
			ub.GerstnerWaves[2 * i + 1] = glm::vec4(m_SwellPhases[i], steepness / (k * amplitude * SwellWaveCount), 0.0f, 0.0f);
		}
		ub.GerstnerParams.x = (float)SwellWaveCount;
	}

	void* data = m_Shader->MapUniformBuffer(1, WaterSet);
	memcpy(data, &ub, sizeof(ub));
	m_Shader->UnmapUniformBuffer(1, WaterSet);

	// Caustics: the grid over the map's square (the same square FillWaterSceneData gives the PBR shaders), with a margin
	// around it as wide as the waves can move the light at the focus depth (light from there lands inside)
	m_CausticsActive = IsCausticsOn(settings, sunDirection);
	if (m_CausticsActive)
	{
		glm::vec4 region = GetCausticsRegion(settings, cameraPosition);
		float cellSize = region.w;
		float focus = std::max(settings.CausticsFocus, 0.05f);
		uint32_t marginCells = (uint32_t)glm::clamp(std::ceil(focus * 0.3f / cellSize), 4.0f, 192.0f);
		uint32_t cellsPerSide = CausticsGridCells + 2 * marginCells;
		m_CausticsGridVertices = cellsPerSide * cellsPerSide * 6;

		m_CausticsConstants.Region = glm::vec4(region.x, region.y, region.z, (float)CausticsResolution);
		m_CausticsConstants.Grid = glm::vec4(region.x - marginCells * cellSize, region.y - marginCells * cellSize, cellSize, (float)cellsPerSide);
		m_CausticsConstants.WaveOffsets = m_WaveOffsets;
		m_CausticsConstants.Waves = glm::vec4(ub.WaveScale1, ub.WaveScale2, settings.WaveStrength, 0.0f);
		m_CausticsConstants.Sun = glm::vec4(glm::normalize(sunDirection), focus);
		// The normal map's mip level whose texels are about a grid cell: smaller waves would only add noise between the samples
		float normalMapSize = (float)std::max(m_NormalMap->GetWidth(), 1u);
		m_CausticsConstants.Lod = glm::vec4(std::max(std::log2(cellSize * normalMapSize / ub.WaveScale1), 0.0f),
			std::max(std::log2(cellSize * normalMapSize / ub.WaveScale2), 0.0f), 0.0f, 0.0f);
	}
}

void EnvMapVulkanWater::RecordCaustics(RHI::CommandList* commandList)
{
	RHI::Texture* normalMap = m_NormalMap ? m_NormalMap.As<H2M::VulkanTexture2D_H2M>()->GetTexture() : nullptr;
	if (!m_CausticsSet && m_CausticsLayout && normalMap && m_Shader)
	{
		using EnvMapVulkanRHI::SharedSampler;
		RHI::BindingSetDesc set;
		set.Bindings = { RHI::BindingSetItem::Texture(0, normalMap), RHI::BindingSetItem::ConstantBuffer(1, m_Shader->GetUniformBuffer(1, WaterSet).Handle.Get()) };
		EnvMapVulkanRHI::AddSamplers(set, { SharedSampler::LinearRepeat, SharedSampler::LinearClamp, SharedSampler::NearestClamp, SharedSampler::ShadowCompare });
		m_CausticsSet = RHI::GetDevice()->CreateBindingSet(set, m_CausticsLayout.Get());
	}
	if (!m_CausticsActive || !m_CausticsPipeline || !m_CausticsSet)
	{
		return;
	}
	// Cleared to no light until the triangles bring it (the previous frame's map is never needed)
	EnvMapVulkanRHI::BeginRenderPass(commandList, m_CausticsTexture.Get(), RHI::LoadOp::Clear, RHI::Color(0.0f, 0.0f, 0.0f, 0.0f), nullptr, "Water caustics");
	EnvMapVulkanProfiler::CountRenderPass(CausticsResolution, CausticsResolution);
	EnvMapVulkanRHI::DrawState state;
	state.CommandList = commandList;
	state.Reset(CausticsResolution, CausticsResolution);
	if (state.Set(m_CausticsPipeline.Get(), { m_CausticsSet.Get() }, nullptr, nullptr))
	{
		commandList->SetDrawConstants(&m_CausticsConstants, sizeof(m_CausticsConstants));
		RHI::DrawArguments draw;
		draw.VertexCount = m_CausticsGridVertices;
		commandList->Draw(draw);
		EnvMapVulkanProfiler::CountDraw(m_CausticsGridVertices / 3);
	}
	commandList->EndRenderPass();
	commandList->SetTextureState(m_CausticsTexture.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}

void EnvMapVulkanWater::CopyScene(RHI::CommandList* commandList, RHI::Texture* sceneColor, RHI::Texture* sceneDepth)
{
	if (!m_SceneColor || !m_SceneDepth)
	{
		return;
	}
	RHI::TextureRegion region;
	region.Width = std::min(m_CopyWidth, sceneColor->GetDesc().Width);
	region.Height = std::min(m_CopyHeight, sceneColor->GetDesc().Height);
	region.Depth = 1;
	commandList->CopyTexture(m_SceneColor.Get(), region, sceneColor, region);
	commandList->CopyTexture(m_SceneDepth.Get(), region, sceneDepth, region);
	commandList->SetTextureState(m_SceneColor.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->SetTextureState(m_SceneDepth.Get(), RHI::AllSubresources, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}

void EnvMapVulkanWater::RecordVolume(EnvMapVulkanRHI::DrawState& state, RHI::BindingSet* frameSet)
{
	// Set 1 is declared in WaterFog.glsl exactly as in Water.glsl
	RHI::BindingSet* set = GetSet();
	if (!set || !state.Set(m_VolumePipeline.Get(), { frameSet, set }, m_FullscreenTriangle.As<H2M::VulkanVertexBufferH2M>()->GetBuffer(), nullptr))
	{
		return;
	}
	RHI::DrawArguments draw;
	draw.VertexCount = 3;
	state.CommandList->Draw(draw);
	EnvMapVulkanProfiler::CountDraw(1);
}

void EnvMapVulkanWater::Record(EnvMapVulkanRHI::DrawState& state, RHI::BindingSet* frameSet, const EnvMapVulkanWaterSettings& settings,
	float wireframeLineWidth)
{
	// Set 0 is declared identically in Water.glsl and the PBR shaders, so the per-frame set is valid here too
	RHI::BindingSet* set = GetSet();
	RHI::Buffer* vertices = m_VertexBuffer.As<H2M::VulkanVertexBufferH2M>()->GetBuffer();
	RHI::Buffer* indices = m_IndexBuffer.As<H2M::VulkanIndexBufferH2M>()->GetBuffer();
	if (!set || !state.Set(m_Pipeline.Get(), { frameSet, set }, vertices, indices))
	{
		return;
	}
	const glm::mat4 transform = settings.GetTransform();
	state.CommandList->SetDrawConstants(&transform, sizeof(transform));
	EnvMapVulkanRHI::DrawMesh(state.CommandList, m_IndexCount, 0, 0);

	// The wireframe over it: the same grid and sets, the same transform (the vertex stage is shared)
	if (settings.Wireframe && m_WireframePipeline)
	{
		state.State.LineWidth = wireframeLineWidth;
		if (state.Set(m_WireframePipeline.Get(), { frameSet, set }, vertices, indices))
		{
			state.CommandList->SetDrawConstants(&transform, sizeof(transform));
			EnvMapVulkanRHI::DrawMesh(state.CommandList, m_IndexCount, 0, 0);
		}
		state.State.LineWidth = 1.0f;
	}
}

bool RaycastWater(const EnvMapVulkanWaterSettings& settings, const glm::vec3& origin, const glm::vec3& direction, float& t)
{
	if (!settings.Enabled || std::abs(direction.y) < 1e-6f)
	{
		return false;
	}
	t = (settings.Height - origin.y) / direction.y;
	if (t <= 0.0f)
	{
		return false;
	}
	// In the rectangle's own frame (turned back by its rotation, as WaterLocalXZ in Include/WaterVolume.glslh)
	glm::vec3 hit = origin + direction * t;
	glm::vec2 offset = glm::vec2(hit.x, hit.z) - settings.Center;
	float angle = glm::radians(settings.Rotation);
	glm::vec2 local = glm::vec2(std::cos(angle) * offset.x - std::sin(angle) * offset.y, std::sin(angle) * offset.x + std::cos(angle) * offset.y);
	return std::abs(local.x) <= settings.Size.x * 0.5f && std::abs(local.y) <= settings.Size.y * 0.5f;
}
