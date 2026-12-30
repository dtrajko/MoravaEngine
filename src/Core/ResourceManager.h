#pragma once

#include "Assets/TextureCook.h"
#include "Renderer/Resources/Texture.h"

#include "Material/MaterialLegacy.h"
#include "Texture/MoravaTexture.h"

#include <map>
#include <tuple>


class ResourceManager
{
public:
	static void Init();
	static void Shutdown(); // releases the cached textures, materials and shaders (Application::OnShutdown)
	static void LoadTexture(std::string name, std::string filePath);
	static void LoadTexture(std::string name, std::string filePath, GLenum filter, bool force);
	static void LoadMaterial(std::string name, TextureInfo textureInfo);
	static Ref<MoravaTexture> HotLoadTexture(std::string textureName);
	static Ref<MaterialLegacy> HotLoadMaterial(std::string materialName);

	// Getters
	static inline Ref<MoravaTexture> GetTexture(std::string textureName) { return s_Textures[textureName]; };
	static inline std::map<std::string, Ref<MoravaTexture>>* GetTextures() { return &s_Textures; };
	static inline std::map<std::string, Ref<MaterialLegacy>>* GetMaterials() { return &s_Materials; };
	static inline std::map<std::string, std::string>* GetTextureInfo() { return &s_TextureInfo; };
	static inline std::map<std::string, TextureInfo>* GetMaterialInfo() { return &s_MaterialInfo; };
	static inline std::map<std::string, Ref<MoravaShader>>* GetShaders() { return &s_ShaderCacheByTitle; };

	// Loading Texture2D through the texture cache. A file is loaded once per color space: sRGB (color data, e.g. albedo)
	// and linear (raw data, e.g. roughness) are different GPU formats, so one file can be cached as both. A render texture
	// file (.mrtex, RenderTexture) gives its texture, whose format is its own.
	static Ref<Texture2D> LoadTexture2D(std::string filePath, bool sRGB);
	// A material map: its cooked file when there is one, otherwise the image, with a cook requested for the next time
	static Ref<Texture2D> LoadMaterialMap(const std::string& filePath, TextureCook::MapKind kind);
	// Cooked material maps without their largest levels (TextureCook::GetLevelsToDrop), or whole again: those loaded from here on, and
	// at once those that are loaded (the GPU must be idle). How many were changed: what binds them has to be made again
	static uint32_t SetReducedMaterialMaps(bool reduced);
	// Removes the cached textures nobody else uses any more (only the cache holds them), which frees their GPU memory.
	// The GPU must not be using them: call it when the device is idle. Returns the number of textures released.
	static uint32_t PurgeUnusedTextures2D();

	// The textures loaded now, for the Assets panel: what uses each (not the cache itself), and its size with its mips
	struct LoadedTexture
	{
		std::string Path;
		uint32_t Users = 0;
		uint64_t Bytes = 0;
	};
	static std::vector<LoadedTexture> GetLoadedTextures();

	static void AddShader(std::string name, Ref<MoravaShader> shader);
	static Ref<MoravaShader> GetShader(std::string name);

	// Caching shaders
	static Ref<MoravaShader> CreateOrLoadShader(MoravaShaderSpecification moravaShaderSpecification);

public:
	static float s_MaterialSpecular;
	static float s_MaterialShininess;

private:
	// Asset loading
	static std::map<std::string, std::string> s_TextureInfo;
	static std::map<std::string, TextureInfo> s_MaterialInfo;

	static std::map<std::string, Ref<MoravaTexture>> s_Textures;
	static std::map<std::string, Ref<MaterialLegacy>> s_Materials;

	// Texture cache key: the file (normalized path, see NormalizeTexturePath) and the color space
	struct TextureCacheKey
	{
		std::string Path;
		bool SRGB;
		int CookedKind = -1; // a cooked texture: its use (TextureCook::MapKind), which decides its format; -1 from the source image
		bool operator<(const TextureCacheKey& other) const { return std::tie(Path, SRGB, CookedKind) < std::tie(other.Path, other.SRGB, other.CookedKind); }
	};
	static std::string NormalizeTexturePath(const std::string& filePath);

	static std::map<TextureCacheKey, Ref<Texture2D>> s_HazelTextures2D;

	static std::map<std::string, Ref<MoravaShader>> s_ShaderCacheByTitle;

	static std::map<std::string, Ref<MoravaShader>> s_ShadersCacheByFilepath;

};
