# Testing tools

Scripts for checking the engine without sitting in front of it: run the editor or the player for a while, capture its
window, read what its log says, and compile files with GCC as the Linux CI build does. Logs and screenshots go to
`Tools/Testing/Output/`, which Git ignores.

| Script | What it does | Runs in |
|---|---|---|
| `Run-Engine.ps1` | Starts the editor or the player with a project or scene, closes it after some seconds, captures its window, summarizes the log | PowerShell |
| `Capture-Window.ps1` | Saves a running window as a PNG (all of it, or a part enlarged) | PowerShell |
| `Test-Picking.ps1` | Clicks on four objects of a scene in background editors and checks that each one gets selected (25 s) | PowerShell |
| `gcc-check.sh` | Compiles source files with GCC for errors only | WSL (Ubuntu with `g++`) |
| `gcc-check-changed.sh` | `gcc-check.sh` and `vulkan-free-check.sh` on every source changed since master, in parallel | WSL (Ubuntu with `g++`, `rsync`) |
| `vulkan-free-check.sh` | The renderer (`src/Renderer`) has no Vulkan: no Vulkan header in its sources' includes, no Vulkan call or type in its code (in CI too) | WSL (Ubuntu with `g++`) |
| `Sync-RacingTest.ps1` | Brings the Racing test copy (`C:\Workspace\Temp\RacingTest`) up to date with `Projects/Racing`, with the test driver on | PowerShell |
| `Sync-OutpostTest.ps1` | Brings the Outpost test copy (`C:\Workspace\Temp\OutpostPlayerTest`) up to date with `Projects/Outpost`, its Greybox with the test driver | PowerShell |
| `Compare-APIs.ps1` | Compares scenes and debug views on WebGPU, or with `-Rhi d3d12` on DirectX 12, with Vulkan: the difference of the viewports in numbers, and the pictures side by side. Without ray tracing, or on DirectX 12 both with it: `-RayTracing` (one comparison at a time: six editors with ray tracing made the driver reset itself). `-Without <features>` compares one API (`-Rhi vulkan` too) without these GPU features and with all of them. `-Baseline` adds a second Vulkan run, for scenes where things move; `-Play` compares the games running; `-Seconds 28` for scenes with light probes, which need time to settle; the windows stay in the background (`-Foreground`: on top); `-MaxSeconds` limits how long the windows keep opening | PowerShell |
| `Capture-OnLog.ps1` | Captures a window each time a line matching a pattern appears in the log (a test driver's photo moments) | PowerShell |
| `Run-Android.ps1` | Runs the player's app on a phone on a USB cable, closes it after some seconds, captures the screen, summarizes the log (see below) | PowerShell |
| `Measured-Fps.ps1` | The frame rate of a run, from its log: the line `FPS: ...` in the summaries of the two scripts above | PowerShell |
| `Make-ContactSheet.ps1` | Puts images side by side in one PNG (a clip's preview frames, a series of captures), cropped and scaled | PowerShell |

## Before you start

- **Build first.** The scripts run what is in `build/Debug` (`-Config Release` or `-Config RelWithDebInfo` for the others):

  ```powershell
  cmake --build build --config Debug --parallel -- /nologo /v:minimal
  ```

  Debug is several times slower than the others, but fast enough to play in (measured 2026-12-28 in the maximized editor
  with validation: the shooter's night base 18 fps, 1-3 before `MORAVA_FAST_DEBUG`; the racing circuit 111 fps). That CMake
  option (on by default, Visual Studio only) optimizes the libraries in `vendor/`, inlines small header functions, uses
  faster matrix multiplications and leaves out the lists of iterators; the engine's own code stays unoptimized, for
  breakpoints and stepping. Configure with `-DMORAVA_FAST_DEBUG=OFF` to step through a library, or to find an iterator
  used after its container changed. **RelWithDebInfo** is optimized and
  keeps the debug symbols, with breakpoints and the call stack in Visual Studio (stepping jumps where the optimizer moved
  code, and some variables show as optimized away). Asserts are off in it, as in Release (`HZ_RELEASE`). Build it with
  `--config RelWithDebInfo`; it goes to `build/RelWithDebInfo`.

  Close an open editor before building: Windows locks its executable and the link fails (`LNK1168`).
- **The player reads cooked files.** It doesn't link assimp or shaderc (Phase 10.3): build a pack and run that, or open the
  project in the editor once so its caches are filled. A pack older than its project still runs, as it was built: the
  log warns (`The pack ... is older than its project`) with the files changed since, and the window's title says so.

  ```powershell
  # From the repository's root: writes <Project>\Build\Game.mpak and the game's scripts beside it. Exit code 1: not written
  .\build\Debug\MoravaEngine.exe --build-pack D:\Workspace\Temp\Sample\Sample.mproject
  .\Run-Engine.ps1 -Extra "--pack D:\Workspace\Temp\Sample\Build\Game.mpak"
  ```
- **Keep test logs on C:.** The engine flushes each log line, and on disk D: each took about 30 ms when measured (2026-11-05): a
  game logging to D: took over two minutes to start, against 2.6 s with its log on C:.
- **Use a windowed project.** The sample project (`Projects/Sample`) starts fullscreen and takes over the screen. Copy it
  to a test folder (for example `D:\Workspace\Temp\Sample`), set `Fullscreen: false` (and `VSync: false` to measure
  without waiting for the display) in its `.mproject`, and run that copy.
- **The player remembers.** A game keeps the player's settings and save data in the user's folder
  (`%APPDATA%\<Company>\<Product>\Settings.yaml` and `SaveData.yaml`; the editor's Play uses the project's `Library`
  folder): a test copy that shares the product name of a game installed here shares its files. Give the copy its own
  `ProductName` in its `.mproject`, and delete the files to start from the project's settings again.
- **Several at once.** Two or three engines can run at the same time (`Start-Job`), each captured by its own
  `Run-Engine.ps1`. Start them a few seconds apart: the prefab self-test writes one file in the temporary folder, and two
  engines starting in the same second make it fail. Give them more time to load, use a windowed project (a fullscreen
  player minimizes the other), and don't compare their frame rates.
- **PowerShell scripts** are not signed. If PowerShell refuses to run them, start them with
  `powershell -ExecutionPolicy Bypass -File .\Run-Engine.ps1 ...`.

## Run-Engine.ps1

Starts the player (or with `-Editor` the editor), lets it run for `-Seconds` (the engine's `--exit-after`), waits until
it closes, and prints a summary:

- how many **Vulkan validation messages** the log has (lines with `VulkanDebugCallback`),
- **problems**: script errors and exceptions, failed self-tests, files that couldn't be opened or loaded,
- a **crash**: "IT CRASHED or ended with an error", when the program's own exit code isn't 0,
- the game loop's counters, and in the editor whether Play's Stop gave the edited scene back unchanged.

The exit code is 0 when there were no validation messages, no problems and no crash, 1 otherwise, so it can be used in other
scripts. The whole log is in `Output/MoravaPlayer.log` (or `MoravaEngine.log`).

| Parameter | Meaning |
|---|---|
| `-Editor` | The editor (`MoravaEngine.exe`); without it, the player (`MoravaPlayer.exe`) |
| `-Project <file>` | A `.mproject`: the player plays its start scene, the editor opens it. Or a project's name (`Racing`): see below |
| `-Scene <file>` | An `.mscene`: this scene instead of the project's start scene. Or a scene's name (`TestTrack`): see below |
| `-Seconds <n>` | How long it runs after starting up (default 20) |
| `-Play`, `-Simulate` | The editor starts Play or Simulate once the scene is open |
| `-DebugOverlay` | Starts with the debug overlay (F3) shown |
| `-Background` | `--background`: the window opens behind all others and never takes the focus or the mouse, no sound, no fullscreen, so tests can run while someone works on the computer. Don't minimize it: then nothing is drawn, and there is no screenshot |
| `-NoValidation` | `--no-validation`: the editor or the player without Vulkan's validation layer (on WebGPU: without Dawn's own checks), so frame rates are a built game's without building it (the editor's View > Vulkan Validation does the same, saved; `--validation` wins over both) |
| `-Maximize` | Maximizes the window when it appears |
| `-Capture <name.png>` | A screenshot of the window, in `Output/` (or at the path given) |
| `-CaptureAfter <s>` | When to take it, in seconds after the window appeared (default: 3 s before it closes) |
| `-Crop x,y,w,h`, `-Zoom <n>` | Keep only that part of the screenshot, enlarged (pixels stay sharp) |
| `-Config <name>` | `Debug` (default), `Release`, `RelWithDebInfo` or `MinSizeRel` |
| `-Log <file>` | Where the log goes (default `Output/<exe>.log`) |
| `-Exe <file>` | A built game's executable (File > Build Game, `--build-game`) instead of the editor or the player: run from its own folder, as shipped, so **without Vulkan's validation layer**. Measure frame rates this way: the player on a project folder validates every call (in the shooter's base 33 fps instead of 86, about 5 µs a draw; found 2026-12-07). The game logs to `%LOCALAPPDATA%\Morava Games\<exe's name>\Player.log`, copied to `-Log` when it closes. Its scenes are in its pack: `-Scene Scenes/Base.mscene` (the path, not the name) |
| `-Extra <options>` | More engine options, as written on its command line (see below) |

Relative paths are resolved from the folder you run the script in.

### Examples

From `Tools/Testing`:

```powershell
# The player on the sample copy's start scene, with the debug overlay, and a screenshot
.\Run-Engine.ps1 -Project D:\Workspace\Temp\Sample\Sample.mproject -DebugOverlay -Capture player.png

# Another scene of the project
.\Run-Engine.ps1 -Project D:\Workspace\Temp\Sample\Sample.mproject -Scene D:\Workspace\Temp\Sample\Scenes\Erika.mscene

# The editor maximized, the game running in Play for 40 seconds, then stopped: the summary says whether the edited
# scene came back unchanged
.\Run-Engine.ps1 -Editor -Project ..\..\Projects\Sample\Sample.mproject -Play -Maximize -Seconds 40 -Capture editor.png

# A photo of a place, in Edit: the editor's view from x, y, z (meters), pitch (degrees, down), yaw (degrees, left of
# North), without the editor's overlays (the nav mesh, the scripts' drawings, the icons, the colliders); the viewport
# only (the editor maximized at 2560 x 1369: its panels round it). The shooter's base's barracks:
.\Run-Engine.ps1 -Editor -Project Outpost -Scene Base -Maximize -Seconds 12 -Extra "--camera","4,2.5,36,0,-40","--clean-view" -Capture barracks.png -Crop 440,85,1640,800

# Only the debug overlay's top rows and graph, twice as big (the player in a 1280x720 window)
.\Run-Engine.ps1 -Project D:\Workspace\Temp\Sample\Sample.mproject -DebugOverlay -Capture graph.png -Crop 960,40,320,100 -Zoom 2

# As on a GPU without ray tracing, with a debug view (8: Probe Irradiance Only)
.\Run-Engine.ps1 -Editor -Scene ..\..\Scenes\Old_Stove_Corner.mscene -Extra "--no-ray-tracing", "--debug-view", "8"
```

### On a phone

The app is made by `Tools/Android/Build-App.ps1` from a pack (`Build-Games.ps1`: an app for each of our games), and run by `Run-Android.ps1`. The first build downloads Google's GameActivity and the libraries it needs (10 MB) into `build/Android/libraries`. The phone needs USB debugging (Developer options), on Xiaomi also "Install via USB"; HyperOS asks on the phone's screen before a new app is installed, for about 10 seconds. Only an app built for debugging (the default; `-Shipping`: not) takes the engine's options.

```powershell
build\RelWithDebInfo\MoravaEngine.exe --build-pack Projects/Sample/Sample.mproject --pack-output C:/Workspace/Temp/SamplePack --pack-platform android --background
Tools\Android\Build-App.ps1 -Config Release -Pack C:\Workspace\Temp\SamplePack\Game.mpak
Tools\Testing\Run-Android.ps1 -Apk build\Android\arm64-v8a-Release\app\MoravaPlayer.apk -Scene Scenes/Level1.mscene -Seconds 10 -Capture level1.png -Extra "--quality Low --debug-overlay"
# The app's life: Home and back every 4 seconds; and Home during a first start, which takes longest
Tools\Testing\Run-Android.ps1 -Seconds 16 -HomeEvery 4
# a controller that isn't there: walks forward for three seconds, jumps, and opens the pause menu
Tools\Testing\Run-Android.ps1 -Scene Scenes/Level1.mscene -Seconds 16 -Gamepad "3:LeftY=-1 6:LeftY=0 8:A 10:Start"
Tools\Testing\Run-Android.ps1 -Seconds 6 -FirstStart -HomeWhileLoading
# fingers that aren't there (x and y from 0 to 1, as in the picture): a tap, a finger that moves, two at once, and the Back button
Tools\Testing\Run-Android.ps1 -Scene Scenes/Touch.mscene -Seconds 16 -Touch "2:0.25,0.89 4:0.45,0.89>0.6,0.89 6:0.3,0.4>0.7,0.4+0.3,0.6>0.7,0.6 9:Back"
# fingers that stay on the glass, a to e: one holds Gas, slides up (a gear up) and down again, while another steers
Tools\Testing\Run-Android.ps1 -Package com.dtrajko.racing -Scene Scenes/Circuit.mscene -Seconds 20 -Touch "1:a=0.918,0.829 2.6:a=0.918,0.72~0.15 2.9:a=0.918,0.829~0.15 5:b=0.15,0.75 5.2:b=0.17,0.75~0.2 6:b=up 19:a=up"
# The phone turned all the way round, and from one side to the other (an app made with -Orientation Both)
Tools\Testing\Run-Android.ps1 -Seconds 20 -Rotate
Tools\Testing\Run-Android.ps1 -Seconds 16 -Flip
```

With `-Validation <folder>` the app has Khronos' validation layer for Android (`libVkLayer_khronos_validation.so`, from the releases of KhronosGroup/Vulkan-ValidationLayers; not in the repository), and the summary counts its messages.

### The engine's own options

What `-Extra` can pass (both executables read them; `src/Core/Application.cpp` has the full list):

| Option | Meaning |
|---|---|
| `--project <file or name>` | Opens the project (the player: plays it). A name is a project in the repository's `Projects` folder: `--project Racing` is `Projects/Racing/Racing.mproject` (or the only `.mproject` in `Projects/Racing`). A file is used as it is |
| `--scene <file or name>` | Opens this scene instead of the project's start scene. A name (without `.mscene`, or with a subfolder: `Levels/Level1`) is looked for in the project's folder and its `Scenes` folder, without `--project` in the repository's `Scenes` folder (`--scene Old_Stove_Corner`). The log says what a name became, or where it looked |
| `--debug-view <n>` | Starts with entry n of the Environment panel's Debug View list (0 Off, 7 Diffuse Surface Shading, 8 Probe Irradiance Only, 10 Ambient Occlusion, 18 Path Traced, 24 Light Grid) |
| `--wireframe` | The editor starts with every model's wireframe (the Environment panel's Wireframe: All) |
| `--without <feature>[,<feature>]` | As on a GPU without these optional features, to see and check what replaces them: `ray-tracing`, `texture-compression`, `astc-textures` (a phone's), `read-write-textures` (the light probes' update), `float32-filter` (32-bit float images filtered), `depth-clamp`, `wireframe`, `wide-lines`, `timers`, `statistics`, or `all`. The graphics API doesn't get them either, so with `--validation` a pass that uses one all the same is reported. What each is for: `src/RHI/GpuFeatures.cpp`, or the Renderer Stats panel (GPU > What it can do) |
| `--basic` | The renderer's Basic level, as on a GPU that allows 16 textures in a shader and has no cube map arrays (docs/rendering/RHI_Plan.html, G2.4). With `--rhi webgpu` the device gets WebGPU's guaranteed limits only. With `--webgpu-shaders` and `--d3d12-shaders`: the shaders of that level. `Compare-APIs.ps1 -Basic` compares it with the normal level |
| `--no-basic` | On a phone: the normal level, where the player takes the Basic one by itself unless the GPU is very fast |
| `--vulkan 1.1`, `--vulkan 1.1-bare` | The renderer as on a phone with Vulkan 1.1, without ray tracing; `bare`: also without the extensions for timeline semaphores and query resets, as on an old one. With `--validation` the layer reports whatever needs more |
| `--lose-window <seconds>` | After each such time the program is paused and its window has nothing to draw into for a second, as when an app leaves a phone's screen and comes back (Vulkan) |
| `--pause-app <seconds>` | The same with the window staying: the program is paused for a second, its picture stays. The player also pauses when another window gets the focus, but not with `--background`, `--exit-after` or `--frame-stats` |
| `--script-library <file>` | The player takes the game's C# scripts from this native library, compiled ahead as on a phone, instead of starting .NET. Build it with `cmake --build build --config Release --target MoravaSampleScriptLibrary` (or `MoravaRacingScriptLibrary`, `MoravaOutpostScriptLibrary`): `build/Release/ScriptLibrary/Sample/MoravaGame.dll`. After a change of the scripts or of ScriptCore build it again: a library older than the engine's functions is refused |
| `--as-phone` | The game as on a phone: the mouse is a finger (no cursor, no mouse look) and the scripts' `Application.IsMobile` is true. In the editor the same as View > Play as on a Phone |
| `--no-ray-tracing` | The same as `--without ray-tracing` |
| `--gpu <number or name>` | The GPU that draws, by its number in `--list-gpus` or a part of its name (default: the best one that can run the engine) |
| `--list-gpus` | The computer's GPUs for each API in the log, with what each can do and which one would be used; nothing starts |
| `--measure-gpus` | Measures the speed of every GPU now, whatever `Resources/Cache/GpuSpeeds.txt` holds, each in a hidden run of the same program (the editor and the player do it by themselves with two or more GPUs, once for each driver). To see what a bad driver does: `MORAVA_GPU_SPEED_TEST=crash` or `hang` in the environment |
| `--gpu-memory` | What is in the GPU's memory when the program ends, the 40 largest entries, in the log (the editor: Renderer Stats > GPU > Memory) |
| `--texture-detail full\|reduced\|swap` | Material maps whole, or without their largest levels as at Low, whatever the quality level. `swap`: the editor changes between the two every two seconds, to test reading them again |
| `--no-vulkan` | As on a computer without Vulkan: the program goes on with WebGPU where it can. With `--gpu basic` the processor draws (Microsoft's software renderer): slow, but a second "GPU" to test with |
| `--no-d3d12` | As on a computer without a GPU for DirectX 12: a game built for it goes on with Vulkan |
| `--rhi vulkan\|webgpu\|d3d12` | The graphics API: Vulkan (default), WebGPU (a build with `MORAVA_WEBGPU`; docs/rendering/RHI_Plan.html, W1.4), or DirectX 12 (a build with `MORAVA_D3D12`, D1.3). With `d3d12`, `--validation` turns on its debug layer, and the environment variable `MORAVA_D3D12_GPU_VALIDATION=1` its slow checks on the GPU (more than a minute before the first frame). A finished game's default is its project's `Build.GraphicsAPI`; one built for Vulkan has no shaders for WebGPU. The summary then counts that API's messages too. To compare the two, give Vulkan `--no-ray-tracing` |
| `--webgpu-api vulkan\|d3d12` | What WebGPU runs on (default: Vulkan; a finished game: Direct3D 12). With `d3d12` the first start of all compiles the pipelines for several seconds with the window already open: `-CaptureAfter 17` for that one. Later starts read them from `Resources/Cache/Pipelines` (delete the folder to measure a first start) |
| `--frames-in-flight 1\|2` | Vulkan: 2 (default) records the next frame while the GPU draws the last; 1 waits for the GPU after each frame, as before 2026-11-14 (to compare). With `--frame-stats`, the log adds the waits for the GPU outside the frame's submission: one a frame means something in the frame loses the overlap |
| `--fps-limit <n>` | The player: a frame rate limit for this run (0: none), whatever the player chose. With `--frame-stats` the CPU stages show *Frame rate limit (waits)* |
| `--no-vsync` | The player without VSync for this run, whatever the project or the player chose. Use it to measure frame rates: with VSync they stop at the screen's (Outpost has VSync on) |
| `--on-battery` | The player acts as if the computer ran on its battery: the battery frame rate limit applies (the project's, 60 by default), to check it on a desktop |
| `--no-texture-compression` | The same as `--without texture-compression`: material maps from their images, or decoded from a pack's cooked maps |
| `--pack <file>` | The player runs the game in this pack (`Game.mpak` here or beside the executable is found without it) |
| `--build-pack <file.mproject>`, `--pack-output <folder>`, `--pack-platform android` | The editor builds the project's pack and exits, without a window; for a phone with ASTC textures, which the player decodes on a computer, so such a pack can be tried there (not through `-Extra`: run it directly) |
| `--build-game <file.mproject>`, `--build-output <folder>` | The editor builds the project's game to ship and exits, without a window (File > Build Game runs the same; not through `-Extra`) |
| `--validation` | A shipped game with Vulkan's validation layer, which it otherwise doesn't load |
| `--validation-sync` | `--validation`, and the layer's synchronization checks: missing barriers (a pass reading what another still writes), the buffers and images shaders reach through their sets included. Slow; the usual checks don't see these. Known message: the particles' spawn dispatches (`WRITE_AFTER_WRITE` on the particle pool: they write their own parts without a barrier between them, on purpose) |
| `--verbose` | A shipped game logs everything (its log starts at the info level) |
| `--crash-test <kind>` | The player crashes, to check what is left behind: `start` (before its window), `abort`, `terminate`, `overflow`, `frame` (in its first frame), `gpu` (after 120 frames the graphics device is lost; the editor too, which must save its unsaved change as `<Scene>_Recovered.mscene`), `gpu-restart` (the same, and the game starts itself again without asking; `Player-previous.log` is the first run's). Exit code 3 of the player after a lost GPU |
| `--quality <tier>` | The player draws with this quality tier (`Low`, `Medium`, `High`, `Ultra`; `Auto`: the GPU's), whatever the player chose; the choice in the settings file stays |
| `--render-scale <percent>` | The scene drawn at this share of the view's width and height, 50 to 100, then scaled up; whatever the quality tier, the player or the Environment panel says (editor and player). To compare pictures: the same `--camera` with 100 and 67 |
| `--slow-gpu <factor>[:<seconds>]` | The automatic render scale takes the GPU for this many times slower than it is, to see it work on a fast one: `--slow-gpu 6:15` slow and as it is in turn, 15 seconds each (player, and the editor's Play). Only while the render scale is Automatic; the frame rate itself stays. With `--frame-stats` too, to see what a change of the scale costs (that option alone keeps the scale as it is) |
| `--select <name>` | Selects the entity of that name (to capture the selection outline or the gizmo) |
| `--preview-animation <file.manim>[,...]` | The editor's animation preview, on the model that uses this controller: the scene's, or one of the project's prefabs and scenes (`--project` is needed, `--scene` isn't). After the file, separated by commas: a state (`Run`, a layer's `UpperBody:Reload`) or `*` for the state machine, parameters (`Speed=4`), `@0.4` to stop at that share of the clip (0 to 1), `once` for Loop off. E.g. `--preview-animation ...\Assets\Animators\Guard.manim,UpperBody:Reload,@0.4` |
| `--pick x,y` | The editor selects the mesh a click at that place of the viewport would, two seconds after the scene is open, and logs its name and the point hit. From the viewport's middle: x -1 to 1 to the right, y -1 to 1 up: `--pick 0,0` |
| `--frame-stats [seconds]` | At exit, logs the frames' times: the average frame rate, the median, the 1% low (the frame rate of the slowest 1% of frames), the worst frame, and the share of frames slower than 120 and 60 fps. The first seconds (default 5) are left out. For the racing game's budget (Medium: 120 fps, never under 60), e.g. `-Config Release -Extra "--pack ...\Game.mpak --quality Medium --frame-stats 8"`. Also logged, averaged over the same frames: the CPU's time in each stage of the main loop, each followed by the stages inside it, the renderer's Draw and the game's systems (`CPU: ...`: scripts, physics, the game's UI, the models submitted, the passes recorded; `src/Core/CpuStats.h`, live in the editor's Renderer Stats panel and the player's F3 overlay), and every GPU pass of the Stats panel with its draw calls and triangles (`Profiler: <pass>: ... ms`; a top level pass also with its rasterized primitives and fragment shader invocations, where the GPU has pipeline statistics). The GPU's total against the CPU's frame time says which of the two holds the frame back. The scripts' stages open to one per script class (`Outpost.Guard`, `Outpost.HudMap`: those over 5 µs a frame), and the slow frames are listed after them (`CPU: slow frame ...`: 1.7 times the usual frame and 4 ms more, at most 40), each with the stages that took a millisecond or more longer than usual: a hitch's cause at a glance |
| `--save-scene` | The editor saves the open scene when it closes (a scene opened and saved unattended) |
| `--bake-navmesh` | The editor bakes the startup scene's navmesh (its Nav Mesh's Bake) and writes `<Scene>.mnav`; the exit waits for the bake. The log lists the islands with the heights each spans: `-Editor -Project Outpost -Scene Greybox -Extra "--bake-navmesh"` |
| `--nav-path x,y,z,x,y,z` | The editor shows the navmesh's two-click path (the Nav Mesh's Test Path) between the two points, the Nav Mesh selected, and logs its corners, length, whether it reaches the end and whether the straight walk is clear (no spaces between the numbers): `-Editor -Project Outpost -Scene Greybox -Capture path.png -Extra "--nav-path 0,0.05,10,-4,3.55,-9"` (the barracks' upper floor by the stairs) |

## Capture-Window.ps1

Saves the window of a running process, even when other windows cover it. `Run-Engine.ps1` uses it; on its own it is
useful while you run the engine yourself:

```powershell
.\Capture-Window.ps1 -Name MoravaEngine -Out D:\Workspace\Temp\editor.png
.\Capture-Window.ps1 -Id 12345 -Out graph.png -Crop 972,86,302,46 -Zoom 4
```

`-Name` takes the newest process of that name that has a window; `-Id` a process by its ID. Coordinates for `-Crop`
are pixels of the whole window, title bar included: take one full screenshot first to find them.

A known flaw of the capture (PrintWindow), not of the renderer: around very bright bloom (additive particles in a dark
scene) the PNG can have holes, pixels with all four channels 0, which an image viewer shows as white or as its background.
The window itself has none (found 2026-11-15 with the particles' sparks: the same frame grabbed another way was whole). A
hole is never a value the engine wrote: its images are opaque. Don't use Alt+PrintScreen instead: on this machine it opens
Dropbox's screenshot window.

## Sync-RacingTest.ps1

The racing game is tested on a copy with its own project name (RacingTest: its own settings and save data in
`%APPDATA%\Morava Games\RacingTest`, a window instead of fullscreen), so a test never touches the settings of the real
game. The script mirrors the project's Assets, Scenes, Settings, Tracks and Foliage into it and copies the scripts (not
the copy's own script project, which builds `RacingTest.dll`, nor its probe scripts), then turns on the test driver in
its Circuit scene (`-NoTestDriver` leaves it off). Then build its game and run it:

```powershell
.\Tools\Testing\Sync-RacingTest.ps1
build\RelWithDebInfo\MoravaEngine.exe --build-game C:\Workspace\Temp\RacingTest\RacingTest.mproject
C:\Workspace\Temp\RacingTest\Build\win-x64\RacingTest.exe --exit-after 20 --debug-overlay --frame-stats 8 --fps-limit 120
```

A shipped game logs to `%LOCALAPPDATA%\Morava Games\RacingTest\Player.log`, not to the console.

## Sync-OutpostTest.ps1

The shooter is tested on a copy with its own project name (OutpostPlayerTest: its own settings) whose Greybox scene has
two more entities: a low slab the crouch test walks under, and `PlayerTest`, a C# test driver
(`<copy>\Scripts\PlayerTest.cs`, only in the copy) that drives the player through a timed list of commands and logs
`PlayerTest PASS`/`FAIL` lines. The script mirrors the project's Assets, Settings and Levels into the copy, copies the
game's scripts beside `PlayerTest.cs`, and writes the game's Greybox with the two entities added. Then build the copy's
scripts and run it in the editor's Play:

```powershell
.\Tools\Testing\Sync-OutpostTest.ps1
dotnet build C:\Workspace\Temp\OutpostPlayerTest\Scripts\Outpost.csproj "-p:MoravaScriptCoreDir=$PWD\build\Debug/"
.\Tools\Testing\Run-Engine.ps1 -Editor -Play -Maximize -Project C:\Workspace\Temp\OutpostPlayerTest\Outpost.mproject -Seconds 300 -DebugOverlay
```

Without `-p:MoravaScriptCoreDir` the scripts build against the last ScriptCore copied into the project, and the editor
runs an old one. The driver stops the game's time for its photos (`Time.TimeScale` 0 for a second or three): `-Seconds`
counts them. The whole test takes about 300 seconds (`-Seconds 300`; Phase 4.1's Navigation section added 2026-11-27,
Phase 4.2's Lift section 2026-11-29, Phase 5.1's Guards section 2026-12-01, Phase 5.2's Fight section 2026-12-02:
`-Seconds 330`; Phase 5.3's Bodies and Tactics sections: `-Seconds 420`; Phase 5.4's Budget section: `-Seconds 440`; Phase 5.5's quiet start in the second load: `-Seconds 470`; Phase 7.1's mission after it: `-Seconds 500`; 7.1.1's: `-Seconds 510`).
The training dummies are the test's only (Phase 5.4): the sync adds them to the copy's greybox from
`Outpost_Dummies.mscene-part`; the game's greybox has none. The guards are off duty, blind and deaf
through the other sections (`Guard.OnDuty`, `Guard.Senses`: they stand where they start), on duty in their own, with
their senses only in the Fight, Bodies and Tactics sections (the alarm reaches only guards with their senses).
The run pauses ("C#: Paused" in the log) when the window loses focus: leave the PC alone while it runs. Don't run anything heavy beside it (a GCC check in WSL, a Blender script): the
frames slow down, the game's time falls behind the run's and the last sections don't run.

**One section** (added 2026-11-22: checking the sniper waited through 75 s of earlier stages): set `OUTPOST_TEST_START`
to `Sidearms`, `Sniper`, `Sights`, `Health` (about 40 s: health, armor, the pickups, dying) or `Hud` (about 30 s: the damage
direction, the weapons' slots, the objectives), `Map` (about 30 s: the minimap and the big map, the cut upstairs, then
the rest), `Navigation` (about 40 s: the doors and the Use prompt, the locked door, paths round it and the electric
floor, the Test Walker opening a door on its way, then the rest), `Lift` (about 30 s: the lift up with the player, off onto the roof, called down from the foot, the Test Walker up its Nav Link; formerly `Ladder`, about 43 s: the ladder's prompt, up it in
both views with the hands and the feet on the rungs, on at the top, W held, the step out onto the roof by itself, on again from the top
and down, letting go,
the Test Walker up its Nav Link, then the menus), `Guards` (about 35 s: the three guards off duty, their routes on the
navmesh; on duty, the barracks' guard walking from the alley through the shut east door, which it opens, the roof's
calling the lift up, riding it down and walking off to its yard point; the yard's shot dead by the player: its hitboxes
hit, its capsule out of the world, its rifle dropped as an ammo pickup; `-Seconds 50`), `Fight` (about 20 s: the
lift's arrows, a door's prompt from half a meter, the roof's guard not noticing the crouched player, hearing it sprint,
fighting, hitting it, chasing and searching; the barracks' guard coming after a shot behind it; with the guards' debug
views on in its photos; the roof's guard raising the alarm after fighting a while), `Bodies` (about 36 s,
`-Seconds 55`: a guard at the lift's foot searching the roof after a shot heard there, by the lift; shot dead with its
back to a wall, it falls clear; shot dead on the barracks' stairs, laid down their slope, its rifle resting on the steps;
the player up the stairs over the body, unhurt), `Tactics` (about 22 s, `-Seconds 45`: two guards of one group made
from the prefab in the north yard: the first fights from behind the low wall, ducking and rising to fire, the second
comes, the alarm by radio after a while and the HUD's ALARM; the first shot dead, the second finds its body and raises
the alarm again), `Budget` (about 18 s, `-Seconds 40`: the difficulty Normal, its guards and the scales; then 25 guards,
made from the prefab up to 25 alive, the alarm raised so all search or fight: the guards' scripts' time a fixed step,
by part, logged and checked) or `Menus` (then the main menu,
whose `MenuTest`, put there by the sync, opens Settings and chooses Hard in its difficulty list, then Play: the greybox
again on Hard, the Hard-only guard there, its doors and lift checked in the second load, then the quiet start: 15 s at the
start with every guard on duty, none noticing; Normal set back after; then the mission (Phase 7.1, on Hard: its three
objectives, the documents taken, through the north gate: Mission Complete and its numbers, on again, killed: Mission
Failed, Last checkpoint; 7.1.1: first the start's cover, crouched hidden from 12 to 40 m and shots over it standing, the
walls all round with the gate open, then the alarm on the way failing its optional objective only). In the sections the
mission doesn't end (its `Watching` off: they die and raise the alarm on
purpose); the HUD section checks its objectives, the briefing's banner and the exit refused before the documents. The
first load starts at the old start, (0, 0, 16),
where the test's walks were laid out) (about 25 s: the pause menu, Settings, the Controls screen,
Last checkpoint; on real time while paused) and the driver starts there: its clock just before the section's first stage, and
what the earlier stages leave behind for it (the dummies, the weapon effects) found; the rest of the game is fresh (the
dummies standing, every weapon full, the rifle out). The sections then run to the end. Unset, the whole test runs.

```powershell
$env:OUTPOST_TEST_START = "Sniper"   # about 45 s: the sniper and the sights
.\Tools\Testing\Run-Engine.ps1 -Editor -Play -Maximize -Project C:\Workspace\Temp\OutpostPlayerTest\Outpost.mproject -Seconds 45 -DebugOverlay
Remove-Item Env:OUTPOST_TEST_START
```

**The firefight** (Phase 9, added 2026-12-15): the budget is measured in the base, in a built game. `-Fight` puts `FightTest`
(the copy's `Scripts\FightTest.cs`) in the copy's Base: the player in the yard (healed, firing over the guards' heads); at 8 s the
alarm where it stands, the guards that come fought as they come; at 34 s every guard of the base in front of it. Each part's frame
rate, 1% low and slow frames are logged (`FIGHT: ...`). About 60 s:

```powershell
.\Tools\Testing\Sync-OutpostTest.ps1 -Fight
build\Release\MoravaEngine.exe --build-game C:\Workspace\Temp\OutpostPlayerTest\Outpost.mproject
.\Tools\Testing\Run-Engine.ps1 -Exe C:\Workspace\Temp\OutpostPlayerTest\Build\win-x64\OutpostPlayerTestPlayerTest.exe -Scene Scenes/Base.mscene -Maximize -Seconds 56 -Extra "--frame-stats 36 --quality Medium"
```

`--frame-stats 36` measures the last part (every guard); `--frame-stats 9 -Seconds 34` the guards that come.

**Any test in the base** (Phase 10.2, added 2026-12-15): `-BaseTest <Class>` puts the copy's `Scripts\<Class>.cs` in the copy's
Base and BaseNight as `-Fight` puts FightTest (`-Fight` is `-BaseTest FightTest`). `RocksTest` checks the rocks at the west
wall, then those at the east wall: from their foot the player walks at the wall and jumps until it is over it, on the yard's
ground and unhurt (`RocksTest PASS west over the wall in 4.4 s`), then from inside walks and jumps at the wall for 4 s and
stays in (`PASS west no way back out`). About 40 s, in the editor:

```powershell
.\Tools\Testing\Sync-OutpostTest.ps1 -BaseTest RocksTest
dotnet build C:\Workspace\Temp\OutpostPlayerTest\Scripts\Outpost.csproj "-p:MoravaScriptCoreDir=$PWD\build\RelWithDebInfo/"
.\Tools\Testing\Run-Engine.ps1 -Editor -Config RelWithDebInfo -Project C:\Workspace\Temp\OutpostPlayerTest\Outpost.mproject -Scene Base -Play -Seconds 40 -Maximize
```

**The base by night** (Phase 10.1, added 2026-12-15): the sync copies `BaseNight.mscene` (made from the base by
`Tools/LevelBuilder/make_variant.py`), its `.meta` and navmesh, and lists it in the copy's project; with `-Fight` it gets
`FightTest` too: the same firefight by night, `-Scene Scenes/BaseNight.mscene` (its floodlights' shadow maps the
difference).

## Capture-OnLog.ps1

Watches a log as the engine writes it and captures the window (`Capture-Window.ps1`) each time a line matches a pattern,
after a short delay: a test driver logs `PlayerTest: photo ...` and holds the game still while it is taken. Start it in
the background just before the run:

```powershell
$job = Start-Job { & "$using:PWD\Tools\Testing\Capture-OnLog.ps1" -Name MoravaEngine -Pattern "PlayerTest: photo" -Prefix shot }
.\Tools\Testing\Run-Engine.ps1 -Editor -Play -Maximize -Project ... -Seconds 116
Receive-Job $job -Wait    # Output\shot_1.png, shot_2.png, ... with the lines they were taken for
```

## Make-ContactSheet.ps1

Puts images in a grid in one PNG, in name order: `-Pattern` (a wildcard path), `-Columns`, `-Crop x,y,width,height` (of
each image, e.g. the viewport of a window capture), `-Scale`, `-Labels` (the file names under them). For a clip's
preview frames from the Blender scripts, or a series of captures, to look at as one picture.

```powershell
.\Tools\Testing\Make-ContactSheet.ps1 -Pattern "D:\Workspace\Temp\OutpostPoses\getup\Get_Up_side_*.png" -Columns 9 -Scale 0.5 -Out Output\getup.png
```

## vulkan-free-check.sh

The renderer talks to the RHI only (docs/rendering/RHI_Plan.html, R4.4c). This lists each of its sources' includes, as the
preprocessor finds them without the precompiled header (that one brings Vulkan to every file, for the frames in
flight shim), and fails on a Vulkan header among them (`vulkan/`, the Vulkan Memory Allocator, `RHI/Vulkan/`,
`Platform/Vulkan/`) or a Vulkan call, type or constant in the file's own code (comments left out). Without arguments
it checks all of `src/Renderer` (its `Resources` too), `src/Platform/RHI`, the scene's files in `src/Scene` and the editor's layers in `src/Editor` (161 files, one on
each processor); the CI's Linux GCC Vulkan job runs it.

```bash
MSYS_NO_PATHCONV=1 wsl bash Tools/Testing/vulkan-free-check.sh
MSYS_NO_PATHCONV=1 wsl bash Tools/Testing/vulkan-free-check.sh src/Renderer/Water.cpp
```

A failure names the header and the line: find where it comes from with `g++ -H` (the include tree), usually an engine
header that includes more than it needs.

## gcc-check-changed.sh

A branch's changed sources (against master, or the commit given), each compiled as the Vulkan and the OpenGL build compile
it, then `vulkan-free-check.sh`. It works on a mirror of the sources and headers on WSL's own disk
(`~/morava-gcc-mirror`) and uses two thirds of the processors: 138 compiles in a little over a minute
(2026-12-23), where about 200 through `/mnt/d`, in six groups, had taken about 18 minutes. The first run fills the mirror (about two minutes more).

```bash
MSYS_NO_PATHCONV=1 wsl bash Tools/Testing/gcc-check-changed.sh
MSYS_NO_PATHCONV=1 wsl bash Tools/Testing/gcc-check-changed.sh HEAD~1
```

Don't run it beside a game test: it takes the processors the test's timing needs.

## gcc-check.sh

The Windows build uses MSVC; Linux CI uses GCC, which rejects a few things MSVC accepts (comparing two different enum
types, a missing `#include` that MSVC's headers happened to bring in). This compiles files with GCC for errors only,
without linking, in a few seconds per file. Run it in WSL from the repository root, with paths relative to it:

```bash
wsl bash Tools/Testing/gcc-check.sh src/UI/DebugOverlay.cpp src/Player/PlayerLayer.cpp
```

Files are compiled as the Vulkan build compiles them. Code shared by every graphics API (`src/Core` and the like) is
also built for OpenGL and DirectX 11, where the Vulkan-only sources (`Renderer/` but its `QualityTier.h`, every path with "Vulkan" and `Scene/EditorAppScene`, as
`CMakeLists.txt` sorts them) are left out. Such a file still compiles when it includes one of their headers, but the
build fails when it links: the functions behind the header aren't there. Guard those includes and calls with
`#if defined(GRAPHICS_API_VULKAN)`. With `--api opengl` (or `directx11`) the check compiles the files for that API and
also lists any Vulkan-only header they still include:

```bash
wsl bash Tools/Testing/gcc-check.sh --api opengl src/Core/ResourceManager.cpp
```

```
== src/Core/ResourceManager.cpp
Vulkan-only header included (not linked without Vulkan): src/Renderer/RenderTexture.h
```

From Git Bash, put `MSYS_NO_PATHCONV=1` in front (otherwise Git Bash rewrites the paths). Each file is printed, then
its errors, if any; the exit code is 1 when a file had errors. Warnings are left out. WSL needs `g++` (in Ubuntu:
`sudo apt install g++`); the headers come from the repository's `vendor` folder.

## What can't be automated

- **Keys and the mouse.** Windows lets a program send keys to another window only while it is in front, and refuses to
  bring it to the front while you use the computer. Test input yourself, or let a C# script in a test copy of the project
  drive the game (call the game's methods, check the results, `Log` a PASS or FAIL line): `Run-Engine.ps1` then shows
  any exception it throws, and its lines are in the log.
- **How something looks.** The scripts capture the screenshots; you look at them.
