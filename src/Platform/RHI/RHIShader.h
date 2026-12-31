#pragma once

#include "Renderer/Resources/Shader.h"
#include "RHI/GpuFeatures.h"
#include "RHI/RHIBinding.h"

#include <map>
#include <string>
#include <unordered_map>
#include <vector>


/**
 * A shader file of the library (Resources/Shaders) for the RHI's passes, whichever graphics API is behind it
 * (docs/rendering/RHI_Plan.html, W1.3): each stage's binary as the device takes it, SPIR-V on Vulkan, WGSL on WebGPU and DXIL on DirectX 12, and
 * what the engine asks about its bindings (reflected from the SPIR-V on all of them: the shaders are the same files).
 */
class RHIShader : public Shader
{
public:
	explicit RHIShader(const std::string& path, bool forceCompile = false);

	void Reload(bool forceCompile = false) override;

	ShaderBinary GetBinary(RHI::ShaderType stage) const override;
	bool HasSet(uint32_t set) const override { return m_Sets.find(set) != m_Sets.end(); }
	uint32_t GetConstantBufferSize(uint32_t slot, uint32_t set) const override;
	RHI::BindingLayout* GetDeclaredLayout(uint32_t set) const override;

	const std::string& GetName() const override { return m_Name; }
	size_t GetHash() const override;
	// The draw constants blocks, with their members' places
	const std::unordered_map<std::string, ShaderBuffer>& GetShaderBuffers() const override { return m_Buffers; }

	// An array of textures without a size ("texture2D u_Textures[]"): the elements its layout has (a bindless table)
	static constexpr uint32_t BindlessArraySize = 2048;

	// Shader::DeclareSharedSetLayout: a shader whose set has exactly the bindings of a declared layout uses it; one that
	// differs has none (GetDeclaredLayout is null)
	static void DeclareSetLayout(uint32_t set, RHI::BindingLayout* layout);
	static void ClearDeclaredLayouts();

	// The compilers, which the editor gives (Assets/ShaderCompile); a player has none: it reads what a pack or the cache holds.
	// One stage's GLSL to SPIR-V, to WGSL and to DXIL (null: a build without WebGPU or DirectX 12), for a level of the renderer
	// (Basic: RENDERER_BASIC is defined in the shader)
	using SPIRVCompiler = bool (*)(const std::string& source, RHI::ShaderType stage, const std::string& path, RHI::RendererLevel level, std::vector<uint32_t>& spirv, std::string& error);
	using TextCompiler = bool (*)(const std::string& source, RHI::ShaderType stage, const std::string& path, RHI::RendererLevel level, std::string& compiled, std::string& error);
	static void SetCompilers(SPIRVCompiler spirv, TextCompiler wgsl, TextCompiler dxil);
	// A shader file's SPIR-V per stage, as a pack holds it: from the cache or compiled. Needs no device. False: error says why
	static bool Cook(const std::string& path, std::vector<uint8_t>& bytes, std::string& error, RHI::RendererLevel level = RHI::GetRendererLevel());
	// Whether the shader is another one at the Basic level (it or an include asks for RENDERER_BASIC): it has a second cached file
	// and a second entry in a pack, named so
	static bool HasBasicVariant(const std::string& path);
	static std::string GetBasicPackName(const std::string& path);
	// Whether the shader is only for GPUs with ray tracing, which have Vulkan 1.2: the others are compiled for 1.1
	static bool NeedsVulkan12(const std::string& path);
	// Puts the stages' WGSL (GetWGSL) or DXIL (GetDXIL) behind what Cook made: the pack of a game on WebGPU or DirectX 12, which
	// needs both (the bindings are read from the SPIR-V)
	static void CookCompiled(const std::map<RHI::ShaderType, std::string>& stages, std::vector<uint8_t>& bytes);
	// A shader file's WGSL per stage, for WebGPU: from the mounted pack, else from the cache or compiled. Can run on several threads. False: error says why
	static bool GetWGSL(const std::string& path, std::map<RHI::ShaderType, std::string>& stages, std::string& error, RHI::RendererLevel level = RHI::GetRendererLevel());
	// The same with DXIL (its bytes), for DirectX 12
	static bool GetDXIL(const std::string& path, std::map<RHI::ShaderType, std::string>& stages, std::string& error, RHI::RendererLevel level = RHI::GetRendererLevel());

	// The old graphics APIs' (the RHI's passes bind their own binding sets)
	void Bind() override {}
	uint32_t GetRendererID() const override { return 0; }
	void SetUniformBuffer(const std::string&, const void*, uint32_t) override {}
	void SetUniform(const std::string&, float) override {}
	void SetUniform(const std::string&, uint32_t) override {}
	void SetUniform(const std::string&, int) override {}
	void SetUniform(const std::string&, const glm::vec2&) override {}
	void SetUniform(const std::string&, const glm::vec3&) override {}
	void SetUniform(const std::string&, const glm::vec4&) override {}
	void SetUniform(const std::string&, const glm::mat3&) override {}
	void SetUniform(const std::string&, const glm::mat4&) override {}
	void SetFloat(const std::string&, float) override {}
	void SetUInt(const std::string&, uint32_t) override {}
	void SetInt(const std::string&, int) override {}
	void SetFloat2(const std::string&, const glm::vec2&) override {}
	void SetFloat3(const std::string&, const glm::vec3&) override {}
	void SetFloat4(const std::string&, const glm::vec4&) override {}
	void SetMat4(const std::string&, const glm::mat4&) override {}
	void SetMat4FromRenderThread(const std::string&, const glm::mat4&, bool = true) override {}
	void SetIntArray(const std::string&, int*, uint32_t) override {}
	const std::unordered_map<std::string, ShaderResourceDeclaration>& GetResources() const override;
	void AddShaderReloadedCallback(const ShaderReloadedCallback&) override {}

private:
	using StageWords = std::map<RHI::ShaderType, std::vector<uint32_t>>;

	enum class BindingKind
	{
		ConstantBuffer,
		Texture,         // without a sampler ("texture2D"), read with a shared one (Include/Samplers.glslh)
		CombinedTexture, // with its own ("sampler2D")
		Sampler,
		StorageBuffer,
		StorageTexture,
		AccelStruct,
	};
	struct Binding
	{
		BindingKind Kind = BindingKind::ConstantBuffer;
		uint32_t ArraySize = 1;
		bool IsBindless = false;
		uint32_t ByteSize = 0; // a constant buffer's
	};
	using BindingSetBindings = std::map<uint32_t, Binding>; // by slot

	// A stage each from the cache ("<shader>.<cachedAs>.frag.<extension>", which begins with the version's line), or compiled and put there
	static bool GetCompiled(const std::string& path, std::map<RHI::ShaderType, std::string>& stages, TextCompiler compiler, const std::string& cachedAs,
		const std::string& extension, const std::string& version, const std::string& rhi, RHI::RendererLevel level, std::string& error);
	static bool GetSPIRV(const std::string& path, StageWords& stages, bool forceCompile, RHI::RendererLevel level, std::string& error);
	static bool ReadPacked(const std::string& path, std::vector<uint8_t>& bytes); // the entry for this run's level
	static bool ReadCooked(const std::vector<uint8_t>& bytes, StageWords& stages, std::map<RHI::ShaderType, std::string>* compiled = nullptr);
	static bool GetPacked(const std::string& path, std::map<RHI::ShaderType, std::string>& stages, const char* what, std::string& error);
	static std::string Describe(const BindingSetBindings& bindings);
	static RHI::BindingLayoutHandle FindDeclaredLayout(uint32_t set, const BindingSetBindings& bindings);
	void Reflect(RHI::ShaderType stage, const std::vector<uint32_t>& words);

	std::string m_Path;
	std::string m_Name; // the file's, without its extension
	StageWords m_SPIRV;
	// WebGPU's WGSL or DirectX 12's DXIL, made when a stage is first asked for: not every shader of the library has it yet
	mutable std::map<RHI::ShaderType, std::string> m_Compiled;
	mutable bool m_IsCompiled = false;

	std::map<uint32_t, BindingSetBindings> m_Sets;
	std::map<uint32_t, RHI::BindingLayoutHandle> m_DeclaredLayouts; // of the sets that use one (kept alive)
	std::unordered_map<std::string, ShaderBuffer> m_Buffers;
};
