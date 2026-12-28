#include "RHI/RHIDevice.h"

#include "Core/Log.h"

#if defined(GRAPHICS_API_D3D12)
#include "RHI/D3D12/D3D12BuiltinShaders.h"
#endif

#include <cstring>
#include <string>


namespace RHI
{
	// The compute shader of the test, as SPIR-V (glslc --target-env=vulkan1.2 -O; the shader library gives the others):
	//
	//   #version 450
	//   layout(local_size_x = 64) in;
	//   layout(set = 0, binding = 0) buffer Values { uint v[]; };
	//   layout(push_constant) uniform DrawConstants { uint Scale; } u_Constants;
	//   void main()
	//   {
	//       uint i = gl_GlobalInvocationID.x;
	//       v[i] = i * u_Constants.Scale;
	//   }
	static const uint32_t s_ComputeSPIRV[] = {
		0x07230203, 0x00010500, 0x000d000b, 0x00000024, 0x00000000, 0x00020011, 0x00000001, 0x0006000b,
		0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e, 0x00000000, 0x0003000e, 0x00000000, 0x00000001,
		0x0008000f, 0x00000005, 0x00000004, 0x6e69616d, 0x00000000, 0x0000000b, 0x00000013, 0x0000001a,
		0x00060010, 0x00000004, 0x00000011, 0x00000040, 0x00000001, 0x00000001, 0x00040047, 0x0000000b,
		0x0000000b, 0x0000001c, 0x00040047, 0x00000010, 0x00000006, 0x00000004, 0x00030047, 0x00000011,
		0x00000002, 0x00050048, 0x00000011, 0x00000000, 0x00000023, 0x00000000, 0x00040047, 0x00000013,
		0x00000021, 0x00000000, 0x00040047, 0x00000013, 0x00000022, 0x00000000, 0x00030047, 0x00000018,
		0x00000002, 0x00050048, 0x00000018, 0x00000000, 0x00000023, 0x00000000, 0x00040047, 0x00000023,
		0x0000000b, 0x00000019, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00040015,
		0x00000006, 0x00000020, 0x00000000, 0x00040017, 0x00000009, 0x00000006, 0x00000003, 0x00040020,
		0x0000000a, 0x00000001, 0x00000009, 0x0004003b, 0x0000000a, 0x0000000b, 0x00000001, 0x0004002b,
		0x00000006, 0x0000000c, 0x00000000, 0x00040020, 0x0000000d, 0x00000001, 0x00000006, 0x0003001d,
		0x00000010, 0x00000006, 0x0003001e, 0x00000011, 0x00000010, 0x00040020, 0x00000012, 0x0000000c,
		0x00000011, 0x0004003b, 0x00000012, 0x00000013, 0x0000000c, 0x00040015, 0x00000014, 0x00000020,
		0x00000001, 0x0004002b, 0x00000014, 0x00000015, 0x00000000, 0x0003001e, 0x00000018, 0x00000006,
		0x00040020, 0x00000019, 0x00000009, 0x00000018, 0x0004003b, 0x00000019, 0x0000001a, 0x00000009,
		0x00040020, 0x0000001b, 0x00000009, 0x00000006, 0x00040020, 0x0000001f, 0x0000000c, 0x00000006,
		0x0004002b, 0x00000006, 0x00000021, 0x00000040, 0x0004002b, 0x00000006, 0x00000022, 0x00000001,
		0x0006002c, 0x00000009, 0x00000023, 0x00000021, 0x00000022, 0x00000022, 0x00050036, 0x00000002,
		0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x00050041, 0x0000000d, 0x0000000e,
		0x0000000b, 0x0000000c, 0x0004003d, 0x00000006, 0x0000000f, 0x0000000e, 0x00050041, 0x0000001b,
		0x0000001c, 0x0000001a, 0x00000015, 0x0004003d, 0x00000006, 0x0000001d, 0x0000001c, 0x00050084,
		0x00000006, 0x0000001e, 0x0000000f, 0x0000001d, 0x00060041, 0x0000001f, 0x00000020, 0x00000013,
		0x00000015, 0x0000000f, 0x0003003e, 0x00000020, 0x0000001e, 0x000100fd, 0x00010038,
	};

	// The same as WGSL, for WebGPU (Tint's, from the SPIR-V of the same source with the draw constants as a uniform buffer
	// in set 3, binding 127: RHI/WebGPU/WebGPUPipeline.h)
	static const char s_ComputeWGSL[] = R"(diagnostic(off, derivative_uniformity);

struct tint_symbol_1 {
  tint_symbol : array<u32>,
}

@group(0u) @binding(0u) var<storage, read_write> v : tint_symbol_1;

struct tint_symbol_3 {
  tint_symbol_2 : u32,
}

@group(3u) @binding(127u) var<uniform> v_1 : tint_symbol_3;

@compute @workgroup_size(64u, 1u, 1u)
fn main(@builtin(global_invocation_id) v_2 : vec3<u32>) {
  let v_3 = v_2.x;
  v.tint_symbol[v_3] = (v_3 * v_1.tint_symbol_2);
}
)";

	// The draw of the test: a vertex buffer's positions, a texture's color times the draw constants (--target-env=vulkan1.2 -O)
	//
	//   layout(location = 0) in vec2 a_Position;
	//   void main() { gl_Position = vec4(a_Position, 0.5, 1.0); }
	//
	//   layout(set = 0, binding = 0) uniform texture2D u_Texture;
	//   layout(set = 0, binding = 1) uniform sampler u_Sampler;
	//   layout(push_constant) uniform DrawConstants { vec4 Scale; } u_Constants;
	//   layout(location = 0) out vec4 o_Color;
	//   void main() { o_Color = texture(sampler2D(u_Texture, u_Sampler), vec2(0.5)) * u_Constants.Scale; }
	static const uint32_t s_VertexSPIRV[] = {
		0x07230203, 0x00010500, 0x000d000b, 0x0000001b, 0x00000000, 0x00020011, 0x00000001, 0x0006000b,
		0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e, 0x00000000, 0x0003000e, 0x00000000, 0x00000001,
		0x0007000f, 0x00000000, 0x00000004, 0x6e69616d, 0x00000000, 0x0000000d, 0x00000012, 0x00030047,
		0x0000000b, 0x00000002, 0x00050048, 0x0000000b, 0x00000000, 0x0000000b, 0x00000000, 0x00050048,
		0x0000000b, 0x00000001, 0x0000000b, 0x00000001, 0x00050048, 0x0000000b, 0x00000002, 0x0000000b,
		0x00000003, 0x00050048, 0x0000000b, 0x00000003, 0x0000000b, 0x00000004, 0x00040047, 0x00000012,
		0x0000001e, 0x00000000, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00030016,
		0x00000006, 0x00000020, 0x00040017, 0x00000007, 0x00000006, 0x00000004, 0x00040015, 0x00000008,
		0x00000020, 0x00000000, 0x0004002b, 0x00000008, 0x00000009, 0x00000001, 0x0004001c, 0x0000000a,
		0x00000006, 0x00000009, 0x0006001e, 0x0000000b, 0x00000007, 0x00000006, 0x0000000a, 0x0000000a,
		0x00040020, 0x0000000c, 0x00000003, 0x0000000b, 0x0004003b, 0x0000000c, 0x0000000d, 0x00000003,
		0x00040015, 0x0000000e, 0x00000020, 0x00000001, 0x0004002b, 0x0000000e, 0x0000000f, 0x00000000,
		0x00040017, 0x00000010, 0x00000006, 0x00000002, 0x00040020, 0x00000011, 0x00000001, 0x00000010,
		0x0004003b, 0x00000011, 0x00000012, 0x00000001, 0x0004002b, 0x00000006, 0x00000014, 0x3f000000,
		0x0004002b, 0x00000006, 0x00000015, 0x3f800000, 0x00040020, 0x00000019, 0x00000003, 0x00000007,
		0x00050036, 0x00000002, 0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x0004003d,
		0x00000010, 0x00000013, 0x00000012, 0x00050051, 0x00000006, 0x00000016, 0x00000013, 0x00000000,
		0x00050051, 0x00000006, 0x00000017, 0x00000013, 0x00000001, 0x00070050, 0x00000007, 0x00000018,
		0x00000016, 0x00000017, 0x00000014, 0x00000015, 0x00050041, 0x00000019, 0x0000001a, 0x0000000d,
		0x0000000f, 0x0003003e, 0x0000001a, 0x00000018, 0x000100fd, 0x00010038,
	};
	static const uint32_t s_FragmentSPIRV[] = {
		0x07230203, 0x00010500, 0x000d000b, 0x00000021, 0x00000000, 0x00020011, 0x00000001, 0x0006000b,
		0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e, 0x00000000, 0x0003000e, 0x00000000, 0x00000001,
		0x0009000f, 0x00000004, 0x00000004, 0x6e69616d, 0x00000000, 0x00000009, 0x0000000c, 0x00000010,
		0x0000001a, 0x00030010, 0x00000004, 0x00000007, 0x00040047, 0x00000009, 0x0000001e, 0x00000000,
		0x00040047, 0x0000000c, 0x00000021, 0x00000000, 0x00040047, 0x0000000c, 0x00000022, 0x00000000,
		0x00040047, 0x00000010, 0x00000021, 0x00000001, 0x00040047, 0x00000010, 0x00000022, 0x00000000,
		0x00030047, 0x00000018, 0x00000002, 0x00050048, 0x00000018, 0x00000000, 0x00000023, 0x00000000,
		0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00030016, 0x00000006, 0x00000020,
		0x00040017, 0x00000007, 0x00000006, 0x00000004, 0x00040020, 0x00000008, 0x00000003, 0x00000007,
		0x0004003b, 0x00000008, 0x00000009, 0x00000003, 0x00090019, 0x0000000a, 0x00000006, 0x00000001,
		0x00000000, 0x00000000, 0x00000000, 0x00000001, 0x00000000, 0x00040020, 0x0000000b, 0x00000000,
		0x0000000a, 0x0004003b, 0x0000000b, 0x0000000c, 0x00000000, 0x0002001a, 0x0000000e, 0x00040020,
		0x0000000f, 0x00000000, 0x0000000e, 0x0004003b, 0x0000000f, 0x00000010, 0x00000000, 0x0003001b,
		0x00000012, 0x0000000a, 0x00040017, 0x00000014, 0x00000006, 0x00000002, 0x0004002b, 0x00000006,
		0x00000015, 0x3f000000, 0x0005002c, 0x00000014, 0x00000016, 0x00000015, 0x00000015, 0x0003001e,
		0x00000018, 0x00000007, 0x00040020, 0x00000019, 0x00000009, 0x00000018, 0x0004003b, 0x00000019,
		0x0000001a, 0x00000009, 0x00040015, 0x0000001b, 0x00000020, 0x00000001, 0x0004002b, 0x0000001b,
		0x0000001c, 0x00000000, 0x00040020, 0x0000001d, 0x00000009, 0x00000007, 0x00050036, 0x00000002,
		0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x0004003d, 0x0000000a, 0x0000000d,
		0x0000000c, 0x0004003d, 0x0000000e, 0x00000011, 0x00000010, 0x00050056, 0x00000012, 0x00000013,
		0x0000000d, 0x00000011, 0x00050057, 0x00000007, 0x00000017, 0x00000013, 0x00000016, 0x00050041,
		0x0000001d, 0x0000001e, 0x0000001a, 0x0000001c, 0x0004003d, 0x00000007, 0x0000001f, 0x0000001e,
		0x00050085, 0x00000007, 0x00000020, 0x00000017, 0x0000001f, 0x0003003e, 0x00000009, 0x00000020,
		0x000100fd, 0x00010038,
	};
	// (WebGPU's vertex shader also multiplies y by the constant the backend sets for the viewport's direction)
	static const char s_VertexWGSL[] = R"(diagnostic(off, derivative_uniformity);

@id(1000) override v : f32 = 1.0f;

struct tint_symbol_4 {
  tint_symbol : vec4<f32>,
  tint_symbol_1 : f32,
  tint_symbol_2 : array<f32, 1u>,
  tint_symbol_3 : array<f32, 1u>,
}

var<private> v_1 : tint_symbol_4;

fn main_inner(v_2 : vec2<f32>) {
  v_1.tint_symbol = vec4<f32>(v_2.x, v_2.y, 0.5f, 1.0f);
  let v_3 = &(v_1.tint_symbol);
  (*(v_3)).y = ((*(v_3)).y * v);
}

@vertex
fn main(@location(0u) v_4 : vec2<f32>) -> @builtin(position) vec4<f32> {
  main_inner(v_4);
  return v_1.tint_symbol;
}
)";
	static const char s_FragmentWGSL[] = R"(diagnostic(off, derivative_uniformity);

var<private> v : vec4<f32>;

@group(0u) @binding(0u) var v_1 : texture_2d<f32>;

@group(0u) @binding(1u) var v_2 : sampler;

struct tint_symbol_1 {
  tint_symbol : vec4<f32>,
}

@group(3u) @binding(127u) var<uniform> v_3 : tint_symbol_1;

fn main_inner() {
  v = (textureSample(v_1, v_2, vec2<f32>(0.5f)) * v_3.tint_symbol);
}

@fragment
fn main() -> @location(0u) vec4<f32> {
  main_inner();
  return v;
}
)";

	// (DirectX 12's DXIL: RHI/D3D12/Shaders)
	static ShaderHandle MakeShader(Device* device, ShaderType type, const uint32_t* spirv, size_t spirvSize, const char* wgsl)
	{
		ShaderDesc desc;
		desc.ShaderType = type;
		desc.DebugName = "RHI self-test";
#if defined(GRAPHICS_API_D3D12)
		if (device->GetGraphicsAPI() == GraphicsAPI::D3D12)
		{
			return type == ShaderType::Vertex ? device->CreateShader(desc, D3D12::s_SelfTest_VS, sizeof(D3D12::s_SelfTest_VS)) :
				type == ShaderType::Fragment ? device->CreateShader(desc, D3D12::s_SelfTest_PS, sizeof(D3D12::s_SelfTest_PS)) :
				device->CreateShader(desc, D3D12::s_SelfTest_CS, sizeof(D3D12::s_SelfTest_CS));
		}
#endif
		const bool webgpu = device->GetGraphicsAPI() == GraphicsAPI::WEBGPU;
		return device->CreateShader(desc, webgpu ? (const void*)wgsl : (const void*)spirv, webgpu ? std::strlen(wgsl) : spirvSize);
	}

	// The clip space's upper half on Vulkan (y from -1 to 0) drawn into 8 x 8 textures, with a plain and with a flipped viewport,
	// and read back: red has to be the top half of the first and the bottom half of the second on every backend. The third is the
	// second drawn into a multisampled texture, resolved by the pass, by an indirect draw. Checks render passes, vertex buffers,
	// draws from a first vertex, binding sets with textures and samplers, draw constants, the viewports' direction, resolves and
	// staging textures. Returns what is wrong (empty: nothing)
	static std::string TestDraw(Device* device)
	{
		constexpr uint32_t Size = 8, Pictures = 3, FirstVertex = 3;
		static const char* const names[Pictures] = { "a plain viewport", "a flipped viewport", "an indirect draw's resolved picture" };
		// (Before FirstVertex a triangle that would color the wrong half)
		const float positions[] = { -1.0f, 1.0f, 1.0f, 1.0f, -1.0f, 0.0f, -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 0.0f, -1.0f, 0.0f, 1.0f, -1.0f, 1.0f, 0.0f };
		BufferDesc bufferDesc;
		bufferDesc.ByteSize = sizeof(positions);
		bufferDesc.IsVertexBuffer = true;
		bufferDesc.DebugName = "RHI self-test vertices";
		BufferHandle vertices = device->CreateBuffer(bufferDesc);

		TextureDesc textureDesc;
		textureDesc.Width = textureDesc.Height = Size;
		textureDesc.Format = Format::RGBA8_UNORM;
		textureDesc.DebugName = "RHI self-test white";
		TextureHandle white = device->CreateTexture(textureDesc);
		textureDesc.DebugName = "RHI self-test target";
		textureDesc.IsRenderTarget = true;
		TextureHandle targets[Pictures];
		StagingTextureHandle readbacks[Pictures];
		bool isMade = true;
		for (uint32_t i = 0; i < Pictures; i++)
		{
			targets[i] = device->CreateTexture(textureDesc);
			readbacks[i] = device->CreateStagingTexture(textureDesc, CpuAccess::Read);
			isMade = isMade && targets[i] && readbacks[i];
		}
		textureDesc.DebugName = "RHI self-test multisampled";
		textureDesc.SampleCount = 4;
		textureDesc.Dimension = TextureDimension::Texture2DMS;
		TextureHandle multisampled = device->CreateTexture(textureDesc);
		bufferDesc = BufferDesc();
		bufferDesc.ByteSize = sizeof(DrawIndirectArguments);
		bufferDesc.IsDrawIndirectArgs = true;
		bufferDesc.DebugName = "RHI self-test draw arguments";
		BufferHandle arguments = device->CreateBuffer(bufferDesc);
		SamplerHandle sampler = device->CreateSampler(SamplerDesc());

		BindingLayoutDesc layoutDesc;
		layoutDesc.Visibility = ShaderType::Fragment;
		layoutDesc.Bindings = { BindingLayoutItem::Make(ResourceType::Texture, 0), BindingLayoutItem::Make(ResourceType::Sampler, 1),
			BindingLayoutItem::Make(ResourceType::DrawConstants, 0, 4 * sizeof(float)) };
		BindingLayoutHandle layout = device->CreateBindingLayout(layoutDesc);
		BindingSetDesc setDesc;
		setDesc.Bindings = { BindingSetItem::Texture(0, white.Get()), BindingSetItem::Sampler(1, sampler.Get()), BindingSetItem::DrawConstants(0, 4 * sizeof(float)) };
		BindingSetHandle set = layout && white && sampler ? device->CreateBindingSet(setDesc, layout.Get()) : nullptr;

		GraphicsPipelineDesc pipelineDesc;
		pipelineDesc.VS = MakeShader(device, ShaderType::Vertex, s_VertexSPIRV, sizeof(s_VertexSPIRV), s_VertexWGSL);
		pipelineDesc.FS = MakeShader(device, ShaderType::Fragment, s_FragmentSPIRV, sizeof(s_FragmentSPIRV), s_FragmentWGSL);
		VertexAttributeDesc attribute;
		attribute.Name = "a_Position";
		attribute.Format = Format::RG32_FLOAT;
		attribute.ElementStride = 2 * sizeof(float);
		pipelineDesc.VertexInputLayout = device->CreateVertexInputLayout(&attribute, 1, pipelineDesc.VS.Get());
		pipelineDesc.RenderState.RasterState.CullMode = RasterCullMode::None;
		pipelineDesc.RenderState.DepthStencilState.DepthTestEnable = false;
		pipelineDesc.RenderState.DepthStencilState.DepthWriteEnable = false;
		pipelineDesc.BindingLayouts = { layout };
		FramebufferInfo framebuffer;
		framebuffer.ColorFormats = { Format::RGBA8_UNORM };
		GraphicsPipelineHandle pipeline = pipelineDesc.VS && pipelineDesc.FS && layout ? device->CreateGraphicsPipeline(pipelineDesc, framebuffer) : nullptr;
		framebuffer.SampleCount = 4;
		GraphicsPipelineHandle multisampledPipeline = pipeline ? device->CreateGraphicsPipeline(pipelineDesc, framebuffer) : nullptr;
		if (!vertices || !arguments || !set || !pipeline || !multisampledPipeline || !multisampled || !isMade)
		{
			return "the draw's resources or pipeline not made";
		}

		CommandListHandle commandList = device->CreateCommandList();
		commandList->Open();
		commandList->WriteBuffer(vertices.Get(), positions, sizeof(positions));
		commandList->SetBufferState(vertices.Get(), ResourceStates::VertexBuffer);
		DrawIndirectArguments indirect;
		indirect.VertexCount = 6;
		indirect.StartVertexLocation = FirstVertex;
		commandList->WriteBuffer(arguments.Get(), &indirect, sizeof(indirect));
		commandList->SetBufferState(arguments.Get(), ResourceStates::IndirectArgument);
		commandList->BeginTrackingTextureState(multisampled.Get(), AllSubresources, ResourceStates::Unknown);
		commandList->SetTextureState(multisampled.Get(), AllSubresources, ResourceStates::RenderTarget);
		commandList->BeginTrackingTextureState(white.Get(), AllSubresources, ResourceStates::Unknown);
		commandList->ClearTextureFloat(white.Get(), AllSubresources, Color(1.0f, 1.0f, 1.0f, 1.0f));
		commandList->SetTextureState(white.Get(), AllSubresources, ResourceStates::ShaderResource);
		for (uint32_t i = 0; i < Pictures; i++)
		{
			const bool isIndirect = i == 2;
			commandList->BeginTrackingTextureState(targets[i].Get(), AllSubresources, ResourceStates::Unknown);
			if (isIndirect)
			{
				// (What isn't resolved stays green. And Dawn on Direct3D 12 resolves into a texture nothing was written to yet, which Direct3D's debug layer takes for an error)
				commandList->ClearTextureFloat(targets[i].Get(), AllSubresources, Color(0.0f, 1.0f, 0.0f, 1.0f));
			}
			commandList->SetTextureState(targets[i].Get(), AllSubresources, ResourceStates::RenderTarget);
			commandList->CommitBarriers();
			RenderPassDesc pass;
			pass.DebugName = "RHI self-test";
			pass.ColorTargets.resize(1);
			pass.ColorTargets[0].Attachment.Texture = isIndirect ? multisampled.Get() : targets[i].Get();
			pass.ColorTargets[0].Resolve.Texture = isIndirect ? targets[i].Get() : nullptr;
			pass.ColorTargets[0].ClearColor = Color(0.0f, 0.0f, 1.0f, 1.0f);
			commandList->BeginRenderPass(pass);
			GraphicsState state;
			state.Pipeline = isIndirect ? multisampledPipeline.Get() : pipeline.Get();
			state.IndirectParams = isIndirect ? arguments.Get() : nullptr;
			state.Bindings = { set.Get() };
			state.VertexBuffers = { { vertices.Get(), 0, 0 } };
			Viewport viewport;
			viewport.MaxX = (float)Size;
			(i == 0 ? viewport.MaxY : viewport.MinY) = (float)Size;
			state.Viewport.Viewports = { viewport };
			Rect scissor;
			scissor.MaxX = scissor.MaxY = (int32_t)Size;
			state.Viewport.ScissorRects = { scissor };
			commandList->SetGraphicsState(state);
			commandList->SetDrawConstants(Color(1.0f, 0.0f, 0.0f, 1.0f));
			DrawArguments draw;
			draw.VertexCount = 6;
			draw.StartVertexLocation = FirstVertex;
			isIndirect ? commandList->DrawIndirect(0) : commandList->Draw(draw);
			commandList->EndRenderPass();
			commandList->SetTextureState(targets[i].Get(), AllSubresources, ResourceStates::CopySource);
			commandList->CommitBarriers();
			commandList->CopyTexture(readbacks[i].Get(), TextureRegion(), targets[i].Get(), TextureRegion());
		}
		commandList->Close();
		device->ExecuteCommandList(commandList.Get());
		device->WaitForIdle();

		for (uint32_t i = 0; i < Pictures; i++)
		{
			size_t rowPitch = 0;
			const uint8_t* mapped = (const uint8_t*)device->MapStagingTexture(readbacks[i].Get(), TextureRegion(), CpuAccess::Read, &rowPitch);
			if (!mapped)
			{
				return "the draw's picture can't be mapped";
			}
			for (uint32_t y = 0; y < Size; y++)
			{
				const bool red = (y < Size / 2) == (i == 0);
				for (uint32_t x = 0; x < Size; x++)
				{
					const uint8_t* texel = mapped + y * rowPitch + x * 4;
					if (texel[0] != (red ? 255 : 0) || texel[1] != 0 || texel[2] != (red ? 0 : 255) || texel[3] != 255)
					{
						device->UnmapStagingTexture(readbacks[i].Get());
						return std::string(names[i]) + ": texel (" + std::to_string(x) + ", " + std::to_string(y) + ") should be " + (red ? "red" : "blue");
					}
				}
			}
			device->UnmapStagingTexture(readbacks[i].Get());
		}
		return {};
	}

	bool SelfTest()
	{
		Device* device = GetDevice();
		if (!device)
		{
			return true;
		}
		auto fail = [](const std::string& what)
		{
			Log::GetLogger()->error("RHI self-test failed: {0}", what);
			return false;
		};
		constexpr uint32_t Count = 256;           // values: the first half computed, the second cleared and partly written
		constexpr uint32_t Half = Count / 2;
		constexpr uint32_t Scale = 3;
		constexpr uint32_t IndirectScale = 5;     // (a second dispatch, by arguments in a buffer: its half is read back after the rest)
		constexpr uint32_t Cleared = 0x12345678u;
		constexpr uint32_t WrittenAt = 200;       // (in the second half)
		const uint32_t written[4] = { 11, 22, 33, 44 };

		BufferDesc bufferDesc;
		bufferDesc.ByteSize = Count * sizeof(uint32_t);
		bufferDesc.IsStorageBuffer = true;
		bufferDesc.DebugName = "RHI self-test values";
		BufferHandle values = device->CreateBuffer(bufferDesc);
		bufferDesc.IsStorageBuffer = false;
		bufferDesc.CpuAccess = CpuAccess::Read;
		bufferDesc.ByteSize = (Count + Half) * sizeof(uint32_t);
		bufferDesc.DebugName = "RHI self-test readback";
		BufferHandle readback = device->CreateBuffer(bufferDesc);
		bufferDesc = BufferDesc();
		bufferDesc.ByteSize = sizeof(DispatchIndirectArguments);
		bufferDesc.IsDrawIndirectArgs = true;
		bufferDesc.DebugName = "RHI self-test dispatch arguments";
		BufferHandle arguments = device->CreateBuffer(bufferDesc);

		ShaderHandle shader = MakeShader(device, ShaderType::Compute, s_ComputeSPIRV, sizeof(s_ComputeSPIRV), s_ComputeWGSL);
		BindingLayoutDesc layoutDesc;
		layoutDesc.Visibility = ShaderType::Compute;
		layoutDesc.Bindings = { BindingLayoutItem::Make(ResourceType::StorageBuffer, 0), BindingLayoutItem::Make(ResourceType::DrawConstants, 0, sizeof(uint32_t)) };
		BindingLayoutHandle layout = device->CreateBindingLayout(layoutDesc);
		BindingSetDesc setDesc;
		setDesc.Bindings = { BindingSetItem::StorageBuffer(0, values.Get()), BindingSetItem::DrawConstants(0, sizeof(uint32_t)) };
		BindingSetHandle set = layout ? device->CreateBindingSet(setDesc, layout.Get()) : nullptr;
		ComputePipelineDesc pipelineDesc;
		pipelineDesc.CS = shader;
		pipelineDesc.BindingLayouts = { layout };
		ComputePipelineHandle pipeline = shader && layout ? device->CreateComputePipeline(pipelineDesc) : nullptr;
		if (!values || !readback || !arguments || !set || !pipeline)
		{
			return fail("its buffers, shader, binding layout and set, or compute pipeline not made");
		}

		// Two small textures: one cleared and copied into the other (the validation layer checks them: textures aren't read
		// back yet)
		TextureDesc textureDesc;
		textureDesc.Width = textureDesc.Height = 4;
		textureDesc.Format = Format::RGBA8_UNORM;
		textureDesc.DebugName = "RHI self-test texture";
		TextureHandle source = device->CreateTexture(textureDesc);
		TextureHandle copy = device->CreateTexture(textureDesc);

		TimerQueryHandle timer = device->QueryFeatureSupport(Feature::TimerQueries) ? device->CreateTimerQuery() : nullptr;
		EventQueryHandle event = device->CreateEventQuery();

		CommandListParameters params;
		params.DebugName = "RHI self-test";
		CommandListHandle commandList = device->CreateCommandList(params);
		commandList->Open();
		commandList->BeginMarker("RHI self-test");
		if (timer)
		{
			commandList->BeginTimerQuery(timer.Get());
		}
		commandList->BeginTrackingBufferState(values.Get(), ResourceStates::Common);
		commandList->BeginTrackingBufferState(readback.Get(), ResourceStates::Common);
		commandList->SetBufferState(values.Get(), ResourceStates::Storage);
		commandList->CommitBarriers();
		ComputeState computeState;
		computeState.Pipeline = pipeline.Get();
		computeState.Bindings = { set.Get() };
		commandList->SetComputeState(computeState);
		commandList->SetDrawConstants(Scale);
		commandList->Dispatch(Count / 64);
		commandList->CopyBuffer(readback.Get(), 0, values.Get(), 0, Half * sizeof(uint32_t));
		commandList->ClearBufferUInt(values.Get(), Cleared);
		commandList->WriteBuffer(values.Get(), written, sizeof(written), WrittenAt * sizeof(uint32_t));
		commandList->CopyBuffer(readback.Get(), Half * sizeof(uint32_t), values.Get(), Half * sizeof(uint32_t), Half * sizeof(uint32_t));
		DispatchIndirectArguments groups;
		groups.GroupsX = Half / 64;
		commandList->WriteBuffer(arguments.Get(), &groups, sizeof(groups));
		commandList->SetBufferState(arguments.Get(), ResourceStates::IndirectArgument);
		commandList->SetBufferState(values.Get(), ResourceStates::Storage);
		commandList->CommitBarriers();
		computeState.IndirectParams = arguments.Get();
		commandList->SetComputeState(computeState);
		commandList->SetDrawConstants(IndirectScale);
		commandList->DispatchIndirect(0);
		commandList->CopyBuffer(readback.Get(), Count * sizeof(uint32_t), values.Get(), 0, Half * sizeof(uint32_t));

		if (source && copy)
		{
			commandList->BeginTrackingTextureState(source.Get(), AllSubresources, ResourceStates::Unknown);
			commandList->BeginTrackingTextureState(copy.Get(), AllSubresources, ResourceStates::Unknown);
			commandList->ClearTextureFloat(source.Get(), AllSubresources, Color(0.25f, 0.5f, 0.75f, 1.0f));
			commandList->CopyTexture(copy.Get(), TextureRegion(), source.Get(), TextureRegion());
			commandList->SetTextureState(copy.Get(), AllSubresources, ResourceStates::ShaderResource);
			commandList->CommitBarriers();
		}
		if (timer)
		{
			commandList->EndTimerQuery(timer.Get());
		}
		commandList->EndMarker();
		commandList->Close();
		device->ExecuteCommandList(commandList.Get());
		device->SetEventQuery(event.Get(), CommandQueue::Graphics);
		device->WaitEventQuery(event.Get());
		if (!device->PollEventQuery(event.Get()))
		{
			return fail("the event query isn't done after waiting for it");
		}

		const uint32_t* result = (const uint32_t*)device->MapBuffer(readback.Get(), CpuAccess::Read);
		if (!result)
		{
			return fail("the readback buffer can't be mapped");
		}
		for (uint32_t i = 0; i < Count + Half; i++)
		{
			const uint32_t expected = i >= Count ? (i - Count) * IndirectScale : i < Half ? i * Scale : (i >= WrittenAt && i < WrittenAt + 4) ? written[i - WrittenAt] : Cleared;
			if (result[i] != expected)
			{
				device->UnmapBuffer(readback.Get());
				return fail("value " + std::to_string(i) + " is " + std::to_string(result[i]) + ", not " + std::to_string(expected));
			}
		}
		device->UnmapBuffer(readback.Get());

		float gpuMs = -1.0f;
		if (timer)
		{
			if (!device->PollTimerQuery(timer.Get()))
			{
				return fail("the timer query has no time after its submission is done");
			}
			gpuMs = device->GetTimerQueryTime(timer.Get()) * 1000.0f;
			device->ResetTimerQuery(timer.Get());
		}
		const std::string drawError = TestDraw(device);
		if (!drawError.empty())
		{
			return fail(drawError);
		}
		Log::GetLogger()->info("RHI self-test passed: compute dispatches, buffer clears, writes and copies read back, texture clears and copies, "
			"draws with a plain and a flipped viewport, multisampled and indirect, read back, an event query{0}", timer ? ", a timer query (" + std::to_string(gpuMs) + " ms on the GPU)" : std::string());
		return true;
	}
}
