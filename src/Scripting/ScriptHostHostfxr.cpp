#include "ScriptHostBackend.h"

#if defined(MORAVA_SCRIPTING)

#include "Core/Log.h"
#include "Core/Process.h"

#include <cstdio>
#include <iterator>
#include <system_error>

// From the .NET SDK's host pack (Microsoft.NETCore.App.Host.<rid>); char_t is wchar_t on Windows, char elsewhere
#include <nethost.h>
#include <hostfxr.h>
#include <coreclr_delegates.h>

#if defined(_WIN32)
	#define SCRIPT_HOST_STR(s) L##s
#else
	#define SCRIPT_HOST_STR(s) s
#endif


namespace fs = std::filesystem;

// .NET from the private folder next to the executable (dotnet/), started through hostfxr. The game's scripts are a .dll, which
// can be unloaded and loaded again: what the editor needs, and what a finished game for the desktop has
class ScriptHostHostfxr final : public ScriptHostBackend
{
public:
	bool Start(const ScriptNativeApi& native, ScriptManagedApi& managed) override;
	bool HasGame() const override { return false; }
};

static bool IsInside(const fs::path& path, const fs::path& folder)
{
	std::error_code error;
	const fs::path relative = fs::weakly_canonical(path, error).lexically_relative(fs::weakly_canonical(folder, error));
	return !relative.empty() && *relative.begin() != "..";
}

// hostfxr's own messages (a runtime it can't find, a broken runtimeconfig.json), in the engine's log
static void HOSTFXR_CALLTYPE HostfxrError(const char_t* message)
{
	Log::GetLogger()->error("C# scripting: hostfxr: {0}", fs::path(message).u8string());
}

static std::string ResultCode(int result)
{
	char text[16];
	snprintf(text, sizeof(text), "0x%08X", static_cast<unsigned int>(result));
	return text;
}

bool ScriptHostHostfxr::Start(const ScriptNativeApi& native, ScriptManagedApi& managed)
{
	const fs::path executable = Process::GetExecutablePath();
	const fs::path folder = Process::GetResourceFolder(); // the executable's (a macOS app's Resources)
	const fs::path dotnetRoot = folder / "dotnet";
	const fs::path coreDll = folder / "Morava.ScriptCore.dll";
	const fs::path config = folder / "Morava.ScriptCore.runtimeconfig.json";

	std::error_code error;
	for (const fs::path& needed : { dotnetRoot, coreDll, config })
	{
		if (!fs::exists(needed, error))
		{
			Log::GetLogger()->error("C# scripting is not available: '{0}' not found next to the executable, or in a macOS app's Resources (the build puts it there)",
				needed.u8string());
			return false;
		}
	}

	// hostfxr from the private folder only
	get_hostfxr_parameters hostfxrParameters { sizeof(hostfxrParameters), nullptr, dotnetRoot.c_str() };
	char_t hostfxrBuffer[1024];
	size_t hostfxrSize = std::size(hostfxrBuffer);
	int result = get_hostfxr_path(hostfxrBuffer, &hostfxrSize, &hostfxrParameters);
	if (result != 0)
	{
		Log::GetLogger()->error("C# scripting is not available: no hostfxr in '{0}' ({1})", dotnetRoot.u8string(), ResultCode(result));
		return false;
	}
	const fs::path hostfxrPath = hostfxrBuffer;

	std::string loadError;
	void* hostfxr = LoadScriptLibrary(hostfxrPath, loadError);
	auto initialize = hostfxr ? ScriptExport<hostfxr_initialize_for_runtime_config_fn>(hostfxr, "hostfxr_initialize_for_runtime_config") : nullptr;
	auto getDelegate = hostfxr ? ScriptExport<hostfxr_get_runtime_delegate_fn>(hostfxr, "hostfxr_get_runtime_delegate") : nullptr;
	auto closeContext = hostfxr ? ScriptExport<hostfxr_close_fn>(hostfxr, "hostfxr_close") : nullptr;
	auto setErrorWriter = hostfxr ? ScriptExport<hostfxr_set_error_writer_fn>(hostfxr, "hostfxr_set_error_writer") : nullptr;
	if (!initialize || !getDelegate || !closeContext || !setErrorWriter)
	{
		Log::GetLogger()->error("C# scripting is not available: '{0}' could not be loaded{1}", hostfxrPath.u8string(),
			loadError.empty() ? "" : " (" + loadError + ")");
		return false;
	}
	setErrorWriter(HostfxrError);

	// The runtime, from ScriptCore's runtimeconfig.json, with the private folder as dotnet_root
	hostfxr_initialize_parameters initializeParameters { sizeof(initializeParameters), executable.c_str(), dotnetRoot.c_str() };
	hostfxr_handle context = nullptr;
	result = initialize(config.c_str(), &initializeParameters, &context);
	if (result != 0 || !context)
	{
		Log::GetLogger()->error("C# scripting is not available: .NET could not be started from '{0}' ({1})", dotnetRoot.u8string(), ResultCode(result));
		if (context)
		{
			closeContext(context);
		}
		return false;
	}

	load_assembly_fn loadAssembly = nullptr;
	get_function_pointer_fn getFunctionPointer = nullptr;
	getDelegate(context, hdt_load_assembly, reinterpret_cast<void**>(&loadAssembly));
	getDelegate(context, hdt_get_function_pointer, reinterpret_cast<void**>(&getFunctionPointer));
	closeContext(context);
	setErrorWriter(nullptr);

	// ScriptCore into the default context (where debuggers and tools expect it); the two tables exchanged
	ScriptInitializeFunction initializeCore = nullptr;
	result = loadAssembly && getFunctionPointer ? loadAssembly(coreDll.c_str(), nullptr, nullptr) : -1;
	if (result == 0)
	{
		result = getFunctionPointer(SCRIPT_HOST_STR("Morava.Interop, Morava.ScriptCore"), SCRIPT_HOST_STR("Initialize"),
			UNMANAGEDCALLERSONLY_METHOD, nullptr, nullptr, reinterpret_cast<void**>(&initializeCore));
	}
	if (result == 0 && initializeCore)
	{
		result = initializeCore(&native, int32_t(sizeof(native)), &managed, int32_t(sizeof(managed)));
	}
	if (result != 0 || !initializeCore)
	{
		Log::GetLogger()->error("C# scripting is not available: '{0}' could not be loaded ({1})", coreDll.u8string(), ResultCode(result));
		return false;
	}

	const fs::path runtimeDirectory = fs::u8path(ReadManagedString(managed.GetRuntimeDirectory));
	if (!IsInside(runtimeDirectory, dotnetRoot))
	{
		Log::GetLogger()->warn("C# scripting: .NET runs from '{0}', not from the private folder '{1}'", runtimeDirectory.u8string(), dotnetRoot.u8string());
	}
	return true;
}

std::unique_ptr<ScriptHostBackend> CreateScriptHostHostfxr()
{
	return std::make_unique<ScriptHostHostfxr>();
}

#else

std::unique_ptr<ScriptHostBackend> CreateScriptHostHostfxr()
{
	return nullptr;
}

#endif
