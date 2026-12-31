#include "AudioEngine.h"
#include "Assets/AssetFiles.h"

#include "Core/Application.h"
#include "Core/Log.h"

#include <miniaudio.h>

#if defined(_WIN32)
	#include <objbase.h>
#endif

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <thread>


static const char* s_BusNames[(int)AudioBus::Count] = { "Music", "Effects", "UI" };

const char* GetAudioBusName(AudioBus bus)
{
	return (int)bus >= 0 && bus < AudioBus::Count ? s_BusNames[(int)bus] : "?";
}

bool FindAudioBus(const char* name, AudioBus& bus)
{
	for (int i = 0; i < (int)AudioBus::Count; i++)
	{
		if (std::strcmp(name, s_BusNames[i]) == 0)
		{
			bus = (AudioBus)i;
			return true;
		}
	}
	return false;
}

// The files miniaudio opens, when a pack is mounted: a sound is read from the pack whole, and decoded or streamed from memory
namespace
{
	struct PackSoundFile
	{
		std::vector<uint8_t> Bytes;
		size_t Position = 0;
	};

	ma_result OpenPackSound(ma_vfs*, const char* path, ma_uint32 openMode, ma_vfs_file* file)
	{
		if (openMode & MA_OPEN_MODE_WRITE)
		{
			return MA_ACCESS_DENIED;
		}
		auto sound = std::make_unique<PackSoundFile>();
		if (!AssetFiles::Read(path, sound->Bytes))
		{
			return MA_DOES_NOT_EXIST;
		}
		*file = sound.release();
		return MA_SUCCESS;
	}

	ma_result OpenPackSoundW(ma_vfs* vfs, const wchar_t* path, ma_uint32 openMode, ma_vfs_file* file)
	{
		return OpenPackSound(vfs, std::filesystem::path(path).u8string().c_str(), openMode, file);
	}

	ma_result ClosePackSound(ma_vfs*, ma_vfs_file file)
	{
		delete static_cast<PackSoundFile*>(file);
		return MA_SUCCESS;
	}

	ma_result ReadPackSound(ma_vfs*, ma_vfs_file file, void* destination, size_t size, size_t* bytesRead)
	{
		PackSoundFile& sound = *static_cast<PackSoundFile*>(file);
		const size_t count = std::min(size, sound.Bytes.size() - sound.Position);
		memcpy(destination, sound.Bytes.data() + sound.Position, count);
		sound.Position += count;
		if (bytesRead)
		{
			*bytesRead = count;
		}
		return count == 0 && size > 0 ? MA_AT_END : MA_SUCCESS;
	}

	ma_result WritePackSound(ma_vfs*, ma_vfs_file, const void*, size_t, size_t*)
	{
		return MA_ACCESS_DENIED;
	}

	ma_result SeekPackSound(ma_vfs*, ma_vfs_file file, ma_int64 offset, ma_seek_origin origin)
	{
		PackSoundFile& sound = *static_cast<PackSoundFile*>(file);
		const ma_int64 base = origin == ma_seek_origin_start ? 0 : origin == ma_seek_origin_current ? (ma_int64)sound.Position : (ma_int64)sound.Bytes.size();
		const ma_int64 position = base + offset;
		if (position < 0 || position > (ma_int64)sound.Bytes.size())
		{
			return MA_INVALID_ARGS;
		}
		sound.Position = (size_t)position;
		return MA_SUCCESS;
	}

	ma_result TellPackSound(ma_vfs*, ma_vfs_file file, ma_int64* cursor)
	{
		*cursor = (ma_int64)static_cast<PackSoundFile*>(file)->Position;
		return MA_SUCCESS;
	}

	ma_result GetPackSoundInfo(ma_vfs*, ma_vfs_file file, ma_file_info* info)
	{
		info->sizeInBytes = static_cast<PackSoundFile*>(file)->Bytes.size();
		return MA_SUCCESS;
	}

	ma_vfs* GetPackFileSystem()
	{
		static ma_vfs_callbacks s_Callbacks = { OpenPackSound, OpenPackSoundW, ClosePackSound, ReadPackSound, WritePackSound, SeekPackSound, TellPackSound, GetPackSoundInfo };
		return &s_Callbacks;
	}
}

namespace AudioEngine
{
	// The engine and what it keeps pointers to: the context (its device's backend) and the buses
	struct State
	{
		ma_context Context;
		ma_engine Engine;
		ma_sound_group Buses[(int)AudioBus::Count];
		ma_sound Preview;
		bool HasPreview = false;
		bool Silent = false;
		bool Paused = false;    // SetPaused
		bool Suspended = false; // SetSuspended
		AudioVolumes Volumes;
		std::string Description;
	};
	static std::unique_ptr<State> s_State;

	// The files read ahead (Preload). miniaudio's cache holds them, one reference each until ReleasePreloaded. The cache can
	// be used from any thread, but not for the same file at once while it loads: TakeFromPreloader sees to that
	struct Preloader
	{
		std::mutex Mutex;
		std::condition_variable Changed; // Queue, Loading or Quit
		std::deque<std::string> Queue;
		std::string Loading;             // the file the thread is at ("": none)
		std::set<std::string> Loaded;
		bool Quit = false;
		std::thread Thread;              // started by the first Preload
	};
	static Preloader s_Preloader;

	// As InitSound names a file: the cache finds it by that name
	static ma_result RegisterFile(const std::string& file)
	{
		ma_resource_manager* manager = ma_engine_get_resource_manager(&s_State->Engine);
		const std::filesystem::path path = std::filesystem::u8path(file);
#if defined(_WIN32)
		return ma_resource_manager_register_file_w(manager, path.wstring().c_str(), MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_DECODE);
#else
		return ma_resource_manager_register_file(manager, path.c_str(), MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_DECODE);
#endif
	}

	static void UnregisterFile(const std::string& file)
	{
		ma_resource_manager* manager = ma_engine_get_resource_manager(&s_State->Engine);
		const std::filesystem::path path = std::filesystem::u8path(file);
#if defined(_WIN32)
		ma_resource_manager_unregister_file_w(manager, path.wstring().c_str());
#else
		ma_resource_manager_unregister_file(manager, path.c_str());
#endif
	}

	static void RunPreloader()
	{
		std::unique_lock<std::mutex> lock(s_Preloader.Mutex);
		uint32_t count = 0;
		double milliseconds = 0.0;
		while (true)
		{
			const auto wake = []() { return s_Preloader.Quit || !s_Preloader.Queue.empty(); };
			if (count > 0 && !s_Preloader.Changed.wait_for(lock, std::chrono::milliseconds(500), wake))
			{
				// Quiet for a moment: the scripts have asked for all of theirs, one line for them
				Log::GetLogger()->info("Audio: {0} sound(s) loaded ahead in {1:.0f} ms, beside the game", count, milliseconds);
				count = 0;
				milliseconds = 0.0;
			}
			s_Preloader.Changed.wait(lock, wake);
			if (s_Preloader.Quit)
			{
				return;
			}
			const std::string file = std::move(s_Preloader.Queue.front());
			s_Preloader.Queue.pop_front();
			s_Preloader.Loading = file;
			lock.unlock();
			const auto start = std::chrono::steady_clock::now();
			const bool loaded = RegisterFile(file) == MA_SUCCESS;
			milliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			lock.lock();
			s_Preloader.Loading.clear();
			if (loaded)
			{
				s_Preloader.Loaded.insert(file);
				count++;
			}
			s_Preloader.Changed.notify_all();
		}
	}

	// Before this thread loads the file: it isn't loaded ahead any more, or its loading is over
	static void TakeFromPreloader(const std::string& file)
	{
		std::unique_lock<std::mutex> lock(s_Preloader.Mutex);
		auto& queue = s_Preloader.Queue;
		queue.erase(std::remove(queue.begin(), queue.end(), file), queue.end());
		s_Preloader.Changed.wait(lock, [&file]() { return s_Preloader.Loading != file; });
	}

	static void StopPreloader()
	{
		{
			std::lock_guard<std::mutex> lock(s_Preloader.Mutex);
			s_Preloader.Quit = true;
			s_Preloader.Changed.notify_all();
		}
		if (s_Preloader.Thread.joinable())
		{
			s_Preloader.Thread.join();
		}
		s_Preloader.Quit = false;
		ReleasePreloaded();
	}

	// The engine on the context's default output device. False (cleaned up) when there is none
	static bool InitEngine(State& state, const ma_backend* backends, ma_uint32 backendCount)
	{
		if (ma_context_init(backends, backendCount, nullptr, &state.Context) != MA_SUCCESS)
		{
			return false;
		}
		ma_engine_config config = ma_engine_config_init();
		config.pContext = &state.Context;
		if (AssetFiles::IsPackMounted())
		{
			config.pResourceManagerVFS = GetPackFileSystem();
		}
		if (ma_engine_init(&config, &state.Engine) != MA_SUCCESS)
		{
			ma_context_uninit(&state.Context);
			return false;
		}
		if (Application::Get()->GetCommandLine().Background)
		{
			ma_engine_set_volume(&state.Engine, 0.0f); // (test runs beside someone's work: silent)
		}
		return true;
	}

	void Initialize()
	{
		if (s_State)
		{
			return;
		}
#if defined(_WIN32)
		// This is the main (UI) thread: COM single-threaded on it, as Windows' file dialogs need. miniaudio initializes COM
		// as multithreaded on the thread that starts it, and keeps it so: a file dialog opened later (New Project, Open
		// Scene) then hung when it browsed. With COM already set, miniaudio leaves it (RPC_E_CHANGED_MODE, which it expects);
		// its audio thread is its own, multithreaded
		CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
#endif
		auto state = std::make_unique<State>();
		if (!InitEngine(*state, nullptr, 0))
		{
			// No audio device (or none that works): the null device consumes the sound at the same pace, silently
			const ma_backend null = ma_backend_null;
			if (!InitEngine(*state, &null, 1))
			{
				Log::GetLogger()->error("Audio: miniaudio could not start, not even without a device: no sound");
				return;
			}
			state->Silent = true;
		}
		for (ma_sound_group& bus : state->Buses)
		{
			ma_sound_group_init(&state->Engine, 0, nullptr, &bus);
		}

		ma_device* device = ma_engine_get_device(&state->Engine);
		state->Description = std::string(ma_get_backend_name(state->Context.backend)) + ": " +
			(state->Silent ? std::string("no audio device, sounds are silent") : std::string(device->playback.name)) + ", " +
			std::to_string(ma_engine_get_sample_rate(&state->Engine)) + " Hz, " + std::to_string(ma_engine_get_channels(&state->Engine)) +
			" channels";
		Log::GetLogger()->info("Audio: miniaudio {0}, {1}", ma_version_string(), state->Description);
		s_State = std::move(state);
	}

	void Shutdown()
	{
		if (!s_State)
		{
			return;
		}
		StopPreview();
		StopPreloader();
		for (ma_sound_group& bus : s_State->Buses)
		{
			ma_sound_group_uninit(&bus);
		}
		ma_engine_uninit(&s_State->Engine);
		ma_context_uninit(&s_State->Context);
		s_State.reset();
	}

	bool IsAvailable() { return s_State != nullptr; }
	bool IsSilent() { return s_State && s_State->Silent; }

	const std::string& GetDeviceDescription()
	{
		static const std::string none = "not available";
		return s_State ? s_State->Description : none;
	}

	void SetVolumes(const AudioVolumes& volumes)
	{
		if (!s_State)
		{
			return;
		}
		s_State->Volumes = volumes;
		ma_engine_set_volume(&s_State->Engine, Application::Get()->GetCommandLine().Background ? 0.0f : volumes.Master); // (--background: silent)
		for (int i = 0; i < (int)AudioBus::Count; i++)
		{
			ma_sound_group_set_volume(&s_State->Buses[i], volumes.Buses[i]);
		}
	}

	const AudioVolumes& GetVolumes()
	{
		static const AudioVolumes none;
		return s_State ? s_State->Volumes : none;
	}

	static void UpdateRunning(bool ran)
	{
		const bool runs = !s_State->Paused && !s_State->Suspended;
		if (runs == ran)
		{
			return;
		}
		if (runs)
		{
			ma_engine_start(&s_State->Engine);
		}
		else
		{
			ma_engine_stop(&s_State->Engine);
		}
	}

	void SetPaused(bool paused)
	{
		if (s_State && s_State->Paused != paused)
		{
			const bool ran = !s_State->Paused && !s_State->Suspended;
			s_State->Paused = paused;
			UpdateRunning(ran);
		}
	}

	void SetSuspended(bool suspended)
	{
		if (s_State && s_State->Suspended != suspended)
		{
			const bool ran = !s_State->Paused && !s_State->Suspended;
			s_State->Suspended = suspended;
			UpdateRunning(ran);
		}
	}

	bool IsPaused() { return s_State && s_State->Paused; }

	ma_engine* GetEngine() { return s_State ? &s_State->Engine : nullptr; }

	ma_sound* GetBus(AudioBus bus)
	{
		return s_State && (int)bus >= 0 && bus < AudioBus::Count ? &s_State->Buses[(int)bus] : nullptr;
	}

	bool InitSound(const std::string& file, uint32_t flags, AudioBus bus, ma_sound* sound, std::string& error)
	{
		if (!s_State)
		{
			error = "no audio";
			return false;
		}
		TakeFromPreloader(file);
		const std::filesystem::path path = std::filesystem::u8path(file);
#if defined(_WIN32)
		// The wide path: miniaudio's narrow one is the system's code page on Windows, not UTF-8
		const ma_result result = ma_sound_init_from_file_w(&s_State->Engine, path.wstring().c_str(), flags, GetBus(bus), nullptr, sound);
#else
		const ma_result result = ma_sound_init_from_file(&s_State->Engine, path.c_str(), flags, GetBus(bus), nullptr, sound);
#endif
		if (result != MA_SUCCESS)
		{
			error = "'" + path.filename().u8string() + "' can't be played (" + ma_result_description(result) + ")";
			return false;
		}
		return true;
	}

	void Preload(const std::string& file)
	{
		if (!s_State || file.empty())
		{
			return;
		}
		std::lock_guard<std::mutex> lock(s_Preloader.Mutex);
		if (s_Preloader.Loaded.count(file) > 0 || s_Preloader.Loading == file ||
			std::find(s_Preloader.Queue.begin(), s_Preloader.Queue.end(), file) != s_Preloader.Queue.end())
		{
			return;
		}
		s_Preloader.Queue.push_back(file);
		if (!s_Preloader.Thread.joinable())
		{
			s_Preloader.Thread = std::thread(RunPreloader);
		}
		s_Preloader.Changed.notify_all();
	}

	void ReleasePreloaded()
	{
		if (!s_State)
		{
			return;
		}
		std::unique_lock<std::mutex> lock(s_Preloader.Mutex);
		s_Preloader.Queue.clear();
		s_Preloader.Changed.wait(lock, []() { return s_Preloader.Loading.empty(); });
		for (const std::string& file : s_Preloader.Loaded)
		{
			UnregisterFile(file);
		}
		s_Preloader.Loaded.clear();
	}

	bool PlayPreview(const std::string& file, AudioBus bus, std::string& error)
	{
		StopPreview();
		if (!s_State)
		{
			error = "no audio";
			return false;
		}
		// Streamed: a long piece of music starts at once
		if (!InitSound(file, MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION, bus, &s_State->Preview, error))
		{
			return false;
		}
		s_State->HasPreview = true;
		ma_sound_start(&s_State->Preview);
		return true;
	}

	void StopPreview()
	{
		if (s_State && s_State->HasPreview)
		{
			ma_sound_uninit(&s_State->Preview);
			s_State->HasPreview = false;
		}
	}

	bool IsPreviewPlaying()
	{
		return s_State && s_State->HasPreview && ma_sound_is_playing(&s_State->Preview);
	}
}
