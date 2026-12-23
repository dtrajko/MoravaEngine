#!/bin/bash
# The renderer (src/Renderer, the scene in src/Scene, and the editor's layers in src/Editor) talks to the RHI only (docs/rendering/RHI_Plan.html, R4.4c): no Vulkan header reaches its
# sources, directly or through another header, and its code calls no Vulkan function and names no Vulkan type. Run in WSL
# from the repository root (from Git Bash: MSYS_NO_PATHCONV=1 wsl bash ...):
#
#   wsl bash Tools/Testing/vulkan-free-check.sh               (all of src/Renderer, the scene and the editor's layers)
#   wsl bash Tools/Testing/vulkan-free-check.sh src/Renderer/Water.cpp
#
# Each source's include closure (g++ -M, without the precompiled header: that one brings Vulkan to every file of the build,
# through the frames in flight shim, Platform/Vulkan/VulkanSyncShim.h) must have no Vulkan header (vulkan/, the Vulkan Memory Allocator, RHI/Vulkan/,
# Platform/Vulkan/); its own code (comments left out) no vk...( call, Vk... type or VK_ constant. Prints the files that
# break the rule and why; exit code 1 when there is one. Preprocessing only: a few seconds a file, one on
# each processor (MORAVA_JOBS=n: n at a time).

cd "$(dirname "$0")/../.." || exit 2
repo=$(pwd)
# The include directories of gcc-check.sh
includes=$(sed -n '/^includes=(/,/^)/p' Tools/Testing/gcc-check.sh | grep -o -- '-I[^ ]*' | sed "s#\$VENDOR_DIR#vendor#g")

files=("$@")
if [ ${#files[@]} -eq 0 ]; then
	# (Resources/RendererContext still makes the Vulkan context: RHI_Plan.html, W1.4)
	mapfile -t files < <(ls src/Renderer/*.cpp src/Renderer/*.h src/Platform/RHI/*.cpp src/Platform/RHI/*.h \
		$(ls src/Renderer/Resources/*.cpp src/Renderer/Resources/*.h | grep -v RendererContext) src/Editor/{EditorLayer,RHIImGuiLayer}.{cpp,h} \
		src/Scene/{Prefab,Scene,SceneData,SceneLoader,SceneSerializer}.{cpp,h} src/Scene/Components.h)
fi

check() {
	file=$1
	problems=""
	if [[ "$file" == *.cpp ]]; then
		# shellcheck disable=SC2086
		if ! deps=$(g++ -std=c++17 -M -w -DGRAPHICS_API_VULKAN -DMORAVA_SCRIPTING $INCLUDES "$file" 2>&1); then
			problems+="  Not preprocessed (so not checked): $(echo "$deps" | grep -m1 -E 'error' )"$'\n'
		else
			headers=$(echo "$deps" | tr ' \\' '\n\n' | grep -E '(^|/)vulkan/|vk_mem_alloc|/RHI/Vulkan/|^src/RHI/Vulkan/|(^|/)Platform/Vulkan/' |
				sort -u | head -5)
			[ -n "$headers" ] && problems+=$(echo "$headers" | sed 's/^/  Vulkan header in its includes: /')$'\n'
		fi
	fi
	# The code without its comments: // to the end of a line, and /* */ blocks
	code=$(sed -e 's#//.*$##' "$file" | perl -0pe 's#/\*.*?\*/##gs')
	calls=$(echo "$code" | grep -noE '\bvk[A-Z][A-Za-z0-9]*\(|\bVk[A-Z][A-Za-z0-9]*|\bVK_[A-Z0-9_]+' | sort -u | head -5)
	[ -n "$calls" ] && problems+=$(echo "$calls" | sed 's/^/  Vulkan in its code (line:name): /')$'\n'
	if [ -n "$problems" ]; then
		printf '%s\n%s' "== $file" "$problems"
	fi
}
export -f check
export INCLUDES="$includes"

output=$(printf '%s\n' "${files[@]}" | xargs -P "${MORAVA_JOBS:-$(nproc)}" -I{} bash -c 'check "$@"' _ {})
if [ -n "$output" ]; then
	echo "$output"
	echo "Vulkan in the renderer: $(echo "$output" | grep -c '^== ') file(s)"
	exit 1
fi
echo "No Vulkan in the renderer (${#files[@]} files)"
