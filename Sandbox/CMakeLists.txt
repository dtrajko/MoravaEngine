if(WIN32)

	project(Sandbox LANGUAGES CSharp)

	# Include CMake utilities for CSharp, for WinForm and WPF application support.
	include(CSharpUtilities)

	SET(ExampleApp_SRCS
		../src/Legacy/ExampleApp/src/BasicController.cs
		../src/Legacy/ExampleApp/src/MapGenerator.cs
		../src/Legacy/ExampleApp/src/Noise.cs
		../src/Legacy/ExampleApp/src/PlayerCube.cs
		../src/Legacy/ExampleApp/src/RandomColor.cs
		../src/Legacy/ExampleApp/src/Script.cs
		../src/Legacy/ExampleApp/src/Sink.cs
	)

	SET(Hazel-ScriptCore_SRCS
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Math/Matrix4.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Math/Noise.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Math/Vector2.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Math/Vector3.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Math/Vector4.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Renderer/Color.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Renderer/Material.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Renderer/Mesh.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Renderer/MeshFactory.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Renderer/Texture2D.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Scene/Component.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Entity.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/Input.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/KeyCodes.cs
		../src/Legacy/Hazel-ScriptCore/src/Hazel/SpriteRenderer.cs
	)

	add_library(ExampleApp			SHARED "${ExampleApp_SRCS}")
	add_library(Hazel-ScriptCore	SHARED "${Hazel-ScriptCore_SRCS}")

endif()
