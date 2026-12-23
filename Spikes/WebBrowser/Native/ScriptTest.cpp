// The engine's side of the C# test: the real function tables (src/Scripting/ScriptApi.h) filled with a few small functions,
// and the calls ScriptRuntime makes: create a script, OnCreate, OnUpdate, an exception at the boundary; then what a call costs.
#include "Spike.h"
#include "Scripting/ScriptApi.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

namespace
{
	ScriptNativeApi s_Native;
	ScriptManagedApi s_Managed;
	int s_Errors = 0;
	std::string s_LastError;
	double s_Time = 0.0;
	uint64_t s_Calls = 0;

	struct SpikeEntity { glm::vec3 Translation{ 0.0f }; ScriptQuat Rotation; };
	SpikeEntity s_Entities[16];
	SpikeEntity* Find(uint64_t id) { return id > 0 && id < 16 ? &s_Entities[id] : nullptr; }

	std::string Narrow(const char16_t* text, int length)
	{
		std::string result;
		for (int i = 0; i < length; i++)
			result += text[i] < 128 ? (char)text[i] : '?';
		return result;
	}

	double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

	void* Create(const char16_t* name, uint64_t entity)
	{
		return s_Managed.CreateInstance(name, (int)std::char_traits<char16_t>::length(name), entity);
	}

	// Nanoseconds per call: calls until 0.3 s have passed, the best of 5
	template <typename F> double Cost(int perRound, F&& round)
	{
		double best = 1e9;
		for (int i = 0; i < 5; i++)
		{
			double start = Now(), elapsed = 0.0;
			int rounds = 0;
			do { round(); rounds++; elapsed = Now() - start; } while (elapsed < 0.3);
			best = std::min(best, elapsed / rounds / perRound * 1e9);
		}
		return best;
	}
}

extern "C" SPIKE_EXPORT int Spike_ScriptTest(int (*initialize)(ScriptNativeApi*, ScriptManagedApi*))
{
	s_Native.Log = [](int level, const char16_t* text, int length)
	{
		std::string line = Narrow(text, length);
		if (level == 2) { s_Errors++; s_LastError = line; }
		else SpikeLog("  C#: %s", line.c_str());
	};
	s_Native.Entity_Exists = [](uint64_t id) -> int32_t { s_Calls++; return Find(id) != nullptr; };
	s_Native.Entity_GetTranslation = [](uint64_t id, glm::vec3* out) -> int32_t { auto* e = Find(id); if (e) *out = e->Translation; return e != nullptr; };
	s_Native.Entity_SetTranslation = [](uint64_t id, const glm::vec3* in) -> int32_t { auto* e = Find(id); if (e) e->Translation = *in; return e != nullptr; };
	s_Native.Entity_GetRotation = [](uint64_t id, ScriptQuat* out) -> int32_t { auto* e = Find(id); if (e) *out = e->Rotation; return e != nullptr; };
	s_Native.Entity_SetRotation = [](uint64_t id, const ScriptQuat* in) -> int32_t { auto* e = Find(id); if (e) e->Rotation = *in; return e != nullptr; };
	s_Native.Time_Get = [](ScriptTime* out) { *out = {}; out->Time = s_Time; out->DeltaTime = 1.0f / 60.0f; };

	SpikeCheck("C++ calls C#: the tables exchanged", initialize(&s_Native, &s_Managed) == 0 && s_Managed.InvokeUpdate != nullptr);
	char16_t version[64];
	int length = s_Managed.GetRuntimeVersion(version, 64);
	SpikeCheck("a string from C#", length > 0);
	SpikeLog("  .NET %s", Narrow(version, length).c_str());

	int classes = s_Managed.DescribeScripts(nullptr, [](void*, const ScriptFieldReport*) {});
	SpikeLog("  %d script classes, their fields read by reflection", classes);
	SpikeCheck("the game's classes described", classes > 20);

	// The Sample game's own Spinner: 45 degrees a second, one second
	void* spinner = Create(u"Sample.Spinner", 1);
	SpikeCheck("a script created (Sample.Spinner)", spinner != nullptr);
	if (!spinner) { SpikeLog("  %s", s_LastError.c_str()); return SpikeFailures(); }
	bool ok = s_Managed.InvokeCreate(spinner) == 0;
	for (int i = 0; i < 60; i++)
		ok = ok && s_Managed.InvokeUpdate(spinner, 1.0f / 60.0f) == 0;
	float degrees = 2.0f * std::atan2(s_Entities[1].Rotation.Y, s_Entities[1].Rotation.W) * 57.29578f;
	const ScriptQuat& q = s_Entities[1].Rotation;
	SpikeLog("  after a second: %.3f degrees (%.4f %.4f %.4f %.4f)", degrees, q.X, q.Y, q.Z, q.W);
	SpikeCheck("C# calls C++ (45 degrees)", ok && std::abs(degrees - 45.0f) < 0.05f);

	void* coin = Create(u"Sample.Coin", 2);
	s_Entities[2].Translation = { 1.0f, 2.0f, 3.0f };
	s_Managed.InvokeCreate(coin);
	s_Time = 0.4;
	s_Managed.InvokeUpdate(coin, 1.0f / 60.0f);
	SpikeCheck("Sample.Coin bobs", s_Entities[2].Translation.y != 2.0f && std::abs(s_Entities[2].Translation.y - 2.0f) <= 0.0801f);

	void* thrower = Create(u"SpikeThrower", 3);
	s_Errors = 0;
	int result = s_Managed.InvokeUpdate(thrower, 0.0f);
	SpikeLog("EXPECTED a script throws on purpose: %s", s_LastError.substr(0, s_LastError.find('\n')).c_str());
	SpikeCheck("a script's exception is caught at the boundary", result == 1 && s_Errors == 1);

	void* empty = Create(u"SpikeEmpty", 4);
	s_Managed.InvokeCreate(empty);
	void* caller = Create(u"SpikeCaller", 5);
	void* math = Create(u"SpikeMath", 6);
	SpikeLog("  cost: C++ -> C# (an empty OnUpdate)     %8.1f ns", Cost(1000, [&] { for (int i = 0; i < 1000; i++) s_Managed.InvokeUpdate(empty, 0.0f); }));
	SpikeLog("  cost: C# -> C++ (Entity.Exists)         %8.1f ns", Cost(10000, [&] { s_Managed.InvokeUpdate(caller, 0.0f); }));
	SpikeLog("  cost: Spinner.OnUpdate (2 calls, math)  %8.1f ns", Cost(1000, [&] { for (int i = 0; i < 1000; i++) s_Managed.InvokeUpdate(spinner, 0.0f); }));
	SpikeLog("  cost: C# math, a step of 3 vectors      %8.1f ns", Cost(10000, [&] { s_Managed.InvokeUpdate(math, 0.01f); }));
	for (void* instance : { spinner, coin, thrower, empty, caller, math })
		s_Managed.DestroyInstance(instance);
	return SpikeFailures();
}

// The desktop's way of loading a game: the bytes of a file into a collectible context
extern "C" SPIKE_EXPORT int Spike_LoadGameTest(const char16_t* path, int length)
{
	s_Errors = 0;
	s_LastError.clear();
	int result = s_Managed.LoadGameAssembly(path, length);
	SpikeLog("A game loaded from a separate file, as the desktop does (hot reload): %s", result == 0 ? "the file is read" : s_LastError.c_str());
	if (result == 0)
	{
		void* spinner = Create(u"Sample.Spinner", 7);
		bool runs = spinner && s_Managed.InvokeUpdate(spinner, 1.0f) == 0;
		SpikeLog(runs ? "  its scripts run" : "KNOWN LIMIT its scripts don't run in a browser: the build leaves out the parts of .NET that only they need");
		if (spinner) s_Managed.DestroyInstance(spinner);
		SpikeLog("  unloaded: %d (0: collected, 1: still alive)", s_Managed.UnloadGameAssembly());
	}
	return result;
}

// For the frame loop: a script that turns the mesh
extern "C" void* SpikeScriptCreateSpinner() { return Create(u"Sample.Spinner", 8); }
extern "C" void SpikeScriptUpdate(void* script, float dt, float rotation[4])
{
	s_Managed.InvokeUpdate(script, dt);
	std::memcpy(rotation, &s_Entities[8].Rotation, 16);
}
