#include "ScriptHostBackend.h"

#include "Core/Log.h"


namespace fs = std::filesystem;

// The game's scripts, ScriptCore and the parts of .NET they use in one native library, made by ScriptCore/Aot/MoravaGameAot.csproj.
// Nothing is compiled while the game runs, and no .NET is needed beside it
class ScriptHostAot final : public ScriptHostBackend
{
public:
	explicit ScriptHostAot(const fs::path& library) : m_Library(library) {}

	bool Start(const ScriptNativeApi& native, ScriptManagedApi& managed) override;
	bool HasGame() const override { return true; }

private:
	fs::path m_Library;
};

bool ScriptHostAot::Start(const ScriptNativeApi& native, ScriptManagedApi& managed)
{
	std::string error;
	void* library = LoadScriptLibrary(m_Library, error);
	if (!library && error.find("\"" + m_Library.u8string() + "\" not found") != std::string::npos) // (Android's linker)
	{
		Log::GetLogger()->warn("C# scripting is not available: the app has no '{0}' (Tools/Android/Build-App.ps1 -Scripts)", m_Library.u8string());
		return false;
	}
	if (!library)
	{
		Log::GetLogger()->error("C# scripting is not available: the script library '{0}' could not be loaded ({1})", m_Library.u8string(), error);
		return false;
	}
	const auto initialize = ScriptExport<ScriptInitializeFunction>(library, "morava_script_init");
	if (!initialize)
	{
		Log::GetLogger()->error("C# scripting is not available: '{0}' is not a script library (it has no morava_script_init)", m_Library.u8string());
		return false;
	}
	const int result = initialize(&native, int32_t(sizeof(native)), &managed, int32_t(sizeof(managed)));
	if (result != 0)
	{
		Log::GetLogger()->error("C# scripting is not available: the script library '{0}' {1}", m_Library.u8string(),
			result == 2 ? "was built for another version of the engine: build it again" : "could not be started");
		return false;
	}
	return true;
}

std::unique_ptr<ScriptHostBackend> CreateScriptHostAot(const fs::path& library)
{
	return std::make_unique<ScriptHostAot>(library);
}
