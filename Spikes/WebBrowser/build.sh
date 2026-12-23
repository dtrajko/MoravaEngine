#!/bin/bash
# Builds and runs the browser spike (Git Bash on Windows; README.md). Everything it writes goes to $SPIKE_WORK.
#   build.sh setup                         a private .NET 11 SDK with its WebAssembly tools (2 GB; no installed .NET is changed)
#   build.sh scripts [mono|aot|coreclr]    C# scripting alone, in Chrome
#   build.sh desktop                       the same test on the desktop, to compare
#   build.sh engine <Game.mpak>            all parts together, in Chrome (aot); its picture: shot.png next to the page
#   build.sh core                          compiles the engine's core for the web (syntax only) and counts what fails
#   build.sh shaders <tint.exe>            the engine's shaders to WGSL, and through Chrome's compiler
set -e
HERE=$(cd "$(dirname "$0")" && pwd -W); ENGINE=$(cd "$HERE/../.." && pwd -W)
R=${SPIKE_WORK:-D:/Workspace/Temp/WebSpike}; W=$R/work; N=$W/native; V=$ENGINE/vendor; X=$V/cross-platform
mkdir -p "$N/engine" "$N/full" "$N/jolt"
PACKS=$R/dotnet/packs; EM=$PACKS/Microsoft.NET.Runtime.Emscripten.6.0.2; SDK=$EM.Sdk.win-x64/11.0.1/tools
export DOTNET_ROOT=$R/dotnet DOTNET_CLI_HOME=$R/home NUGET_PACKAGES=$R/nuget DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
# (without these two the first run adds a folder to the user's PATH and a developer certificate)
export DOTNET_ADD_GLOBAL_TOOLS_TO_PATH=false DOTNET_GENERATE_ASPNET_CERTIFICATE=false
DOTNET=$R/dotnet/dotnet.exe
PY=$EM.Python.win-x64/11.0.1/tools/python.exe; EMXX=$SDK/emscripten/em++.py; EMCC=$SDK/emscripten/emcc.py; EMAR=$SDK/emscripten/emar.py

emscripten() { # the compiler's environment; written as .NET's build writes it, else the shared cache is made anew each time
    export DOTNET_EMSCRIPTEN_LLVM_ROOT="$(cygpath -w "$SDK/bin")" DOTNET_EMSCRIPTEN_BINARYEN_ROOT="$SDK/"
    export DOTNET_EMSCRIPTEN_NODE_JS=$EM.Node.win-x64/11.0.1/tools/bin/node.exe EM_CACHE=$R/emcache_net EM_FROZEN_CACHE=0
}

FLAGS="-O2 -fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0 -msimd128 -msse4.2 -w -DNDEBUG -DHZ_RELEASE -DHZ_PLATFORM_LINUX -DGRAPHICS_API_VULKAN
 -DYAML_CPP_STATIC_DEFINE -DJPH_USE_SSE4_1 -DJPH_USE_SSE4_2 -I$ENGINE/src -I$V -I$X/glm -I$V/spdlog/include -I$V/entt/include -I$V/lz4
 -I$X/yaml-cpp/include -I$X/JoltPhysics -I$X/miniaudio -I$V/GLEW/include -I$HERE/Native"

compile() { # compile <folder of objects> <flags for C++> : the sources named on stdin
    python $HERE/compile_all.py $PY $SDK/emscripten $N/$1 "$FLAGS" "$2"
}

script_test() {
    emscripten
    python "$HERE/gen_signatures.py" "$N"
    for f in ScriptTest Spike; do $PY $EMXX $FLAGS -std=c++20 -c $HERE/Native/$f.cpp -o $N/$f.o; done
    $PY $EMCC -O2 -c $N/Signatures.g.c -o $N/Signatures.o
}

publish() { # publish <variant> <library> [msbuild properties]
    local variant=$1 library=$2; shift 2
    # .NET doesn't compile the calls' glue again when the signatures change
    rm -f $W/managed/$variant/obj/WebHost/Release/net11.0/wasm/for-publish/runtime.o
    rm -rf $W/managed/$variant/bin/WebHost/Release/net11.0/publish
    (cd $HERE/Managed && env -u DOTNET_EMSCRIPTEN_LLVM_ROOT -u DOTNET_EMSCRIPTEN_BINARYEN_ROOT -u DOTNET_EMSCRIPTEN_NODE_JS -u EM_CACHE \
        -u EM_FROZEN_CACHE $DOTNET publish WebHost/WebHost.csproj -c Release --nologo -v m -nodeReuse:false -p:SpikeOut=$W/managed \
        -p:SpikeVariant=$variant -p:SpikeNative=$library -p:SpikeGenerated=$N -p:WasmCachePath=$R/emcache_net "$@" > $W/build_$variant.log 2>&1) ||
        { grep error $W/build_$variant.log | grep -v 'warning IL' | sort -u | cut -c1-400 | head; exit 1; }
    PAGE=$W/managed/$variant/bin/WebHost/Release/net11.0/publish/wwwroot
    cp $W/managed/$variant/bin/Game/Release/net10.0/Sample.dll $PAGE/
}

case $1 in
setup)
    mkdir -p $R/install
    curl -sSL https://dot.net/v1/dotnet-install.ps1 -o $R/install/dotnet-install.ps1
    powershell -NoProfile -ExecutionPolicy Bypass -File $R/install/dotnet-install.ps1 -Version 11.0.101 -InstallDir $R/dotnet -NoPath
    $DOTNET workload install wasm-tools
    # A cache of the system libraries that can be written (WebGPU's port goes there); made ready by one compile, as many at
    # once would fight over it
    cp -r $EM.Cache.win-x64/11.0.1/tools/emscripten/cache $R/emcache_net
    emscripten
    mkdir -p $W && printf '#include <webgpu/webgpu_cpp.h>\nint main() { return wgpu::CreateInstance() == nullptr; }\n' > $W/first.cpp
    $PY $EMXX $W/first.cpp --use-port=emdawnwebgpu -std=c++20 -O2 -fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0 -o $W/first.js ;;
scripts)
    script_test
    (cd $N && rm -f spike.a && $PY $EMAR rcs spike.a ScriptTest.o Spike.o Signatures.o)
    publish ${2:-aot} $N/spike.a
    python $HERE/run_page.py $PAGE 8123 45 ;;
desktop)
    g++ -O2 -std=c++20 -shared -static -I$ENGINE/src -I$X/glm -I$HERE/Native $HERE/Native/ScriptTest.cpp $HERE/Native/Spike.cpp -o $N/spike.dll
    (cd $HERE/Managed && $DOTNET build DesktopHost/DesktopHost.csproj -c Release --nologo -v q -nodeReuse:false -p:SpikeOut=$W/managed -p:SpikeVariant=desktop)
    cp $N/spike.dll $W/managed/desktop/bin/DesktopHost/Release/net10.0/
    env -u DOTNET_ROOT $W/managed/desktop/bin/DesktopHost/Release/net10.0/DesktopHost.exe ;;
engine)
    [ -f "$2" ] || { echo "build.sh engine <Game.mpak>: a built game's pack"; exit 1; }
    script_test
    { for f in Assets/AssetPack Assets/AssetFiles Assets/CookFiles Assets/ModelCook Core/Log Core/Hash Project/Project Project/AssetRegistry \
        Input/InputMap; do echo $ENGINE/src/$f.cpp; done
      find $X/yaml-cpp/src -maxdepth 1 -name '*.cpp'; echo $V/lz4/lz4.c; echo $V/lz4/lz4hc.c; echo $ENGINE/src/Audio/MiniaudioLibrary.c; } | compile engine -std=c++17
    find $X/JoltPhysics/Jolt -name '*.cpp' | compile jolt "-std=c++17 -fno-rtti"
    $PY $EMXX $FLAGS -std=c++20 -fno-rtti --use-port=emdawnwebgpu -c $HERE/Native/EngineTest.cpp -o $N/EngineTest.o
    # (.NET finds the library by its file's name: spike)
    (cd $N && rm -f full/spike.a && find engine jolt -name '*.o' > objects.rsp && $PY $EMAR rcs full/spike.a ScriptTest.o Spike.o Signatures.o EngineTest.o @objects.rsp)
    publish aot $N/full/spike.a -p:SpikeEngine=true
    cp "$2" $PAGE/Game.mpak
    python $HERE/run_page.py $PAGE 8123 60; echo "the picture: $PAGE/shot.png" ;;
core)
    emscripten
    python $HERE/check_engine.py $PY $EMXX $W/core ;;
shaders)
    mkdir -p $W/shaders && cp $HERE/shaders.html $W/shaders/
    python $HERE/convert_shaders.py "$2" $W/shaders/wgsl
    python $HERE/run_page.py $W/shaders 8124 75 --page shaders.html ;;
*)  sed -n 2,9p "$0" ;;
esac
