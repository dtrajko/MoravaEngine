#include "ScriptHost.h"

#include "ScriptApi.h"
#include "ScriptHostBackend.h"

#include "Core/Log.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <system_error>

#if defined(_WIN32)
	#include <windows.h>
#else
	#include <dlfcn.h>
#endif


namespace fs = std::filesystem;

static std::unique_ptr<ScriptHostBackend> s_Backend; // what started C#, until the process ends
static bool s_Available = false;
static bool s_Initialized = false;
static bool s_GameAssemblyLoaded = false;
static fs::path s_GameAssemblyPath;
static fs::file_time_type s_GameAssemblyWriteTime;
static uint32_t s_LeakedAssemblyCount = 0;
static std::vector<ScriptClass> s_Classes;
static std::string s_RuntimeVersion;
static fs::path s_RuntimeDirectory;
static ScriptManagedApi s_Managed {};

// On a phone the app brings its game's scripts in this library, beside the engine's own: the system finds it by its name
#if defined(__ANDROID__)
static constexpr const char* AppScriptLibrary = "libMoravaGame.so";
#else
static constexpr const char* AppScriptLibrary = "";
#endif

std::string ScriptUtf16ToUtf8(const char16_t* text, int length)
{
	std::string out;
	out.reserve(length);
	for (int i = 0; i < length; i++)
	{
		uint32_t c = text[i];
		if (c >= 0xD800 && c < 0xDC00 && i + 1 < length)
		{
			c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00u);
		}
		if (c < 0x80)
		{
			out += char(c);
		}
		else if (c < 0x800)
		{
			out += char(0xC0 | (c >> 6));
			out += char(0x80 | (c & 0x3F));
		}
		else if (c < 0x10000)
		{
			out += char(0xE0 | (c >> 12));
			out += char(0x80 | ((c >> 6) & 0x3F));
			out += char(0x80 | (c & 0x3F));
		}
		else
		{
			out += char(0xF0 | (c >> 18));
			out += char(0x80 | ((c >> 12) & 0x3F));
			out += char(0x80 | ((c >> 6) & 0x3F));
			out += char(0x80 | (c & 0x3F));
		}
	}
	return out;
}

std::u16string ScriptUtf8ToUtf16(const std::string& text)
{
	std::u16string out;
	out.reserve(text.size());
	for (size_t i = 0; i < text.size();)
	{
		const unsigned char lead = static_cast<unsigned char>(text[i]);
		const int extra = lead < 0x80 ? 0 : lead < 0xE0 ? 1 : lead < 0xF0 ? 2 : 3;
		uint32_t c = extra == 0 ? lead : extra == 1 ? (lead & 0x1F) : extra == 2 ? (lead & 0x0F) : (lead & 0x07);
		for (int k = 1; k <= extra && i + k < text.size(); k++)
		{
			c = (c << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
		}
		i += extra + 1;
		if (c >= 0x10000)
		{
			c -= 0x10000;
			out += char16_t(0xD800 + (c >> 10));
			out += char16_t(0xDC00 + (c & 0x3FF));
		}
		else
		{
			out += char16_t(c);
		}
	}
	return out;
}

// What C# calls (ScriptNativeApi)
static void NativeLog(int level, const char16_t* text, int length)
{
	const std::string message = ScriptUtf16ToUtf8(text, length);
	switch (level)
	{
	case 0:  Log::GetLogger()->info("C#: {0}", message); break;
	case 1:  Log::GetLogger()->warn("C#: {0}", message); break;
	default: Log::GetLogger()->error("C#: {0}", message); break;
	}
}

// C# keeps a pointer to it: ScriptBindings fills in the scene's functions later (only Log works without a game)
static ScriptNativeApi MakeNativeApi()
{
	ScriptNativeApi api {};
	api.Log = NativeLog;
	return api;
}

static ScriptNativeApi s_Native = MakeNativeApi();

// DescribeScripts' reports: a class, then its fields
static void ReportScriptField(void*, const ScriptFieldReport* report)
{
	const std::string className = ScriptUtf16ToUtf8(report->Class, report->ClassLength);
	if (!report->Name)
	{
		s_Classes.push_back({ className, {} });
		return;
	}
	if (s_Classes.empty() || s_Classes.back().Name != className)
	{
		return; // a field before its class: not from ScriptCore
	}
	ScriptFieldInfo field;
	field.Name = ScriptUtf16ToUtf8(report->Name, report->NameLength);
	field.Type = ScriptFieldType(report->Default.Type);
	field.TypeName = ScriptUtf16ToUtf8(report->TypeName, report->TypeNameLength);
	const std::string enumNames = ScriptUtf16ToUtf8(report->EnumNames, report->EnumNamesLength);
	for (size_t start = 0; field.Type == ScriptFieldType::Enum && report->EnumCount > 0 && start <= enumNames.size();)
	{
		const size_t end = std::min(enumNames.find('\n', start), enumNames.size());
		field.EnumNames.push_back(enumNames.substr(start, end - start));
		start = end + 1;
	}
	field.EnumValues.assign(report->EnumValues, report->EnumValues + (report->EnumValues ? report->EnumCount : 0));

	const ScriptValue& value = report->Default;
	field.Default.Type = field.Type;
	field.Default.Integer = value.Integer;
	field.Default.Number = value.Number;
	field.Default.Vector = value.Vector;
	field.Default.Entity = value.Entity;
	if (field.Type == ScriptFieldType::String || field.Type == ScriptFieldType::Prefab)
	{
		field.Default.Text = ScriptUtf16ToUtf8(value.Text, value.TextLength);
	}
	else if (field.Type == ScriptFieldType::Enum && !field.FindEnumName(value.Integer, field.Default.Text))
	{
		field.Default.Text = field.EnumNames.empty() ? std::string() : field.EnumNames.front();
	}
	s_Classes.back().Fields.push_back(std::move(field));
}

std::string ReadManagedString(int (*read)(char16_t*, int))
{
	char16_t buffer[1024];
	const int length = read(buffer, int(std::size(buffer)));
	return length > 0 ? ScriptUtf16ToUtf8(buffer, length) : std::string();
}

void* LoadScriptLibrary(const fs::path& path, std::string& error)
{
#if defined(_WIN32)
	void* library = LoadLibraryW(path.c_str());
	if (!library)
	{
		error = "error " + std::to_string(GetLastError());
	}
#else
	void* library = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
	if (!library)
	{
		const char* message = dlerror();
		error = message ? message : "unknown error";
	}
#endif
	return library;
}

void* FindScriptExport(void* library, const char* name)
{
#if defined(_WIN32)
	return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), name));
#else
	return dlsym(library, name);
#endif
}

bool ScriptHost::Initialize(const fs::path& askedLibrary)
{
	if (s_Initialized)
	{
		return s_Available;
	}
	s_Initialized = true;

	const fs::path gameLibrary = askedLibrary.empty() ? fs::path(AppScriptLibrary) : askedLibrary;
	s_Backend = gameLibrary.empty() ? CreateScriptHostHostfxr() : CreateScriptHostAot(gameLibrary);
	if (!s_Backend)
	{
		Log::GetLogger()->info("C# scripting is not available: built with MORAVA_SCRIPTING=OFF");
		return false;
	}
	const auto start = std::chrono::steady_clock::now();
	if (!s_Backend->Start(s_Native, s_Managed)) // (it logged why)
	{
		s_Managed = {};
		return false;
	}
	s_Available = true;
	s_RuntimeVersion = ReadManagedString(s_Managed.GetRuntimeVersion);
	s_RuntimeDirectory = fs::u8path(ReadManagedString(s_Managed.GetRuntimeDirectory));
	const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	Log::GetLogger()->info("C# scripting: .NET {0} {1} '{2}', Morava.ScriptCore loaded ({3} ms)", s_RuntimeVersion,
		s_Backend->HasGame() ? "compiled into the script library" : "from",
		s_Backend->HasGame() ? gameLibrary.u8string() : s_RuntimeDirectory.u8string(), milliseconds);
	return true;
}

void ScriptHost::Shutdown()
{
	if (s_Available && s_GameAssemblyLoaded)
	{
		UnloadGameAssembly();
	}
	s_Available = false; // the runtime itself stays until the process ends
}

bool ScriptHost::IsAvailable()
{
	return s_Available;
}

bool ScriptHost::HasGameLibrary()
{
	return s_Available && s_Backend->HasGame();
}

const std::string& ScriptHost::GetRuntimeVersion()
{
	return s_RuntimeVersion;
}

const fs::path& ScriptHost::GetRuntimeDirectory()
{
	return s_RuntimeDirectory;
}

bool ScriptHost::LoadGameAssembly(const fs::path& path)
{
	if (!s_Available)
	{
		return false;
	}
	// The file's time before it is read: a build that overwrites it while it is read is newer still, and loads next
	std::error_code timeError;
	const fs::file_time_type writeTime = fs::last_write_time(path, timeError);
	const std::u16string text = path.u16string();
	if (s_Managed.LoadGameAssembly(text.c_str(), int(text.size())) != 0)
	{
		if (HasGameLibrary())
		{
			Log::GetLogger()->error("C# scripting: the script library was built without the game '{0}'", path.stem().u8string());
		}
		else
		{
			Log::GetLogger()->error("C# scripting: the game assembly '{0}' could not be loaded", path.u8string());
		}
		return false;
	}
	s_GameAssemblyLoaded = true;
	s_GameAssemblyPath = path;
	s_GameAssemblyWriteTime = writeTime;

	// Its script classes and their fields, for the Inspector and the script runtime
	s_Classes.clear();
	const int classCount = s_Managed.DescribeScripts(nullptr, ReportScriptField);
	std::sort(s_Classes.begin(), s_Classes.end(), [](const ScriptClass& a, const ScriptClass& b) { return a.Name < b.Name; });
	std::string names;
	for (const ScriptClass& scriptClass : s_Classes)
	{
		names += (names.empty() ? "" : ", ") + scriptClass.Name;
	}
	Log::GetLogger()->info("C# scripting: {0} '{1}' {2}, {3} script class(es){4}{5}", HasGameLibrary() ? "game" : "game assembly",
		HasGameLibrary() ? path.stem().u8string() : path.u8string(), HasGameLibrary() ? "in the script library" : "loaded",
		std::max(classCount, 0), names.empty() ? "" : ": ", names);
	return true;
}

ScriptUnloadResult ScriptHost::UnloadGameAssembly()
{
	if (!s_Available || !s_GameAssemblyLoaded)
	{
		return ScriptUnloadResult::Unloaded;
	}
	switch (s_Managed.UnloadGameAssembly())
	{
	case 0:
		s_GameAssemblyLoaded = false;
		s_GameAssemblyPath.clear();
		s_Classes.clear();
		Log::GetLogger()->info("C# scripting: game assembly unloaded");
		return ScriptUnloadResult::Unloaded;
	case -1:
		return ScriptUnloadResult::Refused; // C# has logged why
	default:
		// The context is gone from ScriptCore's side either way: a new one can be loaded, the old code stays in memory
		s_GameAssemblyLoaded = false;
		s_GameAssemblyPath.clear();
		s_Classes.clear();
		s_LeakedAssemblyCount++;
		Log::GetLogger()->error("C# scripting: the game assembly was unloaded, but something still holds it (a static, a delegate or a "
			"GCHandle into the game): its memory stays in use");
		return ScriptUnloadResult::StillAlive;
	}
}

bool ScriptHost::IsGameAssemblyLoaded()
{
	return s_GameAssemblyLoaded;
}

const fs::path& ScriptHost::GetGameAssemblyPath()
{
	return s_GameAssemblyPath;
}

fs::file_time_type ScriptHost::GetGameAssemblyWriteTime()
{
	return s_GameAssemblyWriteTime;
}

uint32_t ScriptHost::GetLeakedAssemblyCount()
{
	return s_LeakedAssemblyCount;
}

const std::vector<ScriptClass>& ScriptHost::GetClasses()
{
	return s_Classes;
}

const ScriptClass* ScriptHost::FindClass(const std::string& name)
{
	for (const ScriptClass& scriptClass : s_Classes)
	{
		if (scriptClass.Name == name)
		{
			return &scriptClass;
		}
	}
	return nullptr;
}

void* ScriptHost::CreateInstance(const std::string& className, uint64_t entity)
{
	if (!s_Available)
	{
		return nullptr;
	}
	const std::u16string name = ScriptUtf8ToUtf16(className);
	return s_Managed.CreateInstance(name.c_str(), int(name.size()), entity);
}

void ScriptHost::DestroyInstance(void* instance)
{
	if (s_Available && instance)
	{
		s_Managed.DestroyInstance(instance);
	}
}

bool ScriptHost::InvokeCreate(void* instance)
{
	return s_Available && instance && s_Managed.InvokeCreate(instance) == 0;
}

bool ScriptHost::InvokeUpdate(void* instance, float dt)
{
	return s_Available && instance && s_Managed.InvokeUpdate(instance, dt) == 0;
}

bool ScriptHost::InvokeFixedUpdate(void* instance, float dt)
{
	return s_Available && instance && s_Managed.InvokeFixedUpdate(instance, dt) == 0;
}

bool ScriptHost::InvokeCollision(void* instance, ScriptCollisionKind kind, uint64_t other, const glm::vec3& point, const glm::vec3& normal)
{
	return s_Available && instance && s_Managed.InvokeCollision(instance, int(kind), other, &point, &normal) == 0;
}

bool ScriptHost::InvokeAnimationEvent(void* instance, const std::string& name, const std::string& state)
{
	if (!s_Available || !instance)
	{
		return false;
	}
	const std::u16string name16 = ScriptUtf8ToUtf16(name);
	const std::u16string state16 = ScriptUtf8ToUtf16(state);
	return s_Managed.InvokeAnimationEvent(instance, name16.c_str(), int(name16.size()), state16.c_str(), int(state16.size())) == 0;
}

int ScriptHost::InvokeMethod(void* instance, const std::string& name)
{
	if (!s_Available || !instance)
	{
		return 1;
	}
	const std::u16string name16 = ScriptUtf8ToUtf16(name);
	return s_Managed.InvokeMethod(instance, name16.c_str(), int(name16.size()));
}

bool ScriptHost::InvokeButtonClicked(uint64_t button)
{
	return !s_Available || s_Managed.InvokeButtonClicked(button) == 0;
}

int ScriptHost::InvokeMethodFloat(void* instance, const std::string& name, float value)
{
	if (!s_Available || !instance)
	{
		return 1;
	}
	const std::u16string name16 = ScriptUtf8ToUtf16(name);
	return s_Managed.InvokeMethodFloat(instance, name16.c_str(), int(name16.size()), value);
}

bool ScriptHost::InvokeSliderChanged(uint64_t slider, float value)
{
	return !s_Available || s_Managed.InvokeSliderChanged(slider, value) == 0;
}

int ScriptHost::InvokeMethodInt(void* instance, const std::string& name, int32_t value)
{
	if (!s_Available || !instance)
	{
		return 1;
	}
	const std::u16string name16 = ScriptUtf8ToUtf16(name);
	return s_Managed.InvokeMethodInt(instance, name16.c_str(), int(name16.size()), value);
}

bool ScriptHost::InvokeDropdownChanged(uint64_t dropdown, int32_t value)
{
	return !s_Available || s_Managed.InvokeDropdownChanged(dropdown, value) == 0;
}

// A managed text into a buffer that grows until it fits
template <typename Read>
static std::string ReadManagedText(Read read)
{
	std::u16string buffer(4096, u'\0');
	for (int attempt = 0; attempt < 6; attempt++)
	{
		const int length = read(buffer.data(), int(buffer.size()));
		if (length >= 0)
		{
			return length > 0 ? ScriptUtf16ToUtf8(buffer.data(), length) : std::string();
		}
		buffer.resize(buffer.size() * 4);
	}
	return std::string();
}

static std::vector<std::string> SplitText(const std::string& text, char separator)
{
	std::vector<std::string> parts;
	size_t start = 0;
	while (start < text.size())
	{
		size_t end = text.find(separator, start);
		if (end == std::string::npos)
		{
			end = text.size();
		}
		parts.push_back(text.substr(start, end - start));
		start = end + 1;
	}
	return parts;
}

std::vector<ScriptHost::UIListener> ScriptHost::DescribeUIListeners(uint64_t element)
{
	std::vector<UIListener> listeners;
	if (!s_Available || !s_Managed.DescribeUIListeners)
	{
		return listeners;
	}
	const std::string text = ReadManagedText([element](char16_t* buffer, int capacity) { return s_Managed.DescribeUIListeners(element, buffer, capacity); });
	for (const std::string& line : SplitText(text, '\n'))
	{
		const std::vector<std::string> fields = SplitText(line, '\t');
		if (fields.size() < 6)
		{
			continue;
		}
		UIListener listener;
		listener.Element = std::strtoull(fields[0].c_str(), nullptr, 10);
		listener.Event = std::atoi(fields[1].c_str());
		listener.Entity = std::strtoull(fields[2].c_str(), nullptr, 10);
		listener.ClassName = fields[3];
		listener.Method = fields[4];
		listener.Lambda = fields[5] == "1";
		listeners.push_back(listener);
	}
	return listeners;
}

std::vector<std::string> ScriptHost::DescribeMethods(const std::string& className, int parameters)
{
	if (!s_Available || !s_Managed.DescribeMethods || className.empty())
	{
		return {};
	}
	const std::u16string name = ScriptUtf8ToUtf16(className);
	return SplitText(ReadManagedText([&](char16_t* buffer, int capacity) { return s_Managed.DescribeMethods(name.c_str(), int(name.size()), parameters, buffer, capacity); }), '\n');
}

bool ScriptHost::GetMemory(int64_t& bytes, int32_t& collections)
{
	bytes = 0;
	collections = 0;
	if (!s_Available)
	{
		return false;
	}
	s_Managed.GetMemory(&bytes, &collections);
	return true;
}

bool ScriptHost::SetField(void* instance, const ScriptFieldInfo& field, const ScriptFieldValue& value)
{
	if (!s_Available || !instance || value.Type != field.Type)
	{
		return false;
	}
	ScriptValue native;
	native.Type = int32_t(value.Type);
	native.Integer = value.Integer;
	native.Number = value.Number;
	native.Vector = value.Vector;
	native.Entity = value.Entity;
	std::u16string text;
	if (value.Type == ScriptFieldType::String || value.Type == ScriptFieldType::Prefab)
	{
		text = ScriptUtf8ToUtf16(value.Text);
		native.Text = text.data();
		native.TextLength = int32_t(text.size());
	}
	else if (value.Type == ScriptFieldType::Enum && !field.FindEnumValue(value.Text, native.Integer))
	{
		Log::GetLogger()->warn("C# scripting: {0} has no value '{1}' (the field {2} keeps its own)", field.TypeName, value.Text, field.Name);
		return false;
	}
	const std::u16string name = ScriptUtf8ToUtf16(field.Name);
	return s_Managed.SetField(instance, name.c_str(), int(name.size()), &native) == 0;
}

bool ScriptHost::GetField(void* instance, const ScriptFieldInfo& field, ScriptFieldValue& value)
{
	if (!s_Available || !instance)
	{
		return false;
	}
	const std::u16string name = ScriptUtf8ToUtf16(field.Name);
	std::u16string text(256, u'\0');
	ScriptValue native;
	native.Text = text.data();
	native.TextCapacity = int32_t(text.size());
	if (s_Managed.GetField(instance, name.c_str(), int(name.size()), &native) != 0)
	{
		return false;
	}
	const bool hasText = native.Type == int32_t(ScriptFieldType::String) || native.Type == int32_t(ScriptFieldType::Prefab);
	if (hasText && native.TextLength > native.TextCapacity)
	{
		// A longer string: again, with room for it
		text.assign(size_t(native.TextLength), u'\0');
		native.Text = text.data();
		native.TextCapacity = int32_t(text.size());
		if (s_Managed.GetField(instance, name.c_str(), int(name.size()), &native) != 0)
		{
			return false;
		}
	}
	value = ScriptFieldValue();
	value.Type = ScriptFieldType(native.Type);
	value.Integer = native.Integer;
	value.Number = native.Number;
	value.Vector = native.Vector;
	value.Entity = native.Entity;
	if (hasText)
	{
		value.Text = ScriptUtf16ToUtf8(native.Text, std::min(native.TextLength, native.TextCapacity));
	}
	else if (value.Type == ScriptFieldType::Enum && !field.FindEnumName(native.Integer, value.Text))
	{
		value.Text = std::to_string(native.Integer); // a value the enum doesn't name (a cast in the script)
	}
	return true;
}

ScriptNativeApi& ScriptHost::GetNativeApi()
{
	return s_Native;
}
