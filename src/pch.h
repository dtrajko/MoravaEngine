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

// The classes that came from Hazel
#include "Core/Base.h"
#include "Core/Events/KeyEvent.h"
#include "Core/Events/MouseEvent.h"
#include "Core/Math/AABB.h"
#include "Core/Math/Ray.h"
#include "Core/Ref.h"
#include "Legacy/Editor/EditorCameraLegacy.h"
#include "Renderer/Resources/Model.h"
#include "Renderer/Resources/ShaderMaterial.h"
#include "Renderer/Resources/Shader.h"
#include "Renderer/Resources/IndexBuffer.h"
#include "Renderer/Resources/RenderCommandQueue.h"
#include "Renderer/Resources/RenderPass.h"
#include "Renderer/Resources/RendererAPI.h"
#include "Renderer/Resources/Texture.h"
#include "Renderer/Resources/VertexArray.h"
#include "Renderer/Resources/VertexBuffer.h"
#include "Legacy/Scene/ComponentsLegacy.h"
#include "Legacy/Scene/SceneLegacy.h"
#include "Legacy/Scene/EntityLegacy.h"

// GLM
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/type_ptr.hpp>

// C++
#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <vector>
