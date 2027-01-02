#!/bin/bash
# Compiles source files with GCC for errors only (-fsyntax-only), as the Linux CI build would: GCC rejects some code
# MSVC accepts (comparing two different enum types, for one). Run in WSL from the repository root:
#
#   wsl bash Tools/Testing/gcc-check.sh src/UI/DebugOverlay.cpp src/Player/PlayerLayer.cpp
#
# As the Vulkan build compiles them; --api opengl (or directx11) first: as that build does, for code shared by all the
# graphics APIs (src/Core and the like): it must compile, and include no header of the Vulkan-only sources (Renderer/'s own files
# but its QualityTier.h, every path with "Vulkan", the scene in Scene/ and Scene/EditorAppScene): their functions aren't linked in that build.
#
# (from Git Bash: MSYS_NO_PATHCONV=1 wsl bash ...). Paths are relative to the repository root. Prints each file and its
# errors; exit code 1 when any file has one. GCC's default warnings are errors (-Werror), as in the CI build.

cd "$(dirname "$0")/../.." || exit 2
repo=$(pwd)

VENDOR_DIR=vendor
includes=(
	-Isrc
	-I$VENDOR_DIR -I$VENDOR_DIR/GLM -I$VENDOR_DIR/entt/include -I$VENDOR_DIR/spdlog/include -I$VENDOR_DIR/ImGui -I$VENDOR_DIR/box2d/include -I$VENDOR_DIR/GLEW/include
	-I$VENDOR_DIR/VulkanMemoryAllocator -I$VENDOR_DIR/Optick/src -I$VENDOR_DIR/farbot -I$VENDOR_DIR/choc
	-I$VENDOR_DIR/cross-platform/glfw/include -I$VENDOR_DIR/cross-platform/miniaudio -I$VENDOR_DIR/cross-platform/JoltPhysics
	-I$VENDOR_DIR/cross-platform/yaml-cpp/include -I$VENDOR_DIR/cross-platform/assimp/include -Ibuild/assimp/include
	-I$VENDOR_DIR/cross-platform/ImGuizmo/src -I$VENDOR_DIR/bc7enc -I$VENDOR_DIR/astcenc -I$VENDOR_DIR/lz4
	-I$VENDOR_DIR/cross-platform/SPIRV-Cross -I$VENDOR_DIR/cross-platform/shaderc/libshaderc/include -I$VENDOR_DIR/msdf-atlas-gen -I$VENDOR_DIR/msdf-atlas-gen/msdfgen
	-I$VENDOR_DIR/cross-platform/recastnavigation/Recast/Include -I$VENDOR_DIR/cross-platform/recastnavigation/Detour/Include
	-I$VENDOR_DIR/cross-platform/recastnavigation/DetourCrowd/Include
)
# nethost.h (C# scripting): from the Windows .NET SDK's app host pack, whichever version is installed
nethost=$(ls -d "/mnt/c/Program Files/dotnet/packs/Microsoft.NETCore.App.Host.win-x64/"*/runtimes/win-x64/native 2>/dev/null | tail -1)
[ -n "$nethost" ] && includes+=("-I$nethost")

api=VULKAN
if [ "$1" = "--api" ]; then
	api=$(echo "$2" | tr '[:lower:]' '[:upper:]')
	shift 2
fi

failed=0
for file in "$@"; do
	echo "== $file"
	# No -w: it also hides the errors GCC only "permits" (-fpermissive), like a member named as its type ([-Wchanges-meaning])
	# The precompiled header first, as CMake gives it to every source (it also brings the Vulkan calls' frames in flight
	# shim, src/Platform/Vulkan/VulkanSyncShim.h)
	errors=$(g++ -std=c++17 -fsyntax-only -Werror -DGRAPHICS_API_$api -DMORAVA_SCRIPTING -DDT_POLYREF64 -DMORAVA_BUILD_CONFIG=\"Release\" "${includes[@]}" 		-include "$repo/src/PrecompiledHeader.h" "$repo/$file" 2>&1 | grep -E "error:" | head -10)
	# Built for another API, the Vulkan-only sources (every path with "Vulkan", Renderer/ without its Resources/, the scene and Scene/EditorAppScene, as
	# CMakeLists.txt's MORAVA_SOURCES_OF_VULKAN sorts them) aren't
	# compiled: a header of theirs included here compiles, but its functions are missing when the build links
	if [ "$api" != "VULKAN" ] && [ -z "$errors" ]; then
		vulkanOnly=$(g++ -std=c++17 -MM -w -DGRAPHICS_API_$api -DMORAVA_SCRIPTING "${includes[@]}" "$repo/$file" 2>/dev/null |
			tr ' \\' '\n\n' | grep -E '^src/(.*Vulkan|Platform/RHI/|Renderer/[^/]*$|Scene/(Components|EditorAppScene|Prefab|Scene|SceneData|SceneLoader|SceneSerializer)\.)' | grep -v '^src/Renderer/QualityTier\.h' | sort -u)
		if [ -n "$vulkanOnly" ]; then
			errors=$(echo "$vulkanOnly" | sed 's/^/Vulkan-only header included (not linked without Vulkan): /')
		fi
	fi
	if [ -n "$errors" ]; then
		echo "$errors"
		failed=1
	fi
done
exit $failed
