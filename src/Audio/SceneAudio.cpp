#include "SceneAudio.h"

#include "AcousticNodes.h"
#include "AudioEngine.h"

#include "EnvMapVulkan/EnvMapVulkanScene.h"
#include "EnvMapVulkan/EnvMapVulkanSceneData.h"

#include "Physics/ScenePhysics.h"

#include "Core/Log.h"

#include <miniaudio.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>


// An entity's sound and where it was in the last frame (its velocity)
struct SceneAudio::EntitySound
{
	ma_sound Sound;
	bool Initialized = false;
	bool Spatial = true;
	glm::vec3 Position = glm::vec3(0.0f);
	bool Placed = false;
	std::string Clip; // the one it was made of: a changed clip makes a new sound
	bool Stream = false;
	std::unique_ptr<SoundPathNode> Path; // a spatial sound's way to its bus, through the walls (gone after the sound)
	float NextMeasure = 0.0f;            // seconds until its walls are measured again
};

struct SceneAudio::OneShot
{
	ma_sound Sound;
	std::unique_ptr<SoundPathNode> Path;
	glm::vec3 Position = glm::vec3(0.0f);
	float NextMeasure = 0.0f;
};

// Seconds between two measurings of a sound's walls (the filter goes smoothly from one to the next), and between two whole
// looks round the listener's room
static constexpr float MufflingInterval = 0.12f;
static constexpr float RoomInterval = 0.25f;
static constexpr float RoomJump = 3.0f;     // meters in a frame: elsewhere (a spawn, the death camera), measured at once
static constexpr float ReverbLevel = 0.45f; // at Reverb 1 in a closed room: the echo's energy about 10 dB under the sound's

// The sound through its path to its bus (the Effects bus's also to the room's echo). Without one it stays on its bus
static std::unique_ptr<SoundPathNode> MakePath(ma_sound& sound, AudioBus bus, RoomReverbNode* reverb)
{
	std::unique_ptr<SoundPathNode> path = SoundPathNode::Create(AudioEngine::GetEngine(), AudioEngine::GetBus(bus),
		bus == AudioBus::Effects && reverb ? reverb->GetNode() : nullptr);
	if (path && ma_node_attach_output_bus(&sound, 0, path->GetNode(), 0) != MA_SUCCESS)
	{
		ma_node_attach_output_bus(&sound, 0, AudioEngine::GetBus(bus), 0);
		path.reset();
	}
	return path;
}

// A position jump faster than this (meters per second) is a teleport, not a movement: no Doppler shift for it
static constexpr float MaxSoundSpeed = 100.0f;

static glm::vec3 GetVelocity(const glm::vec3& from, const glm::vec3& to, float frameTime)
{
	if (frameTime <= 0.0f)
	{
		return glm::vec3(0.0f);
	}
	const glm::vec3 velocity = (to - from) / frameTime;
	return glm::length(velocity) > MaxSoundSpeed ? glm::vec3(0.0f) : velocity;
}

SceneAudio::SceneAudio() = default;

SceneAudio::~SceneAudio()
{
	Stop();
}

ma_sound* SceneAudio::GetClip(const std::string& clip)
{
	if (auto it = m_Clips.find(clip); it != m_Clips.end())
	{
		return it->second.get();
	}
	auto sound = std::make_unique<ma_sound>();
	std::string error;
	if (!AudioEngine::InitSound(clip, MA_SOUND_FLAG_DECODE, AudioBus::Effects, sound.get(), error))
	{
		if (std::find(m_ReportedClips.begin(), m_ReportedClips.end(), clip) == m_ReportedClips.end())
		{
			m_ReportedClips.push_back(clip);
			Log::GetLogger()->error("Audio: {0}", error);
		}
		m_Clips[clip] = nullptr; // not tried again in this game
		return nullptr;
	}
	return (m_Clips[clip] = std::move(sound)).get();
}

bool SceneAudio::CreateSound(EntitySound& sound, const AudioSourceComponent& source)
{
	ma_engine* engine = AudioEngine::GetEngine();
	if (!engine || source.Clip.empty())
	{
		return false;
	}
	const ma_uint32 spatial = source.Spatial ? 0 : MA_SOUND_FLAG_NO_SPATIALIZATION;
	if (source.Stream)
	{
		std::string error;
		if (!AudioEngine::InitSound(source.Clip, MA_SOUND_FLAG_STREAM | spatial, source.Bus, &sound.Sound, error))
		{
			Log::GetLogger()->error("Audio: {0}", error);
			return false;
		}
	}
	else
	{
		ma_sound* clip = GetClip(source.Clip);
		if (!clip || ma_sound_init_copy(engine, clip, spatial, AudioEngine::GetBus(source.Bus), &sound.Sound) != MA_SUCCESS)
		{
			return false;
		}
	}
	sound.Initialized = true;
	sound.Spatial = source.Spatial;
	sound.Clip = source.Clip;
	sound.Stream = source.Stream;
	if (source.Spatial)
	{
		ma_sound_set_attenuation_model(&sound.Sound, ma_attenuation_model_inverse);
		ma_sound_set_min_distance(&sound.Sound, std::max(source.MinDistance, 0.01f));
		ma_sound_set_max_distance(&sound.Sound, std::max(source.MaxDistance, source.MinDistance));
		sound.Path = MakePath(sound.Sound, source.Bus, m_Reverb.get());
	}
	ma_sound_set_volume(&sound.Sound, source.Volume);
	ma_sound_set_pitch(&sound.Sound, std::max(source.Pitch, 0.01f));
	ma_sound_set_looping(&sound.Sound, source.Loop ? MA_TRUE : MA_FALSE);
	return true;
}

void SceneAudio::Start(EnvMapVulkanScene& scene, const ScenePhysics* physics)
{
	Stop();
	if (!AudioEngine::IsAvailable())
	{
		return;
	}
	m_Scene = &scene;
	m_Physics = physics;
	m_Reverb = RoomReverbNode::Create(AudioEngine::GetEngine(), AudioEngine::GetBus(AudioBus::Effects));
	AudioEngine::StopPreview();
	scene.Each<AudioSourceComponent>([&](EnvMapVulkanEntityID entity, AudioSourceComponent& source)
	{
		auto sound = std::make_unique<EntitySound>();
		CreateSound(*sound, source);
		m_Sounds[entity] = std::move(sound);
	});
	// Placed before the first sound plays, so it doesn't start from the world's origin
	Update(0.0f);
	uint32_t started = 0;
	scene.Each<AudioSourceComponent>([&](EnvMapVulkanEntityID entity, AudioSourceComponent& source)
	{
		if (source.PlayOnStart && Play(entity))
		{
			started++;
		}
	});
	if (m_Occlusion > 0.0f || m_ReverbAmount > 0.0f)
	{
		Log::GetLogger()->info("Audio: the rooms' sound: occlusion {0:.2f}, reverb {1:.2f}", m_Occlusion, m_ReverbAmount);
	}
	if (!m_Sounds.empty())
	{
		Log::GetLogger()->info("Audio: {0} sound(s), {1} playing from the start, {2} clip(s) loaded", m_Sounds.size(), started,
			m_Clips.size());
	}
}

void SceneAudio::AddEntities(const std::vector<EnvMapVulkanEntityID>& entities)
{
	if (!m_Scene)
	{
		return;
	}
	for (EnvMapVulkanEntityID entity : entities)
	{
		const AudioSourceComponent* source = m_Scene->TryGet<AudioSourceComponent>(entity);
		if (!source || m_Sounds.count(entity) > 0)
		{
			continue;
		}
		auto sound = std::make_unique<EntitySound>();
		CreateSound(*sound, *source);
		// Where its entity is before it plays (not from where the last sound was)
		if (sound->Initialized && sound->Spatial)
		{
			sound->Position = glm::vec3(m_Scene->GetWorldTransform(entity)[3]);
			sound->Placed = true;
			ma_sound_set_position(&sound->Sound, sound->Position.x, sound->Position.y, sound->Position.z);
			if (sound->Path && source->PlayOnStart)
			{
				sound->Path->SetMuffling(GetHeardMuffling(sound->Position));
			}
		}
		m_Sounds[entity] = std::move(sound);
		if (source->PlayOnStart)
		{
			Play(entity);
		}
	}
}

void SceneAudio::Stop()
{
	if (!AudioEngine::IsAvailable())
	{
		// Shut down already (the process ends): the sounds went with the engine
		for (auto& [entity, sound] : m_Sounds)
		{
			if (sound->Path) { sound->Path->Forget(); }
		}
		for (auto& oneShot : m_OneShots)
		{
			if (oneShot->Path) { oneShot->Path->Forget(); }
		}
		if (m_Reverb) { m_Reverb->Forget(); }
		m_Reverb.reset();
		m_Physics = nullptr;
		m_Sounds.clear();
		m_OneShots.clear();
		m_Clips.clear();
		m_Scene = nullptr;
		return;
	}
	for (auto& [entity, sound] : m_Sounds)
	{
		if (sound->Initialized)
		{
			ma_sound_uninit(&sound->Sound);
		}
	}
	m_Sounds.clear();
	for (auto& oneShot : m_OneShots)
	{
		ma_sound_uninit(&oneShot->Sound);
	}
	m_OneShots.clear();
	m_Reverb.reset(); // (after the paths into it)
	m_Physics = nullptr;
	m_RoomMeasured = false;
	m_Room = RoomAcoustics::RoomProbe();
	m_Occlusion = m_ReverbAmount = m_RoomRays = 0.0f;
	m_RayCount = m_LastRayCount = 0;
	// The copies are gone: now their clips
	for (auto& [file, clip] : m_Clips)
	{
		if (clip)
		{
			ma_sound_uninit(clip.get());
		}
	}
	m_Clips.clear();
	m_ReportedClips.clear();
	m_Scene = nullptr;
	m_Listener = NoEntity;
	m_ListenerPlaced = false;
}

void SceneAudio::UpdateListener(float frameTime)
{
	ma_engine* engine = AudioEngine::GetEngine();

	// The active listener, else the primary game camera
	m_Listener = NoEntity;
	m_Scene->Each<AudioListenerComponent>([&](EnvMapVulkanEntityID entity, AudioListenerComponent& listener)
	{
		if (m_Listener == NoEntity && listener.Active)
		{
			m_Listener = entity;
		}
	});
	if (m_Listener == NoEntity)
	{
		m_Listener = EnvMapVulkanSceneData::FindPrimaryCamera(*m_Scene);
	}
	if (m_Listener == NoEntity)
	{
		return;
	}

	const glm::mat4 world = m_Scene->GetWorldTransform(m_Listener);
	glm::vec3 position = glm::vec3(world[3]);
	glm::vec3 forward = -glm::vec3(world[2]);
	glm::vec3 up = glm::vec3(world[1]);
	if (m_Scene->Has<CameraComponent>(m_Listener))
	{
		// A camera looks as the renderer places it (EnvMapVulkanSceneData::PlaceGameCamera): X down (positive) and up, Y
		// around the vertical axis, 0 along -Z; heard level, also while a script rolls it
		const TransformComponent placement = EnvMapVulkanSceneData::GetGameCameraPlacement(*m_Scene, m_Listener);
		position = placement.Translation;
		forward = EnvMapVulkanSceneData::GetCameraForward(placement.Rotation);
		up = glm::vec3(0.0f, 1.0f, 0.0f);
	}
	if (glm::length(forward) < 1e-6f || glm::length(up) < 1e-6f)
	{
		return;
	}
	const glm::vec3 velocity = m_ListenerPlaced ? GetVelocity(m_ListenerPosition, position, frameTime) : glm::vec3(0.0f);
	m_ListenerPosition = position;
	m_ListenerPlaced = true;
	forward = glm::normalize(forward);
	ma_engine_listener_set_position(engine, 0, position.x, position.y, position.z);
	ma_engine_listener_set_direction(engine, 0, forward.x, forward.y, forward.z);
	ma_engine_listener_set_world_up(engine, 0, up.x, up.y, up.z);
	ma_engine_listener_set_velocity(engine, 0, velocity.x, velocity.y, velocity.z);
}

RoomAcoustics::Ray SceneAudio::GetRay() const
{
	return [this](const glm::vec3& origin, const glm::vec3& direction, float maxDistance, float& distance)
	{
		m_RayCount++;
		return m_Physics->RaycastBarrier(origin, direction, maxDistance, distance);
	};
}

float SceneAudio::MeasureMuffling(const glm::vec3& position) const
{
	return m_Physics && m_ListenerPlaced ? RoomAcoustics::MeasureMuffling(GetRay(), m_ListenerPosition, position) : 0.0f;
}

float SceneAudio::GetHeardMuffling(const glm::vec3& position) const
{
	return m_Occlusion > 0.0f ? m_Occlusion * MeasureMuffling(position) : 0.0f;
}

float SceneAudio::GetMuffling(EnvMapVulkanEntityID entity) const
{
	auto it = m_Sounds.find(entity);
	return it != m_Sounds.end() && it->second->Path ? it->second->Path->GetMuffling() : 0.0f;
}

// The room the listener is in, for the echo
void SceneAudio::UpdateRoom(float frameTime)
{
	const AudioListenerComponent* listener = m_Listener != NoEntity ? m_Scene->TryGet<AudioListenerComponent>(m_Listener) : nullptr;
	m_Occlusion = listener ? glm::clamp(listener->Occlusion, 0.0f, 1.0f) : 0.0f;
	m_ReverbAmount = listener ? glm::clamp(listener->Reverb, 0.0f, 2.0f) : 0.0f;
	if (!m_Reverb)
	{
		return;
	}
	if (m_ReverbAmount <= 0.0f || !m_Physics || !m_ListenerPlaced)
	{
		m_Reverb->SetRoom(0.5f, 0.0f);
		m_RoomMeasured = false;
		return;
	}
	if (!m_RoomMeasured || glm::distance(m_RoomPosition, m_ListenerPosition) > RoomJump)
	{
		m_Room.Measure(GetRay(), m_ListenerPosition);
		m_RoomMeasured = true;
	}
	else
	{
		m_RoomRays = std::min(m_RoomRays + (float)RoomAcoustics::RoomProbe::DirectionCount * frameTime / RoomInterval,
			(float)RoomAcoustics::RoomProbe::DirectionCount);
		const int rays = (int)m_RoomRays;
		m_RoomRays -= (float)rays;
		if (rays > 0)
		{
			m_Room.Update(GetRay(), m_ListenerPosition, rays);
		}
	}
	m_RoomPosition = m_ListenerPosition;
	const RoomAcoustics::Room& room = m_Room.GetRoom();
	m_Reverb->SetRoom(room.DecaySeconds, ReverbLevel * m_ReverbAmount * room.Enclosure);
}

void SceneAudio::Update(float frameTime)
{
	if (!m_Scene)
	{
		return;
	}
	m_LastRayCount = m_RayCount; // (with the ones of the sounds the scripts played in this frame)
	m_RayCount = 0;
	UpdateListener(frameTime);
	UpdateRoom(frameTime);

	for (auto it = m_Sounds.begin(); it != m_Sounds.end();)
	{
		EntitySound& sound = *it->second;
		// Gone with its entity (a script destroyed it, or the editor), or its sound
		if (!m_Scene->Exists(it->first) || !m_Scene->Has<AudioSourceComponent>(it->first))
		{
			if (sound.Initialized)
			{
				ma_sound_uninit(&sound.Sound);
			}
			it = m_Sounds.erase(it);
			continue;
		}
		if (sound.Initialized && sound.Spatial)
		{
			const glm::vec3 position = glm::vec3(m_Scene->GetWorldTransform(it->first)[3]);
			const glm::vec3 velocity = sound.Placed ? GetVelocity(sound.Position, position, frameTime) : glm::vec3(0.0f);
			sound.Position = position;
			sound.Placed = true;
			ma_sound_set_position(&sound.Sound, position.x, position.y, position.z);
			ma_sound_set_velocity(&sound.Sound, velocity.x, velocity.y, velocity.z);
			sound.NextMeasure -= frameTime;
			if (sound.Path && sound.NextMeasure <= 0.0f && ma_sound_is_playing(&sound.Sound))
			{
				sound.NextMeasure = MufflingInterval;
				sound.Path->SetMuffling(GetHeardMuffling(position));
			}
		}
		++it;
	}

	// Finished one-shots
	m_OneShots.erase(std::remove_if(m_OneShots.begin(), m_OneShots.end(), [](const std::unique_ptr<OneShot>& oneShot)
	{
		if (ma_sound_at_end(&oneShot->Sound) || !ma_sound_is_playing(&oneShot->Sound))
		{
			ma_sound_uninit(&oneShot->Sound);
			return true;
		}
		return false;
	}), m_OneShots.end());
	for (const std::unique_ptr<OneShot>& oneShot : m_OneShots)
	{
		oneShot->NextMeasure -= frameTime;
		if (oneShot->Path && oneShot->NextMeasure <= 0.0f)
		{
			oneShot->NextMeasure = MufflingInterval;
			oneShot->Path->SetMuffling(GetHeardMuffling(oneShot->Position));
		}
	}
}

bool SceneAudio::Play(EnvMapVulkanEntityID entity)
{
	auto it = m_Sounds.find(entity);
	const AudioSourceComponent* source = m_Scene ? m_Scene->TryGet<AudioSourceComponent>(entity) : nullptr;
	if (!source)
	{
		return false;
	}
	if (it == m_Sounds.end())
	{
		// Added to the entity while the game runs
		it = m_Sounds.emplace(entity, std::make_unique<EntitySound>()).first;
	}
	EntitySound& sound = *it->second;
	if (sound.Initialized && (sound.Clip != source->Clip || sound.Stream != source->Stream || sound.Spatial != source->Spatial))
	{
		ma_sound_uninit(&sound.Sound);
		sound = EntitySound();
	}
	if (!sound.Initialized && !CreateSound(sound, *source))
	{
		return false;
	}
	ApplySettings(entity);
	if (ma_sound_at_end(&sound.Sound))
	{
		ma_sound_seek_to_pcm_frame(&sound.Sound, 0);
	}
	if (sound.Path && !ma_sound_is_playing(&sound.Sound))
	{
		sound.Path->SetMuffling(GetHeardMuffling(glm::vec3(m_Scene->GetWorldTransform(entity)[3])));
		sound.NextMeasure = MufflingInterval;
	}
	return ma_sound_start(&sound.Sound) == MA_SUCCESS;
}

bool SceneAudio::Pause(EnvMapVulkanEntityID entity)
{
	auto it = m_Sounds.find(entity);
	if (it == m_Sounds.end() || !it->second->Initialized)
	{
		return m_Scene && m_Scene->Has<AudioSourceComponent>(entity); // not playing: nothing to pause
	}
	return ma_sound_stop(&it->second->Sound) == MA_SUCCESS;
}

bool SceneAudio::StopSound(EnvMapVulkanEntityID entity)
{
	auto it = m_Sounds.find(entity);
	if (it == m_Sounds.end() || !it->second->Initialized)
	{
		return m_Scene && m_Scene->Has<AudioSourceComponent>(entity);
	}
	ma_sound_stop(&it->second->Sound);
	ma_sound_seek_to_pcm_frame(&it->second->Sound, 0);
	return true;
}

bool SceneAudio::IsPlaying(EnvMapVulkanEntityID entity) const
{
	auto it = m_Sounds.find(entity);
	return it != m_Sounds.end() && it->second->Initialized && ma_sound_is_playing(&it->second->Sound);
}

bool SceneAudio::ApplySettings(EnvMapVulkanEntityID entity)
{
	auto it = m_Sounds.find(entity);
	const AudioSourceComponent* source = m_Scene ? m_Scene->TryGet<AudioSourceComponent>(entity) : nullptr;
	if (!source)
	{
		return false;
	}
	if (it == m_Sounds.end() || !it->second->Initialized)
	{
		return true; // taken when it plays
	}
	ma_sound* sound = &it->second->Sound;
	ma_sound_set_volume(sound, source->Volume);
	ma_sound_set_pitch(sound, std::max(source->Pitch, 0.01f));
	ma_sound_set_looping(sound, source->Loop ? MA_TRUE : MA_FALSE);
	if (it->second->Spatial)
	{
		ma_sound_set_min_distance(sound, std::max(source->MinDistance, 0.01f));
		ma_sound_set_max_distance(sound, std::max(source->MaxDistance, source->MinDistance));
	}
	return true;
}

bool SceneAudio::PlayOneShot(const std::string& clip, const glm::vec3* position, AudioBus bus, float volume, float pitch, float minDistance)
{
	ma_engine* engine = AudioEngine::GetEngine();
	ma_sound* source = m_Scene && engine ? GetClip(clip) : nullptr;
	if (!source)
	{
		return false;
	}
	if (m_OneShots.size() >= MaxOneShots)
	{
		ma_sound_uninit(&m_OneShots.front()->Sound);
		m_OneShots.erase(m_OneShots.begin());
	}
	auto oneShot = std::make_unique<OneShot>();
	if (ma_sound_init_copy(engine, source, position ? 0 : MA_SOUND_FLAG_NO_SPATIALIZATION, AudioEngine::GetBus(bus), &oneShot->Sound)
		!= MA_SUCCESS)
	{
		return false;
	}
	if (position)
	{
		ma_sound_set_attenuation_model(&oneShot->Sound, ma_attenuation_model_inverse);
		ma_sound_set_min_distance(&oneShot->Sound, std::max(minDistance, 0.01f));
		ma_sound_set_position(&oneShot->Sound, position->x, position->y, position->z);
		oneShot->Position = *position;
		oneShot->NextMeasure = MufflingInterval;
		oneShot->Path = MakePath(oneShot->Sound, bus, m_Reverb.get());
		if (oneShot->Path)
		{
			oneShot->Path->SetMuffling(GetHeardMuffling(*position));
		}
	}
	ma_sound_set_volume(&oneShot->Sound, volume);
	ma_sound_set_pitch(&oneShot->Sound, std::max(pitch, 0.01f));
	if (ma_sound_start(&oneShot->Sound) != MA_SUCCESS)
	{
		ma_sound_uninit(&oneShot->Sound);
		return false;
	}
	m_OneShots.push_back(std::move(oneShot));
	return true;
}

SceneAudio::Stats SceneAudio::GetStats() const
{
	Stats stats;
	stats.Sources = (uint32_t)m_Sounds.size();
	for (const auto& [entity, sound] : m_Sounds)
	{
		if (sound->Initialized && ma_sound_is_playing(&sound->Sound))
		{
			stats.Playing++;
			stats.Muffled += sound->Path && sound->Path->GetMuffling() > 0.0f ? 1 : 0;
		}
	}
	for (const auto& oneShot : m_OneShots)
	{
		stats.Muffled += oneShot->Path && oneShot->Path->GetMuffling() > 0.0f ? 1 : 0;
	}
	stats.Rays = m_LastRayCount;
	stats.OneShots = (uint32_t)m_OneShots.size();
	for (const auto& [file, clip] : m_Clips)
	{
		stats.Clips += clip ? 1 : 0;
	}
	stats.Listener = m_Listener;
	return stats;
}
