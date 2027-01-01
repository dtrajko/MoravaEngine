#pragma once

#include "ScriptApi.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>


/**
 * How C# gets into the process, behind ScriptHost: which calls C# afterwards through ScriptManagedApi and needn't know. Two ways:
 *   ScriptHostHostfxr: .NET with its JIT, started from the private folder; the game's scripts are a .dll, loaded and unloaded
 *   ScriptHostAot:     one native library compiled ahead (NativeAOT) with the base library, ScriptCore and the game's scripts
 *                      in it: the only way on a phone, where nothing may be compiled or loaded as a .dll. On the desktop too, to test it
 */
class ScriptHostBackend
{
public:
	virtual ~ScriptHostBackend() = default;
	// Starts C# and exchanges the two tables of functions. False: C# isn't available (logged)
	virtual bool Start(const ScriptNativeApi& native, ScriptManagedApi& managed) = 0;
	// The game's scripts are in it: there is no .dll to load, and none to reload
	virtual bool HasGame() const = 0;
};

std::unique_ptr<ScriptHostBackend> CreateScriptHostHostfxr(); // nullptr: built without it (MORAVA_SCRIPTING=OFF)
std::unique_ptr<ScriptHostBackend> CreateScriptHostAot(const std::filesystem::path& library);

// Interop.Initialize in ScriptCore: takes the engine's functions and gives C#'s. The tables only grow, so their sizes tell whether
// both sides were built from the same code. 0 when done, 1 when it threw, 2 when a size differs
using ScriptInitializeFunction = int (*)(const ScriptNativeApi* native, int32_t nativeSize, ScriptManagedApi* managed, int32_t managedSize);

// A native library and what it exports (ScriptHost.cpp); it stays loaded until the process ends
void* LoadScriptLibrary(const std::filesystem::path& path, std::string& error);
void* FindScriptExport(void* library, const char* name);
template<typename T>
T ScriptExport(void* library, const char* name)
{
	return reinterpret_cast<T>(FindScriptExport(library, name));
}

// A short text from C# (a version, a folder)
std::string ReadManagedString(int (*read)(char16_t*, int));
