#include "MaterialBuffer.h"
#include "Upload.h"


#include <algorithm>
#include <cmath>
#include <cstring>


static_assert(sizeof(MaterialBuffer::GPUMaterial) == 96, "std430 layout mismatch with GPUMaterial in Include/GPUMaterial.glslh");

static constexpr uint32_t InitialCapacity = 64; // materials

void MaterialBuffer::Create()
{
	CreateBuffer(InitialCapacity);
}

void MaterialBuffer::Destroy()
{
	DestroyBuffer();
	m_Entries.clear();
	m_Packed.clear();
	m_AverageColors.clear();
}

void MaterialBuffer::CreateBuffer(uint32_t capacity)
{
	RHI::BufferDesc desc;
	desc.ByteSize = (uint64_t)capacity * sizeof(GPUMaterial);
	desc.IsStorageBuffer = true;
	desc.CpuAccess = RHI::CpuAccess::Write;
	desc.DebugName = "Material buffer";
	m_Buffer = RHI::GetDevice()->CreateBuffer(desc);
	m_Capacity = capacity;

	// Every entry has defined values, also the ones no material uses yet (written at once: no frame uses the new buffer yet)
	std::vector<GPUMaterial> defaults(capacity);
	memcpy(RHI::GetDevice()->MapBuffer(m_Buffer.Get(), RHI::CpuAccess::Write), defaults.data(), (size_t)desc.ByteSize);
}

void MaterialBuffer::DestroyBuffer()
{
	m_Buffer = nullptr; // freed after the frames in flight that read it
	m_Capacity = 0;
}

bool MaterialBuffer::Update(TextureTable* textures)
{
	const auto& materials = MaterialLibrary::GetMaterials();
	std::vector<GPUMaterial> entries(materials.size());
	if (textures)
	{
		textures->BeginUse();
	}
	m_Packed.resize(materials.size());
	for (size_t i = 0; i < materials.size(); i++)
	{
		H2M::Ref<Material> material = materials[i];
		material->Get<float>("u_MaterialUniforms.MaterialIndex") = (float)i;
		// Packed again only when something it is packed from changed
		Packed state;
		state.Material = material.Raw();
		const H2M::ByteBuffer values = material->GetUniformStorageBuffer();
		state.Values.assign((const uint8_t*)values.Data, (const uint8_t*)values.Data + values.Size);
		for (uint32_t slot = 0; slot < Material::MapCount; slot++)
		{
			state.Maps[slot] = material->GetMap(slot).Raw();
		}
		state.Surface = (uint32_t)material->GetSurface();
		for (uint32_t value = 0; value < Material::GlassValueCount; value++)
		{
			state.Glass[value] = material->GetGlassValue((Material::GlassValue)value);
		}
		state.Cutoff = material->GetCutoff();
		state.Flip = material->GetFlipHorizontally();
		state.Textures = textures;
		Packed& packed = m_Packed[i];
		if (packed.Material == state.Material && packed.Values == state.Values && packed.Maps == state.Maps && packed.Surface == state.Surface &&
			packed.Glass == state.Glass && packed.Cutoff == state.Cutoff && packed.Flip == state.Flip && packed.Textures == state.Textures)
		{
			entries[i] = packed.Entry;
			if (textures)
			{
				// Its maps keep their elements in the array of all textures (the ones no entry marks are given up)
				for (uint32_t slot : { Material::Albedo, Material::Normal, Material::Roughness,
					Material::Metalness, Material::Emissive })
				{
					const uint32_t index = slot == Material::Albedo ? entries[i].AlbedoMapIndex : slot == Material::Normal ? entries[i].NormalMapIndex :
						slot == Material::Roughness ? entries[i].RoughnessMapIndex : slot == Material::Metalness ? entries[i].MetalnessMapIndex :
						entries[i].EmissiveMapIndex;
					if (index != NoMap)
					{
						textures->GetSlot(material->GetMap(slot));
					}
				}
			}
			continue;
		}
		entries[i] = Pack(material, textures);
		state.Entry = entries[i];
		packed = std::move(state);
	}
	if (textures)
	{
		textures->EndUse();
	}

	bool replaced = false;
	if (entries.size() > m_Capacity)
	{
		const uint32_t capacity = std::max((uint32_t)entries.size(), m_Capacity * 2);
		DestroyBuffer();
		CreateBuffer(capacity);
		m_Entries.clear();
		replaced = true;
	}

	const bool changed = entries.size() != m_Entries.size() ||
		(!entries.empty() && memcmp(entries.data(), m_Entries.data(), entries.size() * sizeof(GPUMaterial)) != 0);
	if (changed)
	{
		if (!entries.empty())
		{
			// Written when the last frame is done (frames in flight: it may still draw with the buffer)
			Upload::WriteBuffer(m_Buffer.Get(), entries.data(), entries.size() * sizeof(GPUMaterial));
		}
		m_Entries = std::move(entries);
	}
	return replaced;
}

MaterialBuffer::GPUMaterial MaterialBuffer::Pack(const H2M::Ref<Material>& materialRef, TextureTable* textures)
{
	H2M::Ref<Material> material = materialRef;
	// A map counts when it is bound and its toggle is on: what the shaders test too (Include/MeshMaterial.glslh)
	auto usedMap = [&](uint32_t slot) -> H2M::Ref<H2M::Texture2D>
	{
		const bool on = material->Get<float>(Material::GetMapToggleName(slot)) > 0.5f;
		return on ? material->GetMap(slot) : H2M::Ref<H2M::Texture2D>();
	};
	const bool packed = material->Get<float>("u_MaterialUniforms.MetalRoughPacked") > 0.5f; // glTF: roughness in G, metalness in B

	GPUMaterial entry;
	entry.AlbedoColor = glm::vec4(material->Get<glm::vec3>("u_MaterialUniforms.AlbedoColor"), 1.0f);
	if (auto map = usedMap(Material::Albedo))
	{
		entry.AlbedoColor = glm::vec4(glm::vec3(GetAverageColor(map, true)), 1.0f);
	}
	if (auto map = usedMap(Material::Emissive))
	{
		entry.Emissive = glm::vec4(glm::vec3(GetAverageColor(map, true)) * material->Get<float>("u_MaterialUniforms.EmissiveIntensity"), 0.0f);
	}
	entry.Metalness = material->Get<float>("u_MaterialUniforms.Metalness");
	if (auto map = usedMap(Material::Metalness))
	{
		const glm::vec4 average = GetAverageColor(map, false);
		entry.Metalness = packed ? average.b : average.r;
	}
	entry.Roughness = material->Get<float>("u_MaterialUniforms.Roughness");
	if (auto map = usedMap(Material::Roughness))
	{
		const glm::vec4 average = GetAverageColor(map, false);
		entry.Roughness = packed ? average.g : average.r;
	}
	entry.Roughness = std::max(entry.Roughness, 0.05f); // as MaterialRoughness in the shaders
	entry.Flags = (material->IsGlass() ? FlagGlass : 0) | (packed ? FlagMetalRoughPacked : 0);
	if (material->IsGlass())
	{
		// What a ray needs to pass through it (the glass shader has these as push constants)
		entry.IOR = std::max(material->GetGlassValue(Material::GlassIOR), 1.0f);
		entry.Thickness = material->GetGlassValue(Material::GlassThickness);
		entry.GlassShadow = (float)material->GetGlassShadowMode();
		entry.Flags |= material->GetGlassValue(Material::GlassSolid) > 0.5f ? FlagGlassSolid : 0;
	}
	if (material->IsCutout())
	{
		// The depth passes' cutout pipelines read it (Include/MeshMaterial.glslh: MaterialCutAway)
		entry.Flags |= FlagCutout;
		entry.Cutoff = material->GetCutoff();
	}
	// Read by the mesh shaders through MaterialIndex (Include/MeshMaterial.glslh, Include/HazelPBR_Fragment.glslh) and by rays
	entry.Flags |= material->IsDisplay() ? FlagDisplay : 0;
	entry.Flags |= material->GetFlipHorizontally() && !material->IsGlass() ? FlagFlipHorizontally : 0;

	// The maps themselves, for a ray hit (as the mesh shaders read them: Include/MeshMaterial.glslh)
	const float tiling = material->Get<float>("u_MaterialUniforms.TilingFactor");
	entry.Tiling = tiling > 0.0f ? tiling : 1.0f;
	entry.EmissiveIntensity = material->Get<float>("u_MaterialUniforms.EmissiveIntensity");
	if (textures)
	{
		auto mapIndex = [&](uint32_t slot)
		{
			auto map = usedMap(slot);
			return map ? textures->GetSlot(map) : NoMap;
		};
		entry.AlbedoMapIndex = mapIndex(Material::Albedo);
		entry.NormalMapIndex = mapIndex(Material::Normal);
		entry.RoughnessMapIndex = mapIndex(Material::Roughness);
		entry.MetalnessMapIndex = mapIndex(Material::Metalness);
		entry.EmissiveMapIndex = mapIndex(Material::Emissive);
	}
	return entry;
}

glm::vec4 MaterialBuffer::GetAverageColor(const H2M::Ref<H2M::Texture2D>& textureRef, bool srgb)
{
	H2M::Ref<H2M::Texture2D> texture = textureRef;
	// By file (the same image as a color map and as a data map averages differently); a texture without a file by itself
	std::string key = texture->GetPath();
	if (key.empty())
	{
		key = std::to_string((uintptr_t)texture.Raw());
	}
	key += srgb ? "|srgb" : "|linear";
	auto cached = m_AverageColors.find(key);
	if (cached != m_AverageColors.end())
	{
		return cached->second;
	}

	// A cooked texture has no pixels here: its average was made when it was cooked
	glm::vec4 average(1.0f);
	if (texture->GetCookedAverageColor(average))
	{
		m_AverageColors[key] = average;
		return average;
	}

	// The pixels the texture was created from (kept by the texture): 8 bits or a float per channel, 4 channels
	const H2M::ByteBuffer pixels = texture->GetWriteableBuffer();
	const uint32_t width = texture->GetWidth(), height = texture->GetHeight();
	const uint64_t pixelCount = (uint64_t)width * height;
	const bool bytes = pixels.Data && pixelCount > 0 && pixels.Size == pixelCount * 4;
	const bool floats = pixels.Data && pixelCount > 0 && pixels.Size == pixelCount * 4 * sizeof(float);
	if (bytes || floats)
	{
		// A grid of up to 128 x 128 samples: plenty for an average
		const uint32_t stepX = std::max(width / 128u, 1u), stepY = std::max(height / 128u, 1u);
		glm::dvec4 sum(0.0);
		uint64_t samples = 0;
		for (uint32_t y = stepY / 2; y < height; y += stepY)
		{
			for (uint32_t x = stepX / 2; x < width; x += stepX)
			{
				const uint64_t index = ((uint64_t)y * width + x) * 4;
				glm::vec4 color;
				if (bytes)
				{
					const uint8_t* p = (const uint8_t*)pixels.Data + index;
					color = glm::vec4(p[0], p[1], p[2], p[3]) / 255.0f;
					if (srgb)
					{
						// sRGB to linear, as the sampler does for a color map (not the alpha)
						for (int c = 0; c < 3; c++)
						{
							color[c] = color[c] <= 0.04045f ? color[c] / 12.92f : std::pow((color[c] + 0.055f) / 1.055f, 2.4f);
						}
					}
				}
				else
				{
					const float* p = (const float*)pixels.Data + index;
					color = glm::vec4(p[0], p[1], p[2], p[3]);
				}
				sum += glm::dvec4(color);
				samples++;
			}
		}
		if (samples > 0)
		{
			average = glm::vec4(sum / (double)samples);
		}
	}
	m_AverageColors[key] = average;
	return average;
}
