# Browser spike (W0)

Can MoravaEngine run in a web browser? The gate for all WebGPU work, tested outside the engine's build. The answer, the
numbers and what they mean for W1 to W4 are in [the RHI plan](../../docs/rendering/RHI_Plan.html#w0-built): **go**.

One WebAssembly module holds .NET 11, the engine's parts (a C++ library linked into it) and the game's scripts:

- **C# scripting**: the engine's `ScriptCore` and the Sample project's scripts, called through the engine's own function
  tables (`src/Scripting/ScriptApi.h`); what a call costs, against the desktop
- **The engine's sources**: its pack reader and cooked models on a real game's pack; a count of the core's sources that
  compile for the web
- **WebGPU** through `emdawnwebgpu`: 2,000 draws with their constants two ways, a compute pass read back
- **Jolt** (200 boxes, one thread) and **miniaudio** (a sound of the pack through Web Audio)
- **The engine's shaders** through SPIR-V to WGSL, and Chrome's own compiler

Each step prints PASS or FAIL.

## Build and run

Windows, Git Bash, Python 3, Chrome, and for `desktop` a MinGW `g++`. All output goes to `D:/Workspace/Temp/WebSpike`
(or `$SPIKE_WORK`).

```
Spikes/WebBrowser/build.sh setup              # once: a private .NET 11 SDK with its WebAssembly tools, about 2 GB
Spikes/WebBrowser/build.sh scripts aot        # or mono (interpreter), coreclr
Spikes/WebBrowser/build.sh desktop
Spikes/WebBrowser/build.sh engine <Game.mpak> # the pack of a built game (File > Build Game)
Spikes/WebBrowser/build.sh core               # needs the engine's Visual Studio project (build/MoravaCore.vcxproj)
Spikes/WebBrowser/build.sh shaders <tint.exe> # tint from a Dawn release; glslc from the Vulkan SDK
```

`<Game.mpak>` and `<tint.exe>` stand for paths, for example
`build.sh engine Projects/Sample/Build/win-x64/Game.mpak` (a game built with this version of the engine).

Two exceptions in the script test's log are expected: `EXPECTED` (a script that throws, to test that it is caught) and
`KNOWN LIMIT` (a game loaded from a separate file, which a browser build can't do: no hot reload there).

The page opens in a Chrome without a window and with a profile of its own. To see it, after a build:
`python run_page.py <the page's folder> 8123 60 --keep-open` (`build.sh engine` prints the folder: `shot.png`'s). `serve.py`
sends the headers threads need and keeps what the page logs.

| File | |
|---|---|
| `Native/` | the engine's side: `ScriptTest.cpp`, `EngineTest.cpp` |
| `Managed/` | the program (`WebHost`), and projects that build ScriptCore's and the Sample game's sources |
| `gen_signatures.py` | the calls C# makes into C++, by signature: a browser needs them when it is built |
| `check_engine.py`, `convert_shaders.py` | the counts of sources and shaders |
