#include "EnvMapVulkanShadows.h"

#include "EnvMapVulkanProfiler.h"
#include "EnvMapVulkanRHIPass.h"
#include "EnvMapVulkanTemporalFilter.h"
#include "EnvMapVulkanUpload.h"

#include "RHI/Vulkan/VulkanRHI.h"
#include "H2M/Platform/Vulkan/VulkanContextH2M.h"
#include "H2M/Platform/Vulkan/VulkanShaderH2M.h"

#include "Core/Log.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>


void ComputeShadowCascades(const glm::vec3& cameraPosition, const glm::vec3& cameraForward, const std::array<glm::vec3, 4>& frustumCornerRays,
	float nearDistance, const EnvMapVulkanShadowSettings& settings, const glm::vec3& towardsLight,
	const glm::vec3& sceneBoundsMin, const glm::vec3& sceneBoundsMax, std::array<EnvMapVulkanShadowCascade, ShadowCascadeCount>& cascades)
{
	const float nearD = std::max(nearDistance, 0.1f);
	const float farD = std::max(settings.Distance, nearD + 1.0f);
	const float lambda = std::clamp(settings.SplitLambda, 0.0f, 1.0f);
	const float resolution = (float)std::max(settings.Resolution, 1u);

	// Split distances: the "practical split scheme" (Zhang et al. 2006), logarithmic and equal splits blended by lambda
	float splits[ShadowCascadeCount];
	for (uint32_t i = 0; i < ShadowCascadeCount; i++)
	{
		float p = (float)(i + 1) / ShadowCascadeCount;
		float logarithmic = nearD * std::pow(farD / nearD, p);
		float uniform = nearD + (farD - nearD) * p;
		splits[i] = lambda * logarithmic + (1.0f - lambda) * uniform;
	}

	const glm::vec3 light = glm::normalize(towardsLight);
	const glm::vec3 up = std::abs(light.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);

	const bool hasScene = glm::all(glm::lessThanEqual(sceneBoundsMin, sceneBoundsMax));
	std::array<glm::vec3, 8> sceneCorners;
	for (int c = 0; c < 8; c++)
	{
		sceneCorners[c] = glm::vec3((c & 1) ? sceneBoundsMax.x : sceneBoundsMin.x, (c & 2) ? sceneBoundsMax.y : sceneBoundsMin.y,
			(c & 4) ? sceneBoundsMax.z : sceneBoundsMin.z);
	}

	float sliceStart = nearD;
	for (uint32_t i = 0; i < ShadowCascadeCount; i++)
	{
		const float sliceEnd = splits[i];

		// The slice's 8 corners: along each corner ray, at the view distances sliceStart and sliceEnd
		std::array<glm::vec3, 8> corners;
		glm::vec3 center(0.0f);
		for (int c = 0; c < 4; c++)
		{
			float cosAngle = std::max(glm::dot(frustumCornerRays[c], cameraForward), 1e-3f);
			corners[c] = cameraPosition + frustumCornerRays[c] * (sliceStart / cosAngle);
			corners[c + 4] = cameraPosition + frustumCornerRays[c] * (sliceEnd / cosAngle);
			center += corners[c] + corners[c + 4];
		}
		center /= 8.0f;

		// A sphere around the slice: its size doesn't depend on where the camera looks. Rounded up, so floating point
		// noise doesn't change the cascade's size (and the texel grid) from frame to frame.
		float radius = 0.0f;
		for (const glm::vec3& corner : corners)
		{
			radius = std::max(radius, glm::length(corner - center));
		}
		radius = std::ceil(radius * 16.0f) / 16.0f;

		// The shadow camera sits back towards the sun, behind every caster (a caster outside the camera's view can
		// still cast into it), and sees the whole sphere
		float back = radius;
		if (hasScene)
		{
			for (const glm::vec3& corner : sceneCorners)
			{
				back = std::max(back, glm::dot(corner - center, light));
			}
		}
		back += 1.0f;

		glm::mat4 view = glm::lookAt(center + light * back, center, up);
		glm::mat4 projection = glm::orthoRH_ZO(-radius, radius, -radius, radius, 0.0f, back + radius);

		// Snap to whole texels: when the camera moves, the shadow map moves in steps of one texel, so the edges of the
		// shadows are sampled the same way every frame (no shimmering)
		glm::vec4 origin = projection * view * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
		glm::vec2 originTexels = glm::vec2(origin) * (resolution * 0.5f);
		glm::vec2 offset = (glm::round(originTexels) - originTexels) * (2.0f / resolution);
		projection[3][0] += offset.x;
		projection[3][1] += offset.y;

		cascades[i].ViewProjection = projection * view;
		cascades[i].SplitDistance = sliceEnd;
		cascades[i].TexelWorldSize = 2.0f * radius / resolution;

		// The next slice starts a tenth of this one earlier: the blend zone between the two cascades is in both maps
		sliceStart = sliceEnd - 0.1f * (sliceEnd - sliceStart);
	}
}

float GetLocalShadowNearPlane(float range)
{
	return std::max(range * 0.005f, 0.01f);
}

glm::mat4 ComputeSpotShadowViewProjection(const glm::vec3& position, const glm::vec3& direction, float outerAngle, float range)
{
	const glm::vec3 forward = glm::normalize(direction);
	const glm::vec3 up = std::abs(forward.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
	glm::mat4 view = glm::lookAt(position, position + forward, up);
	glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(GetSpotShadowFieldOfView(outerAngle)), 1.0f, GetLocalShadowNearPlane(range),
		std::max(range, 0.02f));
	return projection * view;
}

float GetSpotShadowFieldOfView(float outerAngle)
{
	// The outer half-angle is at most 89 degrees (see EnvMapVulkanLightEnvironment::Pack)
	return std::min(2.0f * std::clamp(outerAngle, 0.1f, 89.0f) + 5.0f, 170.0f);
}

glm::vec2 GetPointShadowDepthParams(float range)
{
	const float n = GetLocalShadowNearPlane(range), f = std::max(range, 0.02f);
	return glm::vec2(f / (f - n), f * n / (f - n));
}

std::array<glm::mat4, 6> ComputePointShadowFaceViewProjections(const glm::vec3& position, float range)
{
	return ComputeCubeFaceViewProjections(position, GetLocalShadowNearPlane(range), std::max(range, 0.02f));
}

std::array<glm::mat4, 6> ComputeCubeFaceViewProjections(const glm::vec3& position, float nearPlane, float farPlane)
{
	// Per face (layer order +X, -X, +Y, -Y, +Z, -Z): the major axis F, and the directions R and D along which the face's
	// s and t texture coordinates grow (Vulkan spec, Cube Map Face Selection: e.g. +X: sc = -rz, tc = -ry).
	// The view looks down F with R as its x axis and D as its y axis: then a perspective projection gives
	// ndc.x = dot(r, R) / dot(r, F) = 2s - 1 and ndc.y = dot(r, D) / dot(r, F) = 2t - 1, and Vulkan's viewport puts ndc
	// (-1, -1) at the top left texel (s, t = 0), as the lookup expects. (R, D, -F) is right-handed for every face.
	struct Face { glm::vec3 F, R, D; };
	static const Face faces[6] = {
		{ { 1.0f,  0.0f,  0.0f }, {  0.0f, 0.0f, -1.0f }, { 0.0f, -1.0f,  0.0f } }, // +X: sc = -rz, tc = -ry
		{ {-1.0f,  0.0f,  0.0f }, {  0.0f, 0.0f,  1.0f }, { 0.0f, -1.0f,  0.0f } }, // -X: sc = +rz, tc = -ry
		{ { 0.0f,  1.0f,  0.0f }, {  1.0f, 0.0f,  0.0f }, { 0.0f,  0.0f,  1.0f } }, // +Y: sc = +rx, tc = +rz
		{ { 0.0f, -1.0f,  0.0f }, {  1.0f, 0.0f,  0.0f }, { 0.0f,  0.0f, -1.0f } }, // -Y: sc = +rx, tc = -rz
		{ { 0.0f,  0.0f,  1.0f }, {  1.0f, 0.0f,  0.0f }, { 0.0f, -1.0f,  0.0f } }, // +Z: sc = +rx, tc = -ry
		{ { 0.0f,  0.0f, -1.0f }, { -1.0f, 0.0f,  0.0f }, { 0.0f, -1.0f,  0.0f } }, // -Z: sc = -rx, tc = -ry
	};
	const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(90.0f), 1.0f, nearPlane, farPlane);
	std::array<glm::mat4, 6> matrices;
	for (int i = 0; i < 6; i++)
	{
		const Face& face = faces[i];
		// Rows of the view rotation: R, D, -F (camera space x, y, z); then the translation to the light's position
		glm::mat4 view(1.0f);
		view[0] = glm::vec4(face.R.x, face.D.x, -face.F.x, 0.0f);
		view[1] = glm::vec4(face.R.y, face.D.y, -face.F.y, 0.0f);
		view[2] = glm::vec4(face.R.z, face.D.z, -face.F.z, 0.0f);
		view[3] = glm::vec4(-glm::dot(face.R, position), -glm::dot(face.D, position), glm::dot(face.F, position), 1.0f);
		matrices[i] = projection * view;
	}
	return matrices;
}

float PointShadowDepth(const glm::vec3& offset, float range)
{
	// The largest coordinate is the distance along the face's major axis (the view depth); perspectiveRH_ZO maps a view
	// depth z to far / (far - near) - far * near / ((far - near) * z)
	const glm::vec2 params = GetPointShadowDepthParams(range);
	const float z = std::max(std::abs(offset.x), std::max(std::abs(offset.y), std::abs(offset.z)));
	return params.x - params.y / z;
}

void EnvMapVulkanShadowMap::Create(uint32_t resolution, uint32_t layerCount, bool cubeArray)
{
	Destroy();

	VkDevice device = H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
	m_Resolution = resolution;
	m_LayerCount = layerCount;
	m_CubeArray = cubeArray;
	m_Generation++;
	m_DisplayViews.assign(layerCount, VK_NULL_HANDLE);

	// One depth texture, a layer per shadow map (6 per cube). In ShaderResource from the start and between the passes, so
	// the shaders can sample it before the first shadow pass (or with shadows off)
	RHI::TextureDesc desc;
	desc.Width = desc.Height = resolution;
	desc.ArraySize = layerCount;
	desc.Dimension = cubeArray ? RHI::TextureDimension::TextureCubeArray : RHI::TextureDimension::Texture2DArray;
	desc.Format = RHI::Vulkan::ConvertFormat(Format);
	desc.IsRenderTarget = true;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = cubeArray ? "Point light shadow maps" : "Shadow maps";
	m_Texture = RHI::GetDevice()->CreateTexture(desc);
	EnvMapVulkanUpload::InitializeTextures({ m_Texture.Get() });

	// All layers (kept by the texture), and for the UI one view per layer (made here: a swizzle): a depth image samples as
	// (depth, 0, 0, 1); repeating red in green and blue shows it as gray
	m_ArrayView = RHI::Vulkan::GetVkImageView(m_Texture.Get());
	VkImageViewCreateInfo viewInfo = {};
	viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image = RHI::Vulkan::GetVkImage(m_Texture.Get());
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = Format;
	viewInfo.components = { VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_ONE };
	for (uint32_t i = 0; i < layerCount; i++)
	{
		viewInfo.subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, i, 1 };
		VK_CHECK_RESULT_H2M(vkCreateImageView(device, &viewInfo, nullptr, &m_DisplayViews[i]));
	}

	// Comparison sampler (sampler2DArrayShadow): returns how much of the 2x2 texels around the lookup is lit, so even a
	// single lookup has a slightly soft edge. Outside the map (border): lit.
	RHI::SamplerDesc samplerDesc;
	samplerDesc.MipFilter = false;
	samplerDesc.AddressU = samplerDesc.AddressV = samplerDesc.AddressW = RHI::SamplerAddressMode::Border;
	samplerDesc.BorderColor = RHI::Color(1.0f, 1.0f, 1.0f, 1.0f);
	samplerDesc.ReductionType = RHI::SamplerReductionType::Comparison;
	samplerDesc.ComparisonFunc = RHI::ComparisonFunc::LessOrEqual; // lit when the fragment's depth <= the depth in the map
	samplerDesc.MaxLod = 0.0f;
	samplerDesc.DebugName = "Shadow compare";
	m_CompareSampler = H2M::VulkanShaderH2M::GetSampler(samplerDesc); // shared: not destroyed here

	// Plain sampler for showing the depth layers in the UI
	samplerDesc.ReductionType = RHI::SamplerReductionType::Standard;
	samplerDesc.AddressU = samplerDesc.AddressV = samplerDesc.AddressW = RHI::SamplerAddressMode::Clamp;
	samplerDesc.DebugName = "Shadow display";
	m_DisplaySampler = H2M::VulkanShaderH2M::GetSampler(samplerDesc); // shared: not destroyed here
}

void EnvMapVulkanShadowMap::Destroy()
{
	if (!IsValid())
	{
		return;
	}
	VkDevice device = H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
	for (VkImageView& view : m_DisplayViews)
	{
		vkDestroyImageView(device, view, nullptr);
	}
	m_DisplayViews.clear();
	m_Texture = nullptr; // freed after the frames in flight, its views with it
	m_ArrayView = VK_NULL_HANDLE;
	m_DisplaySampler = m_CompareSampler = VK_NULL_HANDLE;
	m_Resolution = 0;
	m_LayerCount = 0;
}

void EnvMapVulkanShadowMap::BeginPass(RHI::CommandList* commandList, uint32_t layer) const
{
	// The layer as a depth target: what it held is cleared (the RHI waits for the shaders that sampled it last frame)
	RHI::RenderPassDesc pass;
	pass.Depth.Attachment.Texture = m_Texture.Get();
	pass.Depth.Attachment.Subresources = RHI::TextureSubresourceRange(0, 1, layer, 1);
	pass.Depth.DepthLoad = RHI::LoadOp::Clear;
	pass.Depth.DepthStore = RHI::StoreOp::Store;
	pass.Depth.ClearDepth = 1.0f;
	pass.DebugName = "Shadow map layer";
	commandList->BeginRenderPass(pass);
	commandList->ClearState(); // (the frame's Vulkan commands before it bound their own)
	EnvMapVulkanProfiler::CountRenderPass(m_Resolution, m_Resolution);
}

void EnvMapVulkanShadowMap::EndPass(RHI::CommandList* commandList, uint32_t layer) const
{
	commandList->EndRenderPass();
	// The depth written before the shaders sample it (the layer's state as the old render pass's final layout left it)
	commandList->SetTextureState(m_Texture.Get(), RHI::TextureSubresourceRange(0, 1, layer, 1), RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}

void EnvMapVulkanGlassShadowMap::Create(const EnvMapVulkanShadowMap& casters, bool fullSize)
{
	Destroy();

	VkDevice device = H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
	const uint32_t layerCount = casters.GetLayerCount();
	const bool cubeArray = casters.IsCubeArray();
	m_FullSize = fullSize;
	m_Resolution = fullSize ? casters.GetResolution() : 1;
	m_Generation++;
	m_NearestGlass.Create(m_Resolution, layerCount, cubeArray);

	// In ShaderResource from the start and between the passes, as the shadow maps. The single texels are never drawn: the
	// shaders don't read them, they only fill the per-frame set
	RHI::TextureDesc desc;
	desc.Width = desc.Height = m_Resolution;
	desc.ArraySize = layerCount;
	desc.Dimension = cubeArray ? RHI::TextureDimension::TextureCubeArray : RHI::TextureDimension::Texture2DArray;
	desc.Format = RHI::Vulkan::ConvertFormat(Format);
	desc.IsRenderTarget = true;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = "Glass shadow maps";
	m_Texture = RHI::GetDevice()->CreateTexture(desc);
	EnvMapVulkanUpload::InitializeTextures({ m_Texture.Get() });

	// All layers (kept by the texture); for the UI one view per layer without its alpha (a swizzle: made here)
	m_ArrayView = RHI::Vulkan::GetVkImageView(m_Texture.Get());
	m_DisplayViews.assign(layerCount, VK_NULL_HANDLE);
	VkImageViewCreateInfo viewInfo = {};
	viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image = RHI::Vulkan::GetVkImage(m_Texture.Get());
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = Format;
	viewInfo.components = { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_ONE };
	for (uint32_t i = 0; i < layerCount; i++)
	{
		viewInfo.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, i, 1 };
		VK_CHECK_RESULT_H2M(vkCreateImageView(device, &viewInfo, nullptr, &m_DisplayViews[i]));
	}

	RHI::SamplerDesc samplerDesc;
	samplerDesc.MipFilter = false;
	samplerDesc.MaxLod = 0.0f;
	samplerDesc.DebugName = "Shadow glass";
	m_Sampler = H2M::VulkanShaderH2M::GetSampler(samplerDesc); // shared: not destroyed here
}

void EnvMapVulkanGlassShadowMap::Destroy()
{
	if (!IsValid())
	{
		return;
	}
	VkDevice device = H2M::VulkanContextH2M::GetCurrentDevice()->GetVulkanDevice();
	for (VkImageView view : m_DisplayViews)
	{
		vkDestroyImageView(device, view, nullptr);
	}
	m_DisplayViews.clear();
	m_Texture = nullptr; // freed after the frames in flight, its other views with it
	m_NearestGlass.Destroy();
	m_ArrayView = VK_NULL_HANDLE;
	m_Sampler = VK_NULL_HANDLE;
	m_FullSize = false;
	m_Resolution = 0;
}

void EnvMapVulkanGlassShadowMap::BeginTransmittancePass(RHI::CommandList* commandList, const EnvMapVulkanShadowMap& casters, uint32_t layer) const
{
	const RHI::TextureSubresourceRange slice(0, 1, layer, 1);
	RHI::RenderPassDesc pass;
	RHI::RenderPassDesc::ColorTarget target;
	target.Attachment.Texture = m_Texture.Get();
	target.Attachment.Subresources = slice;
	target.Load = RHI::LoadOp::Clear;
	target.ClearColor = RHI::Color(1.0f, 1.0f, 1.0f, 0.0f); // white: nothing in the way, no frost
	pass.ColorTargets.push_back(target);
	// The casters' depth, drawn just before: only tested
	pass.Depth.Attachment.Texture = casters.GetTexture();
	pass.Depth.Attachment.Subresources = slice;
	pass.Depth.Attachment.IsReadOnly = true;
	pass.Depth.DepthLoad = RHI::LoadOp::Load;
	pass.Depth.DepthStore = RHI::StoreOp::Store;
	pass.DebugName = "Glass shadow transmittance";
	commandList->BeginRenderPass(pass);
	commandList->ClearState();
	EnvMapVulkanProfiler::CountRenderPass(m_Resolution, m_Resolution);
}

void EnvMapVulkanGlassShadowMap::EndTransmittancePass(RHI::CommandList* commandList, const EnvMapVulkanShadowMap& casters, uint32_t layer) const
{
	commandList->EndRenderPass();
	const RHI::TextureSubresourceRange slice(0, 1, layer, 1);
	commandList->SetTextureState(m_Texture.Get(), slice, RHI::ResourceStates::ShaderResource);
	commandList->SetTextureState(casters.GetTexture(), slice, RHI::ResourceStates::ShaderResource);
	commandList->CommitBarriers();
}

// ---- The pipelines

// The mesh vertices (ModelH2M's Vertex and AnimatedVertex), as in the PBR pipelines: a location per attribute
struct MeshAttribute
{
	const char* Name;
	RHI::Format Format;
	uint32_t Offset;
};
static constexpr MeshAttribute MeshAttributes[] = {
	{ "a_Position",    RHI::Format::RGB32_FLOAT,  0 },
	{ "a_Normal",      RHI::Format::RGB32_FLOAT,  12 },
	{ "a_Tangent",     RHI::Format::RGB32_FLOAT,  24 },
	{ "a_Binormal",    RHI::Format::RGB32_FLOAT,  36 },
	{ "a_TexCoord",    RHI::Format::RG32_FLOAT,   48 },
	{ "a_BoneIndices", RHI::Format::RGBA32_SINT,  56 }, // (skinned only)
	{ "a_BoneWeights", RHI::Format::RGBA32_FLOAT, 72 },
};
static constexpr uint32_t StaticVertexStride = 56;
static constexpr uint32_t SkinnedVertexStride = 88;
static constexpr uint32_t InstanceTransformLocation = 7; // Include/MeshInstance.glslh

bool EnvMapVulkanShadowPipeline::Create(const std::string& shaderName, Vertex vertex, const std::vector<uint32_t>& usedLocations,
	const std::vector<RHI::BindingLayout*>& layouts, bool transmittance, bool instanced)
{
	Destroy();
	m_VertexShader = EnvMapVulkanRHI::LoadShader(shaderName, RHI::ShaderType::Vertex);
	// (the depth-only shaders have an empty fragment stage)
	m_FragmentShader = EnvMapVulkanRHI::LoadShader(shaderName, RHI::ShaderType::Fragment);
	if (!m_VertexShader || !m_FragmentShader)
	{
		Destroy();
		return false;
	}
	m_Transmittance = transmittance;
	for (RHI::BindingLayout* layout : layouts)
	{
		m_Layouts.push_back(layout);
	}

	// The model's full vertex (its stride), only the attributes the shader reads, each at its own location
	const uint32_t stride = vertex == Vertex::Skinned ? SkinnedVertexStride : StaticVertexStride;
	std::vector<RHI::VertexAttributeDesc> attributes;
	for (uint32_t location : usedLocations)
	{
		const uint32_t count = vertex == Vertex::Skinned ? 7 : 5;
		if (location >= count)
		{
			Log::GetLogger()->error("{0}: vertex location {1} isn't in the mesh vertex", shaderName, location);
			continue;
		}
		RHI::VertexAttributeDesc attribute;
		attribute.Name = MeshAttributes[location].Name;
		attribute.Format = MeshAttributes[location].Format;
		attribute.Offset = MeshAttributes[location].Offset;
		attribute.ElementStride = stride;
		attribute.Location = location;
		attributes.push_back(attribute);
	}
	// Instanced (the foliage: Include/MeshInstance.glslh): each copy's transform, a mat4 per instance at locations 7 to 10
	if (instanced)
	{
		RHI::VertexAttributeDesc transform;
		transform.Name = "a_InstanceTransform";
		transform.Format = RHI::Format::RGBA32_FLOAT;
		transform.ArraySize = 4;
		transform.BufferIndex = 1;
		transform.ElementStride = (uint32_t)sizeof(glm::mat4);
		transform.IsInstanced = true;
		transform.Location = InstanceTransformLocation;
		attributes.push_back(transform);
	}
	m_VertexInput = RHI::GetDevice()->CreateVertexInputLayout(attributes.data(), (uint32_t)attributes.size(), m_VertexShader.Get());
	return m_VertexInput != nullptr;
}

void EnvMapVulkanShadowPipeline::Destroy()
{
	m_VertexShader = m_FragmentShader = nullptr;
	m_VertexInput = nullptr;
	m_Layouts.clear();
	m_Pipelines.clear(); // (freed after the frames in flight that use them)
}

RHI::GraphicsPipeline* EnvMapVulkanShadowPipeline::Get(float depthBias, float slopeBias)
{
	for (auto it = m_Pipelines.begin(); it != m_Pipelines.end(); ++it)
	{
		if (it->DepthBias == depthBias && it->SlopeBias == slopeBias)
		{
			return it->Pipeline.Get();
		}
	}
	if (!IsValid())
	{
		return nullptr;
	}

	RHI::GraphicsPipelineDesc desc;
	desc.VertexInputLayout = m_VertexInput;
	desc.VS = m_VertexShader;
	desc.FS = m_FragmentShader;
	desc.BindingLayouts = m_Layouts;
	RHI::RasterState& raster = desc.RenderState.RasterState;
	raster.CullMode = RHI::RasterCullMode::None; // thin and open models cast shadows too
	raster.DepthBias = depthBias;
	raster.SlopeScaledDepthBias = slopeBias;
	RHI::DepthStencilState& depth = desc.RenderState.DepthStencilState;
	depth.DepthFunc = RHI::ComparisonFunc::LessOrEqual;
	depth.DepthWriteEnable = !m_Transmittance;
	RHI::FramebufferInfo info;
	info.DepthFormat = RHI::Format::D32;
	if (m_Transmittance)
	{
		// The colors multiply what is there (two panes dim the light twice); the alpha keeps the most frosted
		RHI::BlendState::RenderTarget& multiply = desc.RenderState.BlendState.Targets[0];
		multiply.BlendEnable = true;
		multiply.SrcBlend = RHI::BlendFactor::DstColor;
		multiply.DestBlend = RHI::BlendFactor::Zero;
		multiply.BlendOp = RHI::BlendOp::Add;
		multiply.SrcBlendAlpha = RHI::BlendFactor::One;
		multiply.DestBlendAlpha = RHI::BlendFactor::One;
		multiply.BlendOpAlpha = RHI::BlendOp::Max;
		info.ColorFormats = { RHI::Vulkan::ConvertFormat(EnvMapVulkanGlassShadowMap::Format) };
	}
	Biased biased;
	biased.DepthBias = depthBias;
	biased.SlopeBias = slopeBias;
	biased.Pipeline = RHI::GetDevice()->CreateGraphicsPipeline(desc, info);
	if (!biased.Pipeline)
	{
		Log::GetLogger()->error("{0}: no RHI shadow pipeline", m_VertexShader->GetDesc().DebugName);
	}
	// A few kept (the sun's bias, the local lights', the nearest glass's): a bias being dragged in the UI doesn't pile up
	constexpr size_t Kept = 4;
	if (m_Pipelines.size() >= Kept)
	{
		m_Pipelines.erase(m_Pipelines.begin());
	}
	m_Pipelines.push_back(biased);
	return m_Pipelines.back().Pipeline.Get();
}

// ---- The viewer

void EnvMapVulkanShadowMapViewer::Create()
{
	Destroy();
	RHI::Device* device = RHI::GetDevice();

	// The output: written by the compute shader, sampled by ImGui (ShaderResource between the frames)
	RHI::TextureDesc desc;
	desc.Width = Width;
	desc.Height = Height;
	desc.Format = RHI::Format::RGBA8_UNORM;
	desc.IsStorage = true;
	desc.InitialState = RHI::ResourceStates::ShaderResource;
	desc.KeepInitialState = true;
	desc.DebugName = "Shadow map viewer";
	m_Texture = device->CreateTexture(desc);
	m_View = RHI::Vulkan::GetVkImageView(m_Texture.Get());
	// Cleared to the viewer's background
	EnvMapVulkanUpload::Execute([&](RHI::CommandList* commandList)
	{
		commandList->ClearTextureFloat(m_Texture.Get(), RHI::AllSubresources, RHI::Color(0.1f, 0.1f, 0.1f, 1.0f));
	});

	RHI::SamplerDesc samplerDesc;
	samplerDesc.MipFilter = false;
	samplerDesc.MaxLod = 0.0f;
	samplerDesc.DebugName = "Shadow map viewer";
	m_Sampler = H2M::VulkanShaderH2M::GetSampler(samplerDesc); // shared: not destroyed here

	// ShadowMapView.glsl: the shadow map's layers (binding 0), the output (1), the shared samplers, the settings
	using EnvMapVulkanRHI::SharedSampler;
	RHI::BindingLayoutDesc layout;
	layout.Visibility = RHI::ShaderType::Compute;
	layout.Bindings = {
		RHI::BindingLayoutItem::Make(RHI::ResourceType::Texture, 0),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::StorageTexture, 1),
		RHI::BindingLayoutItem::Make(RHI::ResourceType::DrawConstants, 0, 16),
	};
	EnvMapVulkanRHI::AddSamplers(layout, { SharedSampler::LinearRepeat, SharedSampler::LinearClamp, SharedSampler::NearestClamp, SharedSampler::ShadowCompare });
	m_Layout = device->CreateBindingLayout(layout);

	RHI::ComputePipelineDesc pipeline;
	pipeline.CS = EnvMapVulkanRHI::LoadShader("ShadowMapView", RHI::ShaderType::Compute);
	pipeline.BindingLayouts = { m_Layout };
	m_Pipeline = pipeline.CS && m_Layout ? device->CreateComputePipeline(pipeline) : nullptr;
	m_BoundMap = nullptr;
}

void EnvMapVulkanShadowMapViewer::Record(RHI::CommandList* commandList, const EnvMapVulkanShadowMap& shadowMap, bool cube, uint32_t baseLayer,
	float nearPlane, float farPlane)
{
	if (!IsValid() || !shadowMap.IsValid())
	{
		return;
	}
	// The set of this shadow map (made again when it changed: another map, or the map was recreated)
	if (!m_Set || m_BoundMap != &shadowMap || m_BoundGeneration != shadowMap.GetGeneration())
	{
		using EnvMapVulkanRHI::SharedSampler;
		RHI::BindingSetDesc set;
		RHI::BindingSetItem input = RHI::BindingSetItem::Texture(0, shadowMap.GetTexture());
		input.Dimension = RHI::TextureDimension::Texture2DArray; // all layers, a cube array's faces too
		set.Bindings = { input, RHI::BindingSetItem::StorageTexture(1, m_Texture.Get()), RHI::BindingSetItem::DrawConstants(0, 16) };
		EnvMapVulkanRHI::AddSamplers(set, { SharedSampler::LinearRepeat, SharedSampler::LinearClamp, SharedSampler::NearestClamp, SharedSampler::ShadowCompare });
		m_Set = RHI::GetDevice()->CreateBindingSet(set, m_Layout.Get());
		m_BoundMap = &shadowMap;
		m_BoundGeneration = shadowMap.GetGeneration();
	}
	if (!m_Set)
	{
		return;
	}

	struct Settings
	{
		int32_t Mode;
		int32_t BaseLayer;
		float Near;
		float Far;
	} settings = { cube ? 1 : 0, (int32_t)baseLayer, nearPlane, farPlane };
	// The output written (Storage), then sampled by ImGui again; the shadow map is read in ShaderResource (EndPass)
	EnvMapVulkanStorageScope storage(commandList, { m_Texture.Get() });
	RHI::ComputeState state;
	state.Pipeline = m_Pipeline.Get();
	state.Bindings = { m_Set.Get() };
	commandList->SetComputeState(state);
	commandList->SetDrawConstants(settings);
	commandList->Dispatch((Width + 15) / 16, (Height + 15) / 16, 1);
}

void EnvMapVulkanShadowMapViewer::Destroy()
{
	m_Set = nullptr;
	m_Pipeline = nullptr;
	m_Layout = nullptr;
	m_Texture = nullptr; // freed after the frames in flight, its view with it
	m_Sampler = VK_NULL_HANDLE;
	m_View = VK_NULL_HANDLE;
	m_BoundMap = nullptr;
}
