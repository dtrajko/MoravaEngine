#include "Legacy/Renderer/RendererBasic.h"
#include "Project/Project.h"

#include "Renderer/Resources/RendererAPI.h"

#include "Core/Application.h"
#include "Core/CommonValues.h"
#include "Core/Util.h"

#if defined(GRAPHICS_API_OPENGL)
#include "Platform/OpenGL/OpenGLRendererBasic.h"
#include <GL/glew.h>
#endif
#if defined(GRAPHICS_API_VULKAN)
#include "Platform/RHI/RHIContext.h"
#include "Platform/Vulkan/VulkanRendererBasic.h"
#endif
#if defined(GRAPHICS_API_DIRECTX11)
#include "Platform/DX11/DX11RendererBasic.h"
#endif


glm::mat4 RendererBasic::s_ProjectionMatrix;
std::map<std::string, Ref<MoravaShader>> RendererBasic::s_Shaders;
std::map<std::string, int> RendererBasic::s_Uniforms;
glm::vec4 RendererBasic::s_BgColor;
// bool RendererBasic::s_SpirV_Enabled;
Ref<RendererContext> RendererBasic::s_RendererContext;


RendererBasic::RendererBasic()
{
}

RendererBasic::~RendererBasic()
{
}

void RendererBasic::Init(AppScene* scene)
{
	SetUniforms();
	SetShaders();

	s_BgColor = glm::vec4(0.0, 0.0, 0.0, 1.0);

	InitDebug();
}

void RendererBasic::SetUniforms()
{
	// common
	s_Uniforms.insert(std::make_pair("model", 0));
	s_Uniforms.insert(std::make_pair("view", 0));
	s_Uniforms.insert(std::make_pair("projection", 0));
	s_Uniforms.insert(std::make_pair("nearPlane", 0));
	s_Uniforms.insert(std::make_pair("farPlane", 0));
	s_Uniforms.insert(std::make_pair("normalMap", 0));
	s_Uniforms.insert(std::make_pair("lightPosition", 0));
}

void RendererBasic::SetShaders()
{
}

void RendererBasic::AppendRendererInfo(WindowSpecification& windowSpecification)
{
	const char* rendererName = nullptr;
	switch (RendererAPI::Current())
	{
		case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: rendererName = OpenGLRendererBasic::RendererName(); break;
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan:
			rendererName = RHIContext::GetGraphicsAPI() == RHI::GraphicsAPI::WEBGPU ? "WebGPU" :
				RHIContext::GetGraphicsAPI() == RHI::GraphicsAPI::D3D12 ? "DirectX 12" : VulkanRendererBasic::RendererName();
			break;
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:   rendererName = DX11RendererBasic::RendererName(); break;
#endif
		default: break;
	}
	if (!rendererName)
	{
		Log::GetLogger()->error("Unknown RendererAPI");
		MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
		return;
	}
	if (!Project::GetOpen() || !Project::GetOpen()->Shipped)
	{
		windowSpecification.Title += std::string(" [OS: ") + Application::GetOSName() + ", Arch: " + Application::GetArchitectureName() +
			", Build: " + Application::GetBuildConfig() + ", Renderer: " + rendererName + "]";
	}
}

// OpenGL asks for a 3.3 core context and gets the driver's newest (the shaders need 4.3 to 4.6), so its version is the
// context's: "OpenGL" in the title becomes "OpenGL 4.6". Vulkan and DirectX 11 name the version they ask for, and run at.
// WebGPU runs on another API, known once the device is made: "WebGPU on Vulkan".
void RendererBasic::AppendContextVersion(Window* window)
{
#if defined(GRAPHICS_API_VULKAN)
	const RHI::Device* device = RendererAPI::Current() == RendererAPIType::Vulkan ? RHI::GetDevice() : nullptr;
	if (device && device->GetGraphicsAPI() == RHI::GraphicsAPI::WEBGPU)
	{
		std::string title = window->GetTitle();
		const std::string name = "Renderer: WebGPU";
		const size_t at = title.find(name + "]");
		if (at != std::string::npos)
		{
			title.insert(at + name.size(), " on " + device->GetDeviceInfo().NativeAPI);
			window->SetTitle(title);
		}
		return;
	}
#endif
#if defined(GRAPHICS_API_OPENGL)
	if (RendererAPI::Current() != RendererAPIType::OpenGL)
	{
		return;
	}
	GLint major = 0;
	GLint minor = 0;
	glGetIntegerv(GL_MAJOR_VERSION, &major);
	glGetIntegerv(GL_MINOR_VERSION, &minor);
	const std::string name = std::string("Renderer: ") + OpenGLRendererBasic::RendererName();
	std::string title = window->GetTitle();
	const size_t at = title.find(name + "]");
	if (major > 0 && at != std::string::npos)
	{
		title.insert(at + name.size(), " " + std::to_string(major) + "." + std::to_string(minor));
		window->SetTitle(title);
	}
#else
	(void)window;
#endif
}

void RendererBasic::InitDebug()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::InitDebug();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::InitDebug();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::InitDebug();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::EnableCulling()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::EnableCulling();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::EnableCulling();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::EnableCulling();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::DisableCulling()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::DisableCulling();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::DisableCulling();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::DisableCulling();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::EnableTransparency()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::EnableTransparency();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::EnableTransparency();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::EnableTransparency();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::DisableTransparency()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::DisableTransparency();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::DisableTransparency();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::DisableTransparency();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::EnableDepthBuffer()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::EnableDepthBuffer();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::EnableDepthBuffer();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::EnableDepthBuffer();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::DisableDepthBuffer()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::DisableDepthBuffer();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::DisableDepthBuffer();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::DisableDepthBuffer();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::ClearDepthBuffer()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::ClearDepthBuffer();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::ClearDepthBuffer();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::ClearDepthBuffer();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::EnableDepthTest()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::EnableDepthTest();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::EnableDepthTest();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::EnableDepthTest();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::DisableDepthTest()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::DisableDepthTest();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::DisableDepthTest();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::DisableDepthTest();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::EnableMSAA()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::EnableMSAA();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::EnableMSAA();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::EnableMSAA();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::DisableMSAA()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::DisableMSAA();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::DisableMSAA();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::DisableMSAA();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::EnableBlend()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::EnableBlend();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::EnableBlend();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::EnableBlend();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::DisableBlend()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::DisableBlend();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::DisableBlend();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::DisableBlend();
#endif
	default: break;
	}

	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::EnableWireframe()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::EnableWireframe();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::EnableWireframe();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::EnableWireframe();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::DisableWireframe()
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::DisableWireframe();
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::DisableWireframe();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::DisableWireframe();
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::SetViewportSize(uint32_t width, uint32_t height)
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::SetViewportSize(width, height);
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::SetViewportSize(width, height);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::SetViewportSize(width, height);
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::SetDefaultFramebuffer(unsigned int width, unsigned int height)
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::SetDefaultFramebuffer(width, height);
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::SetDefaultFramebuffer(width, height);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::SetDefaultFramebuffer(width, height);
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::RenderPassMain(AppScene* scene, glm::mat4 projectionMatrix, Window* mainWindow)
{
	switch (RendererAPI::Current())
	{
		case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: return OpenGLRendererBasic::RenderPassMain(scene, projectionMatrix, mainWindow);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return VulkanRendererBasic::RenderPassMain(scene, projectionMatrix, mainWindow);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:   return DX11RendererBasic::RenderPassMain(scene, projectionMatrix, mainWindow);
#endif
		default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::Cleanup()
{
	s_Shaders.clear();
	s_Uniforms.clear();
}

void RendererBasic::Clear()
{
	switch (RendererAPI::Current())
	{
		case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: return OpenGLRendererBasic::Clear();
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return VulkanRendererBasic::Clear();
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:   return DX11RendererBasic::Clear();
#endif
		default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::Clear(float r, float g, float b, float a)
{
	switch (RendererAPI::Current())
	{
		case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
		case RendererAPIType::OpenGL: return OpenGLRendererBasic::Clear(r, g, b, a);
#endif
#if defined(GRAPHICS_API_VULKAN)
		case RendererAPIType::Vulkan: return VulkanRendererBasic::Clear(r, g, b, a);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
		case RendererAPIType::DX11:   return DX11RendererBasic::Clear(r, g, b, a);
#endif
		default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::DrawIndexed(uint32_t indexCount, uint32_t startIndexLocation, uint32_t baseVertexLocation, void* indicesPtr)
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::DrawIndexed(indexCount, startIndexLocation, baseVertexLocation, indicesPtr);
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::DrawIndexed(indexCount, startIndexLocation, baseVertexLocation, indicesPtr);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::DrawIndexed(indexCount, startIndexLocation, baseVertexLocation, indicesPtr);
#endif
	default: break;
	}

	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::SetLineThickness(float thickness)
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::SetLineThickness(thickness);
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::SetLineThickness(thickness);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::SetLineThickness(thickness);
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

// Obsolete method in vulkan branch 237c6703 (OpenGL-specific)
void RendererBasic::DrawIndexed(uint32_t count, PrimitiveType type, bool depthTest)
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::DrawIndexed(count, type, depthTest);
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::DrawIndexed(count, type, depthTest);
#endif
		// case RendererAPIType::DX11:   return DX11RendererBasic::DrawIndexed(count, type, depthTest);
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::DrawLines(std::shared_ptr<VertexArray> vertexArray, uint32_t vertexCount)
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::DrawLines(vertexArray, vertexCount);
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::DrawLines(vertexArray, vertexCount);
#endif
		// case RendererAPIType::DX11:   return DX11RendererBasic::DrawIndexed(count, type, depthTest);
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::SetLineWidth(float width)
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::SetLineWidth(width);
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::SetLineWidth(width);
#endif
#if defined(GRAPHICS_API_DIRECTX11)
	case RendererAPIType::DX11:   return DX11RendererBasic::SetLineWidth(width);
#endif
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

bool RendererBasic::GetVulkanSupported()
{
	bool vulkanSupported = glfwVulkanSupported();
	Log::GetLogger()->info("Vulkan supported: {0}", vulkanSupported);
	return vulkanSupported;
}

void RendererBasic::SetPolygonMode(PolygonMode polygonMode)
{
	switch (RendererAPI::Current())
	{
	case RendererAPIType::None:   return;
#if defined(GRAPHICS_API_OPENGL)
	case RendererAPIType::OpenGL: return OpenGLRendererBasic::SetPolygonMode(polygonMode);
#endif
#if defined(GRAPHICS_API_VULKAN)
	case RendererAPIType::Vulkan: return VulkanRendererBasic::SetPolygonMode(polygonMode);
#endif
		// case RendererAPIType::DX11:   return DX11RendererBasic::SetPolygonMode(polygonMode);
	default: break;
	}
	Log::GetLogger()->error("Unknown RendererAPI");
	MORAVA_CORE_ASSERT(false, "Unknown RendererAPI");
}

void RendererBasic::UpdateProjectionMatrix(glm::mat4* projectionMatrix, AppScene* scene)
{
	float aspectRatio = scene->GetCameraController()->GetAspectRatio();
	*projectionMatrix = glm::perspective(glm::radians(scene->GetFOV()), aspectRatio, scene->GetSettings().nearPlane, scene->GetSettings().farPlane);
	s_ProjectionMatrix = *projectionMatrix;
}
