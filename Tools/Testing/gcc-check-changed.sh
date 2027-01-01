#!/bin/bash
# gcc-check.sh and vulkan-free-check.sh on everything a branch changed, in parallel: the .cpp files that differ from a
# commit (default master), each as the builds that compile it do (Vulkan, OpenGL or both; DirectX's and the WebGPU
# backend's need Windows, Android's its NDK).
# Run in WSL from the repository root (from Git Bash: MSYS_NO_PATHCONV=1 wsl bash ...):
#
#   wsl bash Tools/Testing/gcc-check-changed.sh             (against master)
#   wsl bash Tools/Testing/gcc-check-changed.sh HEAD~1
#
# The sources and the libraries' headers are first mirrored to WSL's own disk (~/morava-gcc-mirror): reading thousands of
# headers through /mnt is what makes GCC slow there. The first run copies for about two minutes, later ones only what
# changed. MORAVA_JOBS=n: n compiles at a time (default: two thirds of the processors; each takes up to 1 GB).
#
# A changed header is checked through the changed sources only: give gcc-check.sh the others that include it.
# Exit code 1 on any error. A shared source that includes a Vulkan-only header is listed, not an error: some always did.

cd "$(dirname "$0")/../.." || exit 2
base=${1:-master}
mirror=$HOME/morava-gcc-mirror
jobs=${MORAVA_JOBS:-$(($(nproc) * 2 / 3))}

# Git here as Git for Windows sees the tree: CRLF files are unchanged, and the folder belongs to the Windows user
mapfile -t files < <(git -c safe.directory='*' -c core.autocrlf=true -c core.fileMode=false diff "$base" --name-only --diff-filter=d -- 'src/*.cpp' | grep -vE 'DX11|^src/RHI/(WebGPU|D3D12)/|^src/Platform/Android/')
[ ${#files[@]} -eq 0 ] && { echo "No source changed since $base"; exit 0; }

mkdir -p "$mirror/build/assimp"
rsync -a --delete --exclude 'Testing/Output' src Tools cmake "$mirror/" &
rsync -a --prune-empty-dirs --include='*/' --include='*.h' --include='*.hpp' --include='*.hh' --include='*.inl' --include='*.ipp' \
	--include='*.inc' --include='*.hxx' --exclude='*' vendor "$mirror/" &
rsync -a build/assimp/include "$mirror/build/assimp/" &
wait
cd "$mirror" || exit 2
sed -i 's/\r$//' Tools/Testing/*.sh

# Which builds compile a source: as CMakeLists.txt sorts them
vulkanOnly='Vulkan|^src/Platform/RHI/|^src/Renderer/[^/]*$|^src/(Editor|Player)/|^src/Scene/(EditorAppScene|Prefab|Scene|SceneData|SceneLoader|SceneSerializer)\.|^src/Assets/(ShaderCompile|PackBuilder|GameBuilder|GameArchive)\.'
openglScenes=$(tr -d '\r' < cmake/OpenGLSceneSources.cmake | grep -oE '^ +[A-Za-z0-9_]+/[A-Za-z0-9_./]*' | sed 's/^ */^src\//; s/\./\\./g' | paste -sd'|')
list=$(for file in "${files[@]}"; do
	echo "$file" | grep -qE "(/|^)OpenGL|$openglScenes" || echo "vulkan $file"
	echo "$file" | grep -qE "$vulkanOnly" || echo "opengl $file"
done)

results=$(mktemp)
echo "$list" | xargs -P "$jobs" -L 1 bash -c 'printf "%s\n" "[$0] $(bash Tools/Testing/gcc-check.sh --api $0 $1 2>&1)"' > "$results"
errors=$(grep -c 'error:' "$results")
grep 'error:' "$results"
echo "GCC: $(grep -c '== ' "$results") of $(echo "$list" | wc -l) compiles checked (${#files[@]} sources), $errors error(s)"
shared=$(grep -A1 '^\[opengl\]' "$results" | grep -B1 'Vulkan-only' | grep -oE 'src/[^ ]+\.cpp' | sort -u)
[ -n "$shared" ] && echo "Shared sources with Vulkan-only headers ($(echo "$shared" | wc -l)):" $shared
[ "$(grep -c '== ' "$results")" -eq "$(echo "$list" | wc -l)" ] || errors=1
rm -f "$results"

MORAVA_JOBS=$jobs bash Tools/Testing/vulkan-free-check.sh || errors=1
[ "$errors" -eq 0 ]
