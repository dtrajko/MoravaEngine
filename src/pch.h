#define _CRT_SECURE_NO_WARNINGS

#pragma once

// Morava classes
#include "Camera/RuntimeCamera.h"
#include "Core/Application.h"
#include "Core/Input.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "Core/Timer.h"
#include "Core/Util.h"
#include "Core/ResourceManager.h"
#include "Framebuffer/MoravaFramebuffer.h"
#include "ImGui/ImGuiWrapper.h"
#include "Material/MaterialLegacy.h"
#include "Mesh/Mesh.h"
#include "Scene/AppScene.h"
#include "Shader/MoravaShader.h"
#if defined(GRAPHICS_API_OPENGL)
#include "Texture/TextureCubemap.h"
#endif

// H2M classes
#include "H2M/Core/Base.h"
#include "H2M/Core/Events/KeyEvent.h"
#include "H2M/Core/Events/MouseEvent.h"
#include "H2M/Core/Math/AABB.h"
#include "H2M/Core/Math/Ray.h"
#include "H2M/Core/Ref.h"
#include "H2M/Editor/EditorCameraLegacy.h"
#include "H2M/Renderer/Model.h"
#include "H2M/Renderer/ShaderMaterial.h"
#include "H2M/Renderer/Shader.h"
#include "H2M/Renderer/IndexBuffer.h"
#include "H2M/Renderer/RenderCommandQueue.h"
#include "H2M/Renderer/RenderPass.h"
#include "H2M/Renderer/RendererAPI.h"
#include "H2M/Renderer/Texture.h"
#include "H2M/Renderer/VertexArray.h"
#include "H2M/Renderer/VertexBuffer.h"
#include "H2M/Scene/ComponentsLegacy.h"
#include "H2M/Scene/SceneLegacy.h"
#include "H2M/Scene/EntityLegacy.h"

// GLM
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/type_ptr.hpp>

// C++
#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <vector>
