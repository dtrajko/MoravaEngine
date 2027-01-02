# MoravaEngine

[![Build](https://github.com/dtrajko/MoravaEngine/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/dtrajko/MoravaEngine/actions/workflows/build.yml)

## About

MoravaEngine is a 3D game engine written in C++, with its own renderer, scene editor and C# scripting. Games are made, played and built in the editor, and run on their own without it.

**Games made with it** (in [Projects](Projects)):

* **Outpost**: a stealth shooter in a guarded base, by day and by night. Guards patrol, hear, search and raise the alarm; lights can be shot out or cut at the generator, and bodies hidden
* **Racing**: a race against the clock, with a physically simulated car, tire smoke and skid marks, and the ghost of the best lap
* **Sample**: a small coin collecting game with two levels, and scenes that show single parts of the engine

**Rendering**

* One renderer on three modern graphics APIs, through the engine's own graphics API layer: Vulkan, DirectX 12 and WebGPU show the same picture
* Hardware ray tracing on Vulkan and DirectX 12: reflections, ambient occlusion and global illumination, with raster fallbacks for GPUs without it, and a path tracer as the reference
* Vulkan: the main API, on Windows and Linux, and the one the Android version uses
* DirectX 12 (Windows): a native backend with everything the Vulkan one draws, ray tracing included, and within 0 to 6 % of its frame rates (measured on an RTX 3070 Ti)
* WebGPU (Windows), running on Vulkan or Direct3D 12: without ray tracing, with reflections in screen space
* Physically based materials, image based lighting, glass, water and cutout materials
* Sun, point and spot lights with shadows
* Terrain, foliage with impostors, particles, decals and levels of detail
* Volumetric light: the beams of lamps and of the sun in the air
* Render scale: the scene drawn at 50 to 100 % of the resolution and scaled up, by TAA over many frames or along the edges, with the game's UI always sharp; on a slow GPU the engine lowers it by itself
* SMAA and TAA antialiasing, bloom, auto exposure, eye adaptation and tonemapping

**Gameplay**

* C# scripts on .NET 10, reloaded while the editor is open
* Physics with Jolt: characters, vehicles, ragdolls and triggers
* Skeletal animation, navigation meshes for characters, 3D audio with room acoustics
* Game UI, input from keyboard, mouse and gamepad, settings and saved progress

**Editor**

* Scene hierarchy, inspector, content browser, material library and editor, prefabs
* Play, pause and step a game right in the viewport
* Build Game: a finished game in its own folder, for Vulkan, DirectX 12 or WebGPU, with its assets packed
* A debug overlay (F3; on a phone in the game's settings) with CPU and GPU times, and debug views of the renderer's passes

**Platforms**: Windows 10 and 11 (Vulkan, DirectX 12, WebGPU), and Linux (Vulkan; built with GCC and Clang, tested on Ubuntu in WSL2). On macOS the Vulkan version runs through MoltenVK: so far it is built and tested only automatically, on GitHub's Macs.

**Android** is in the making: the shooter Outpost, the racing game and the Sample game Coin Collector run on a phone with Vulkan and their C# scripts, each as an app of its own. They are played with sticks and buttons on the screen, or with a gamepad. They pick a quality level made for phones. On a Xiaomi Redmi Note 13 Pro, the one phone they were tried on, Racing runs at 37 frames per second (30 with the limit a phone has by default), Coin Collector at 23 to 27 and Outpost at 20 to 23. [The plan](docs/android/Android_Export_Plan.html) says what is done and what comes next; to try it: [Building for Android](#building-for-android).

**Read more**: [the rendering guide](docs/rendering/SSAO_GI_RayTracing_Guide.html), [the game engine guide](docs/engine/Game_Engine_Runtime_Guide.html), and [a book](docs/book/index.html) that grows with the engine, about how it works inside and how data moves between the CPU and the GPU.

The engine started as a set of experiments, and those older scenes are still here, on OpenGL and DirectX 11: Phong lighting, shadows, SSAO, instancing, reflection and refraction, procedural landmasses, voxels, marching cubes and more.

## Screenshots

The shooter Outpost by night in the editor, on DirectX 12 with ray tracing: volumetric light from the rotating searchlight on the southeast watchtower and from a floodlight, and the debug overlay (F3):

![Outpost by night on DirectX 12: the searchlight's beam from the southeast watchtower](Screenshots/2026-12-29_21-03-40.png)

The racing game on DirectX 12, drawn at 67 % of the resolution and scaled up by TAA:

![Racing on DirectX 12 at a render scale of 67 %](Screenshots/2026-12-29_21-04-05.png)

Outpost in the editor on WebGPU (running on Direct3D 12):

![Outpost in the editor with the debug overlay, on WebGPU over Direct3D 12](Screenshots/2026-12-24_16-42-24.png)

The racing game in the editor, on WebGPU (running on Vulkan):

![Racing in the editor, on WebGPU over Vulkan](Screenshots/2026-12-24_00-35-09.png)

Outpost by night: the floodlights' beams show in the air:

![A floodlight's beam in the night's yard, with crates and the moon](Screenshots/2026-12-28_08-00-00.png)

Racing on an Android phone. The thumb on Gas slides up to shift up a gear:

![Racing on an Android phone: a steering stick on the left, Gas, Brake, Drift and the gears on the right](Screenshots/2027-01-02_06-53-40.png)

Outpost on the same phone, through the sniper rifle's scope:

![Outpost on an Android phone: the view through the scope, with buttons for the next zoom, for firing, reloading and holding the breath](Screenshots/2027-01-02_06-56-10.png)

The Sample game on an Android phone (Xiaomi Redmi Note 13 Pro), with its C# scripts running, played with a stick and buttons on the screen. A finger on the picture turns the camera:

![Level 1 of the Sample game on an Android phone: a stick on the left to walk, and the buttons Jump, View and Pause](Screenshots/2027-01-02_09-10-00.png)

The quality level made for phones, with the debug overlay on (its first version; it runs at about 35 frames per second now):

![Level 1 on an Android phone at the quality level Mobile Low, 23 frames per second](Screenshots/2027-01-01_23-38-15.png)

Its settings, made for fingers:

![The settings of the Sample game on an Android phone, made for fingers](Screenshots/2027-01-01_19-04-51.png)

The Vulkan editor on Linux (Ubuntu in WSL2, rendered by Mesa's llvmpipe on the CPU):

![image](Screenshots/2026-10-17_03-56-20.png)

![image](Screenshots/2021-09-15_04-36-54.jpg)

![image](Screenshots/2021-03-23_07-35-56.jpg)

![image](Screenshots/2020-10-14_16-14-02.jpg)

![image](Screenshots/2020-10-14_16-23-01.jpg)

![image](Screenshots/2020-09-21_03-46-55.jpg)

![image](Screenshots/2020-03-19-2106.jpg)

![image](Screenshots/2020-03-18-0101.jpg)

![image](Screenshots/2020-08-12_16-53-48.png)

![image](Screenshots/2020-07-08_0158.jpg)

## Credits
* Yan Chernikov a.k.a. <a href="https://twitter.com/thecherno" target="_blank">TheCherno</a> [ <a href="https://github.com/TheCherno/Hazel" target="_blank">Hazel</a> ]
* <a href="https://twitter.com/ThinMatrix/" target="_blank">ThinMatrix</a> [ <a href="https://www.youtube.com/user/ThinMatrix" target="_blank">ThinMatrix YouTube channel</a> ]
* <a href="https://www.udemy.com/user/ben-cook-19/" target="_blank">Ben Cook</a> [ Vulkan and OpenGL courses on Udemy ]
* <a href="https://twitter.com/JoeyDeVriez" target="_blank">Joey de Vries</a> [ <a href="https://learnopengl.com/" target="_blank">learnopengl.com</a> ]
* <a href="https://twitter.com/SaschaWillems2" target="_blank">Sascha Willems</a> [ <a href="https://github.com/SaschaWillems/Vulkan" target="_blank">Vulkan C++ examples and demos</a> ]
* <a href="https://twitter.com/sebastianlague" target="_blank">Sebastian Lague</a> [ <a href="https://www.youtube.com/c/SebastianLague" target="_blank">Sebastian Lague YouTube channel</a> ]
* <a href="https://www.cgtrader.com/ilya73" target="_blank">ilya73</a> [ <a href="https://www.cgtrader.com/free-3d-models/character/man/gladiator-7ac625db-88c2-46ed-a2f1-182fd1f79739" target="_blank">Gladiator free VR</a> ]

## Building

The build is one CMake project, `CMakeLists.txt` in the repository's root. It builds the engine and the libraries it uses (GLFW, assimp, shaderc, SPIRV-Cross, Jolt Physics, miniaudio, yaml-cpp, ImGui and others) from source.

### Requirements

* Windows 10 or 11 with Visual Studio 2026 (C++17)
* <a href="https://cmake.org/download/" target="_blank">CMake</a> 3.15 or newer
* <a href="https://vulkan.lunarg.com/" target="_blank">Vulkan SDK</a> (CMake finds it through the `VULKAN_SDK` environment variable)
* <a href="https://dotnet.microsoft.com/download" target="_blank">.NET 10 SDK</a> (C# scripting: CMake finds it through `DOTNET_ROOT` or the `dotnet` command; `-DMORAVA_SCRIPTING=OFF` builds without it)
* Python 3 (used by the shaderc build)
* Git

On Linux: see "Building on Linux" below. For a phone: "Building for Android".

### Get the sources

```
git clone --recursive https://github.com/dtrajko/MoravaEngine.git
cd MoravaEngine
python vendor/cross-platform/shaderc/utils/git-sync-deps
```

The last command downloads the libraries shaderc itself depends on (glslang, SPIRV-Tools, SPIRV-Headers).

### Configure and build

From the repository's root folder:

```
cmake -S . -B build
cmake --build build --config Debug --parallel
```

This builds the default: the scene EditorAppScene (the Vulkan editor) with the Vulkan API. Other scenes and graphics APIs: see "Select the scene and the graphics API" below.

The first build takes a while, because it also builds the libraries. `--config Release` builds the optimized version.

To work in Visual Studio instead, run only the first command and open `build/MoravaEngine.sln`. MoravaEngine is the startup project.

### Run

The engine loads its shaders, models and textures relative to the repository's root folder, so start it from there:

```
build\Debug\MoravaEngine.exe
```

Visual Studio is already set up to start it in that folder.

### Run a project with MoravaPlayer

The Vulkan build also makes `MoravaPlayer`, the game player: it plays a project's scenes in the game's window, without the editor. It is built next to the editor (`build\Debug\MoravaPlayer.exe`; `build-linux/MoravaPlayer` on Linux) and is started from the repository's root folder, like the editor (elsewhere it stops: "Resources/Shaders not found in the working directory").

A project's start scene (the path to its `.mproject` file, or the name of a project in `Projects`):

```
build\Debug\MoravaPlayer.exe --project Projects\Sample\Sample.mproject
build\Debug\MoravaPlayer.exe --project Sample
```

Another scene of the project (a file, or its name in the project's folder or its `Scenes` folder):

```
build\Debug\MoravaPlayer.exe --project Sample --scene Physics
```

A scene alone, without a project (a file, or a name in the repository's `Scenes` folder):

```
build\Debug\MoravaPlayer.exe --scene Old_Stove_Corner
```

In the player, Alt+Enter and F11 switch between fullscreen and a maximized window, Escape leaves fullscreen (unless the game uses Escape itself), and Alt+F4 closes the game. More options: [Command line options](#command-line-options). Projects, input, physics, C# scripting, prefabs, animation, cameras and audio: [Projects and gameplay](docs/engine/Projects_And_Gameplay.md).

### Building on Linux

Tested on Ubuntu with GCC 15 and Clang, in WSL2. The Vulkan and OpenGL scenes build (GCC; Clang tested with Vulkan); the Vulkan editor and the OpenGL scene SceneSSAO were run. DirectX 11 is Windows only.

Install the compilers, CMake and the system libraries (Vulkan loader and headers, OpenGL, X11 and Wayland for GLFW, GTK 3 for the file dialogs):

```
sudo apt update
sudo apt install build-essential clang cmake ninja-build git pkg-config python3 \
    libvulkan-dev vulkan-tools libgl1-mesa-dev libglu1-mesa-dev \
    libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxkbcommon-dev \
    libwayland-dev wayland-protocols libgtk-3-dev zlib1g-dev
```

Install the .NET 10 SDK for C# scripting (Microsoft's `dotnet-sdk-10.0` package, or the `dotnet-install.sh` script; or configure with `-DMORAVA_SCRIPTING=OFF`).

Get the sources as above (`git clone --recursive`, then `python3 vendor/cross-platform/shaderc/utils/git-sync-deps`). In a clone made without `--recursive`, run `git submodule update --init --recursive`: the file dialog library needs its own submodule (`wayland-protocols`) on Linux.

Configure and build from the repository's root folder. Ninja builds one configuration, chosen when configuring:

```
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-linux
```

For Clang, add `-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++` to the first command. The `-D` settings for the graphics APIs and the scene (below) work the same way.

Run it from the same folder:

```
./build-linux/MoravaEngine
```

In WSL2 the window opens on the Windows desktop (WSLg). There the engine uses X11 (through XWayland) rather than Wayland, because WSLg gives X11 windows a full frame (minimize, maximize, close, resizable edges). The only Vulkan device there is Mesa's llvmpipe, which renders on the CPU: the editor works, but at a few frames per second. Recent Mesa versions also emulate ray tracing there, so the ray-traced features run too, even slower; `--no-ray-tracing` switches them off. For full speed, run on native Linux with the GPU's Vulkan driver. Building in WSL2 is also much faster when the build folder is on the Linux file system, e.g. `-B ~/morava-build` instead of `-B build-linux`.

### Building for Android

Work in progress (see [Platforms](#about)): an app with a game's assets and its C# scripts, with menus and controls for fingers. It needs a phone with Android 10 or newer, a 64-bit ARM processor and Vulkan 1.1. Besides the requirements above, install with Android Studio's SDK Manager:

* the Android SDK with a platform, the build tools and CMake (tested: Android 36, build tools 36.1.0)
* the NDK (tested: 28.2.13676358)

The Java compiler is Android Studio's own, or that of the JDK in `JAVA_HOME`.

Gradle isn't used: a PowerShell script calls the SDK's tools. Its first run downloads Google's GameActivity and the libraries it needs (10 MB) into `build/Android`. From the repository's root folder, with the editor already built:

```
build\Release\MoravaEngine.exe --build-pack Projects/Sample/Sample.mproject --pack-output build/SamplePack --pack-platform android --background
Tools\Android\Build-App.ps1 -Config Release -Pack build\SamplePack\Game.mpak
```

`--pack-platform android` stores the textures in ASTC, the compressed format phone GPUs read, in place of the desktop's BC formats.

The game's scripts, which `--build-pack` puts beside the pack, are compiled ahead into the app, since a phone has no .NET. The first time this downloads .NET's compiler for it (NuGet).

The app is then `build\Android\arm64-v8a-Release\app\MoravaPlayer.apk`. To install and run it on a phone connected by USB, with USB debugging turned on:

```
Tools\Testing\Run-Android.ps1 -Apk build\Android\arm64-v8a-Release\app\MoravaPlayer.apk -Scene Scenes/Level1.mscene -Seconds 30
```

The repository's three games, each as an app with its own name and icon (into `build\Android\games`; the editor built as RelWithDebInfo, or named with `-EditorConfig`):

```
Tools\Android\Build-Games.ps1
```

More about tests on a phone: [Tools/Testing/README.md](Tools/Testing/README.md). How the app works inside: chapter 48 of [the book](docs/book/index.html).

### Select the graphics APIs and the scene

The graphics APIs are selected when CMake configures the project, with `-D` settings. The scene is selected in `src/config.h`, among the scenes of the compiled APIs.

* `MORAVA_VULKAN`, `MORAVA_OPENGL` and `MORAVA_DIRECTX11` select which graphics APIs are compiled. They are independent: any combination works. All the scenes of a compiled API are compiled.
* `MORAVA_D3D12` and `MORAVA_WEBGPU` add DirectX 12 and WebGPU to the Vulkan editor and player. These run the same scenes as Vulkan, and the API is chosen at the start, with `--rhi`.
* In `src/config.h`, the block `#if !defined(MORAVA_SCENE_FROM_CMAKE)` has one line per API with the scene it runs, by default the first scene of that API in the list above it (`SCENE_ENV_MAP_VULKAN`, `SCENE_COTTAGE`, `SCENE_DX11`). Change the line to run another scene. When several APIs are compiled, the first in the order Vulkan, OpenGL, DirectX 11 runs its scene.
* `MORAVA_SCENE` (optional) selects the scene in CMake instead, and then `src/config.h`'s choice is ignored. The graphics API of that scene is compiled automatically.

**Example: the OpenGL classes and all OpenGL scenes.** From the repository's root folder:

```
cmake -S . -B build -DMORAVA_OPENGL=ON -DMORAVA_VULKAN=OFF -DMORAVA_DIRECTX11=OFF
cmake --build build --config Debug --parallel
```

SceneCottage runs; change `#define SCENE_COTTAGE` in `src/config.h` to e.g. `#define SCENE_EDITOR` for another OpenGL scene.

**Example: the Vulkan classes and all Vulkan scenes.**

```
cmake -S . -B build -DMORAVA_VULKAN=ON -DMORAVA_OPENGL=OFF -DMORAVA_DIRECTX11=OFF
cmake --build build --config Debug --parallel
```

EditorAppScene runs (`#define SCENE_ENV_MAP_VULKAN`). A plain `cmake -S . -B build` gives the same: with no API switched on and no `MORAVA_SCENE`, Vulkan is compiled.

**Example: the editor and the games on DirectX 12** (64-bit Windows only; Vulkan stays beside it).

```
cmake -S . -B build -DMORAVA_D3D12=ON
cmake --build build --config RelWithDebInfo --parallel
build\RelWithDebInfo\MoravaEngine.exe --rhi d3d12 --project Outpost
build\RelWithDebInfo\MoravaPlayer.exe --rhi d3d12 --project Racing
```

Without `--rhi d3d12` both run on Vulkan. A finished game for DirectX 12: Build Game's Graphics API setting.

**Example: SceneDX11 with the DirectX 11 API** (Windows only).

```
cmake -S . -B build -DMORAVA_DIRECTX11=ON -DMORAVA_VULKAN=OFF -DMORAVA_OPENGL=OFF
cmake --build build --config Debug --parallel
```

**Example: the scene selected in CMake.**

```
cmake -S . -B build -DMORAVA_SCENE=COTTAGE
cmake --build build --config Debug --parallel
```

Good to know:

* The settings stay in the build folder until they are changed, so only the ones that change have to be given, e.g. `cmake -DMORAVA_OPENGL=ON build`.
* `cmake -DMORAVA_SCENE= build` (empty) clears a `MORAVA_SCENE` set earlier, so `src/config.h` selects the scene again.
* A scene in `src/config.h` whose API is not compiled stops the build with an `#error` that names the missing setting.
* After changing a setting, build again. In Visual Studio, accept "Reload All" first.
* From a terminal that is already in the build folder (as the terminal of Visual Studio), use a dot for the folder: `cmake -DMORAVA_OPENGL=ON .`
* `cmake-gui` shows the same settings: `MORAVA_SCENE` as a list, the others as checkboxes.

All settings:

| Setting | Values | Meaning |
|---|---|---|
| `MORAVA_SCENE` | a name from the table below, default empty | The scene to build, instead of the one selected in `src/config.h`. Its graphics API is always compiled. |
| `MORAVA_VULKAN` | `ON` / `OFF`, default `OFF` | Compile the Vulkan classes and scenes. |
| `MORAVA_OPENGL` | `ON` / `OFF`, default `OFF` | Compile the OpenGL classes and scenes. |
| `MORAVA_DIRECTX11` | `ON` / `OFF`, default `OFF` | Compile the DirectX 11 classes and scene (Windows only). |
| `MORAVA_WEBGPU` | `ON` / `OFF`, default `OFF` | Compile the WebGPU backend beside Vulkan (64-bit Windows only; downloads Google's Dawn, 105 MB). `MoravaEngine --webgpu-test vulkan` checks it, `--webgpu-shaders vulkan` checks the shaders, `--webgpu-resources vulkan` the renderer's textures, buffers and materials, `--webgpu-window vulkan` draws the sky in a window. `MoravaEngine --rhi webgpu` runs the editor on it, and `MoravaPlayer --rhi webgpu` a project (after the editor ran so once); add `--webgpu-api d3d12` for Direct3D 12 under it. Build Game can then make a game that runs on WebGPU (its Graphics API setting). No ray tracing there. The first start compiles the pipelines and takes several seconds longer. |
| `MORAVA_D3D12` | `ON` / `OFF`, default `OFF` | The DirectX 12 backend beside Vulkan (64-bit Windows only; uses the Vulkan SDK's `dxcompiler.dll`). `MoravaEngine --rhi d3d12` runs the editor on it, and `MoravaPlayer --rhi d3d12` a project, with ray tracing where the GPU has it; Build Game makes games for it (its Graphics API setting), which go on with Vulkan where no GPU can run DirectX 12. Its checks run without a window: `MoravaEngine --d3d12-test` (the RHI's self-test), `--d3d12-shaders` (every shader and its pipeline), `--d3d12-resources` (the renderer's textures, buffers and materials); add `--validation` for DirectX 12's debug layer. |
| `MORAVA_MONO` | `ON` / `OFF`, default `ON` on Windows | The old C# demo through mono; left out at runtime where mono isn't installed. Games' scripts run on .NET (`MORAVA_SCRIPTING`). |
| `MORAVA_MSVC_STATIC_RUNTIME` | `ON` / `OFF`, default `ON` | Static (`/MT`) or DLL (`/MD`) MSVC runtime, for the engine and every library. |

The scenes:

| `MORAVA_SCENE` (`SCENE_...` in `config.h`) | Scene class | Graphics API |
|---|---|---|
| `ENV_MAP_VULKAN` | EditorAppScene (the Vulkan editor) | Vulkan |
| `DX11` | SceneDX11 | DirectX 11 |
| `COTTAGE` | SceneCottage | OpenGL |
| `EIFFEL` | SceneEiffel | OpenGL |
| `SPONZA` | SceneSponza | OpenGL |
| `TERRAIN` | SceneTerrain | OpenGL |
| `PBR` | ScenePBR | OpenGL |
| `LEARN_OPENGL` | SceneJoey | OpenGL |
| `JOLT` | SceneJolt (Jolt Physics: a tower of planks, fire spheres with the left mouse button) | OpenGL |
| `INSTANCED` | SceneInstanced | OpenGL |
| `ASTEROIDS` | SceneAsteroids | OpenGL |
| `NANOSUIT` | SceneNanosuit | OpenGL |
| `FRAMEBUFFERS` | SceneFramebuffers | OpenGL |
| `CUBEMAPS` | SceneCubemaps | OpenGL |
| `PARTICLES` | SceneParticles | OpenGL |
| `OMNI_SHADOWS` | SceneOmniShadows | OpenGL |
| `VOXEL_TERRAIN` | SceneVoxelTerrain | OpenGL |
| `PROCEDURAL_LANDMASS` | SceneProceduralLandmass | OpenGL |
| `VOXEL_TERRAIN_SL` | SceneVoxelTerrainSL | OpenGL |
| `MARCHING_CUBES` | SceneMarchingCubes | OpenGL |
| `SSAO` | SceneSSAO | OpenGL |
| `BLOOM` | SceneBloom | OpenGL |
| `DEFERRED` | SceneDeferred | OpenGL |
| `DEFERRED_OGL` | SceneDeferredOGL | OpenGL |
| `ANIM_PBR` | SceneAnimPBR | OpenGL |
| `EDITOR` | SceneEditor | OpenGL |
| `EDITOR_IMGUIZMO` | SceneEditorImGuizmo | OpenGL |
| `HAZEL_ENV_MAP` | SceneHazelEnvMap | OpenGL |

### Command line options

For the editor (`ENV_MAP_VULKAN`), on every graphics API:

| Option | Meaning |
|---|---|
| `--rhi <vulkan, d3d12 or webgpu>` | The graphics API: Vulkan (default), DirectX 12 (a build with `MORAVA_D3D12`) or WebGPU (`MORAVA_WEBGPU`); also MoravaPlayer and finished games |
| `--render-scale <50 to 100>` | Draw the scene at this percentage of the resolution and scale it up (also MoravaPlayer) |
| `--project <file or name>` | Open this project and its start scene at startup, e.g. `--project Projects/Sample/Sample.mproject` or `--project Sample` (also MoravaPlayer: plays it) |
| `--scene <file>` | Open this scene at startup, e.g. `--scene Scenes/Old_Stove_Corner.mscene` (also MoravaPlayer: plays it) |
| `--select <name>` | Select the entity of this name in that scene |
| `--preview-animation <file.manim>[,<state>]` | The editor opens this animator's animation preview in the Viewport, with this state |
| `--background` | For test runs: the window stays behind all others and never takes the focus or the mouse; no sound, no fullscreen. A failed check of a Debug build goes to the log and ends the program, without a message window |
| `--wireframe` | Start the editor with every model's wireframe |
| `--debug-view <number>` | Start with this entry of the Environment panel's Debug View list (0 = off) |
| `--no-ray-tracing` | Run without ray tracing (Vulkan, DirectX 12), as on a GPU that has none |
| `--without <feature>[,<feature>]` | Run as on a weaker GPU, without these optional features: `ray-tracing`, `texture-compression`, `astc-textures`, `read-write-textures`, `float32-filter`, `depth-clamp`, `wireframe`, `wide-lines`, `timers`, `statistics`, or `all` (also MoravaPlayer) |
| `--basic` | Draw at the renderer's Basic level, as on a weak GPU that allows 16 textures in a shader: no ambient occlusion, reflections of the scene, caustics, ray tracing, or shadows of point lights and tinted glass (also MoravaPlayer and finished games) |
| `--gpu-memory` | Log what is in the GPU's memory when the program ends (also MoravaPlayer) |
| `--no-occlusion-culling` | Also draw what is hidden behind walls (also MoravaPlayer): to compare the frame rates, or if something visible is missing |
| `--play` | Start the game (Play) once the scene is open |
| `--simulate` | Start Simulate (physics only, seen through the editor's camera) once the scene is open |
| `--save-scene` | The editor saves the open scene to its file when it closes (with `--exit-after`: a scene opened and saved unattended) |
| `--exit-after <seconds>` | Close the application after this time |

## Keyboard and Mouse shortcuts

Vulkan editor (`ENV_MAP_VULKAN`):

* Camera Rotation: Right Mouse Button
* Camera Movement: W) forward, A) left, S) back, D) right, Q) down, E) up
* Fast Movement: Left SHIFT + W|A|S|D|Q|E
* Select: Left Mouse Button; add to or remove from the selection: CTRL or SHIFT + Left Mouse Button
* Gizmo Modes: 1) Translate, 2) Rotate, 3) Scale, 4) Disable
* Gizmo Snapping: Left CTRL while dragging
* New Scene: CTRL + N
* Open Scene: CTRL + O
* Save Scene: CTRL + S
* Save Scene As: CTRL + SHIFT + S
* Copy and Paste: CTRL + C, CTRL + V
* Rename: F2
* Delete: DELETE
* Play and Stop: CTRL + P
* Simulate and Stop: CTRL + SHIFT + P
* View > Play as on a Phone: from the next Play on the mouse is a finger, and the game shows what it shows on a phone (also `--as-phone`, in the player too)
* While the game runs: Escape gives the input (and a captured mouse) back to the editor, a click on the view gives it to the game

Older editor scenes (`EDITOR`, `EDITOR_IMGUIZMO`):

* Add Mesh or Model: Left CTRL + Left Mouse Button
* Camera Rotation: Right Mouse Button
* Camera Movement: W) forward, A) left, S) back, D) right, Q) down, E) up
* Fast Movement: Left SHIFT + W|A|S|D|Q|E
* Enable Gizmo: TAB + Left Mouse Button
* Toggle Gizmo Modes: 1) Translate, 2) Scale, 3) Rotate, 4) Disable
* Scene Save: Left CTRL + S
* Scene Reset: Left CTRL + R
* Scene Load: Left CTRL + L
* Toggle Wireframe Mode: R
* Copy scene object: Left CTRL + C
