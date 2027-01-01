#pragma once

#include "ScriptApi.h"
#include "ScriptField.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>


// Strings between C# (UTF-16) and the engine (UTF-8)
std::string ScriptUtf16ToUtf8(const char16_t* text, int length);
std::u16string ScriptUtf8ToUtf16(const std::string& text);

enum class ScriptUnloadResult
{
	Unloaded,   // the game's context is collected: its file can be loaded again, rebuilt or not
	StillAlive, // something still holds the game (a leak): a reload would run the old code next to the new
	Refused,    // script instances still exist
};

/**
 * C# on .NET in the engine (docs/engine/Game_Engine_Runtime_Guide.html, 4.2-4.3). Initialize starts the runtime from the
 * private .NET folder next to the executable (dotnet/: as in a shipped game, never an installed .NET), loads
 * Morava.ScriptCore.dll from the same folder and exchanges the two function tables of ScriptApi.h with it. Given a game library
 * instead, it takes C# from there: the scripts compiled ahead into native code, as a phone needs them (ScriptHostBackend.h).
 *
 * A game's scripts are classes deriving from Morava.Entity in the game's assembly, loaded from bytes into a collectible
 * context (the file stays free for the next build) and unloaded again for a reload. .NET can't be stopped and started
 * again in a process: Shutdown unloads the game, the runtime ends with the process.
 *
 * Without the runtime (a build with MORAVA_SCRIPTING=OFF, or a missing dotnet/ folder: logged once) IsAvailable is false
 * and every call does nothing.
 */
class ScriptHost
{
public:
	// Once per process, at startup (Application::OnInit); false when scripting isn't available
	// gameLibrary: a native library with the game's scripts in it; empty: .NET from its private folder
	static bool Initialize(const std::filesystem::path& askedLibrary = {});
	static void Shutdown();

	static bool IsAvailable();
	static bool HasGameLibrary(); // the game's scripts are in the library Initialize was given: they need no .dll
	static const std::string& GetRuntimeVersion();             // "10.0.12"
	static const std::filesystem::path& GetRuntimeDirectory(); // the base library's folder in dotnet/ (empty with a game library)

	// With a game library only the file's name counts: the scripts of that name are in the library already. Unloading them there
	// keeps their static fields as they are
	static bool LoadGameAssembly(const std::filesystem::path& path);
	static ScriptUnloadResult UnloadGameAssembly();
	static bool IsGameAssemblyLoaded();
	static const std::filesystem::path& GetGameAssemblyPath(); // the one loaded (empty: none)
	// The loaded file's time when it was read: a newer one is a new build (hot reload, 4.6)
	static std::filesystem::file_time_type GetGameAssemblyWriteTime();
	// How many unloaded game assemblies something still held (ScriptUnloadResult::StillAlive) since startup
	static uint32_t GetLeakedAssemblyCount();

	// The loaded game's script classes with their public fields (4.5), sorted by name; empty without a game
	static const std::vector<ScriptClass>& GetClasses();
	static const ScriptClass* FindClass(const std::string& name);

	// An instance of a game's script class for an entity, nullptr when there is none (logged). OnCreate is called by
	// InvokeCreate, so the script's fields can be set in between. The Invoke functions return false when the script threw.
	static void* CreateInstance(const std::string& className, uint64_t entity);
	static void DestroyInstance(void* instance);
	static bool InvokeCreate(void* instance);
	static bool InvokeUpdate(void* instance, float dt);
	static bool InvokeFixedUpdate(void* instance, float dt);
	// other: the entity it touched or that entered or left (a trigger); point and normal for CollisionEnter
	static bool InvokeCollision(void* instance, ScriptCollisionKind kind, uint64_t other, const glm::vec3& point, const glm::vec3& normal);
	// An event of the entity's animator: its name, and the state whose clip fired it
	static bool InvokeAnimationEvent(void* instance, const std::string& name, const std::string& state);
	// A UI button's click: the instance's method of that name (ScriptManagedApi::InvokeMethod: 0 called, 1 threw, 2 no such
	// method; 1 also without C#), and the button's Clicked listeners (false: one threw)
	static int InvokeMethod(void* instance, const std::string& name);
	static bool InvokeButtonClicked(uint64_t button);
	// A UI slider's change (Milestone 2): the instance's method of that name with one float parameter (as InvokeMethod),
	// and the slider's ValueChanged listeners (false: one threw)
	static int InvokeMethodFloat(void* instance, const std::string& name, float value);
	static bool InvokeSliderChanged(uint64_t slider, float value);
	// A UI drop-down's choice (11.4): the method with one int parameter, and the drop-down's ValueChanged listeners
	static int InvokeMethodInt(void* instance, const std::string& name, int32_t value);
	static bool InvokeDropdownChanged(uint64_t dropdown, int32_t value);

	// Who listens to a UI element's event in C# (the editor's Inspector: "Handled in code"): element 0 for all elements.
	// Empty without C# or while no game runs (the listeners go with the game's scripts)
	struct UIListener
	{
		uint64_t Element = 0;
		int Event = 0;          // 0 a button's Clicked, 1 a slider's ValueChanged, 2 a drop-down's ValueChanged
		uint64_t Entity = 0;    // the script instance's entity (0: a static method)
		std::string ClassName;  // "Racing.MainMenu"
		std::string Method;     // "Race"; for a lambda, the method it is written in
		bool Lambda = false;
	};
	static std::vector<UIListener> DescribeUIListeners(uint64_t element = 0);
	// The methods a UI element can call on a script class: parameters 0 none (a button), 1 a float (a slider), 2 an int
	// (a drop-down). Empty without C# or such a class
	static std::vector<std::string> DescribeMethods(const std::string& className, int parameters);

	// The managed heap in bytes and the garbage collections since startup (false without C#)
	static bool GetMemory(int64_t& bytes, int32_t& collections);

	// A public field of an instance (field: of its class, GetClasses). The value must be of the field's type (an Enum by
	// its name); false when it isn't, or C# refused it (logged)
	static bool SetField(void* instance, const ScriptFieldInfo& field, const ScriptFieldValue& value);
	static bool GetField(void* instance, const ScriptFieldInfo& field, ScriptFieldValue& value);

	// The functions C# calls, which it reads through a pointer: ScriptBindings sets the game's into it
	static ScriptNativeApi& GetNativeApi();
};
