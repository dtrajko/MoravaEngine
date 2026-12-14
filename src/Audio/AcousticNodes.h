#pragma once

#include <miniaudio.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>


/**
 * What a wall does to a sound (docs/engine/Game_Engine_Runtime_Guide.html, 5.4): less volume and fewer high tones, by how
 * much is in the way (0: nothing, the samples as they came; 1: thick walls). Plain code on samples, no miniaudio: the node
 * below and the self-test use it.
 */
class MuffleFilter
{
public:
	static constexpr uint32_t MaxChannels = 8;

	void Initialize(uint32_t channels, uint32_t sampleRate);
	// amount: 0 to 1, gone to smoothly (SmoothSeconds), so walking past a wall's edge doesn't click
	void Process(const float* in, float* out, uint32_t frames, float amount);
	void Snap(float amount) { m_Amount = amount; } // at once: a sound that starts behind a wall

	static float GetGain(float amount);   // 1 to 0.2 (-14 dB)
	static float GetCutoff(float amount); // Hz: 18000 to 500

private:
	static constexpr float SmoothSeconds = 0.08f;
	uint32_t m_Channels = 2;
	float m_SampleRate = 48000.0f;
	float m_Amount = 0.0f;
	float m_Low[2][MaxChannels] = {};
};

/**
 * A room's echo: a feedback delay network of eight lines (their lengths without a common factor, mixed by a Hadamard
 * matrix, each losing its high tones a little faster), after two all-pass filters that blur the first echoes. As loud in
 * all for a short echo as for a long one. Stereo out (the channels after the second get nothing).
 */
class RoomReverb
{
public:
	void Initialize(uint32_t channels, uint32_t sampleRate);
	// decay: seconds until the echo is 60 dB down; wet: its loudness (0: none). Both gone to smoothly
	void Process(const float* in, float* out, uint32_t frames, float decay, float wet);
	void Snap(float decay, float wet) { m_Decay = decay; m_Wet = wet; }

private:
	struct Line
	{
		std::vector<float> Samples;
		uint32_t At = 0;
		float Low = 0.0f;
	};
	static constexpr int LineCount = 8;
	uint32_t m_Channels = 2;
	float m_SampleRate = 48000.0f;
	float m_Decay = 0.5f, m_Wet = 0.0f;
	float m_Damping = 0.5f;
	uint32_t m_QuietFrames = 0; // since the last sample in: after the echo is over nothing is computed
	Line m_Lines[LineCount];
	Line m_Diffusers[2];
};

/**
 * The same two in miniaudio's graph. SoundPathNode: after a spatial sound, before its bus (output 0) and the room's echo
 * (output 1). RoomReverbNode: in from the sounds, out to the Effects bus. Their settings come from the game's thread, the
 * samples are the audio thread's. Destroying one detaches it first (miniaudio waits for the audio thread).
 */
class SoundPathNode
{
public:
	static std::unique_ptr<SoundPathNode> Create(ma_engine* engine, ma_node* bus, ma_node* reverb); // reverb may be nullptr
	~SoundPathNode();
	SoundPathNode(const SoundPathNode&) = delete;
	SoundPathNode& operator=(const SoundPathNode&) = delete;

	ma_node* GetNode() { return &m_Node.Base; }
	void Forget() { m_Initialized = false; } // the engine is gone already (the process ends), its graph with it
	void SetMuffling(float amount) { m_Amount.store(amount, std::memory_order_relaxed); }
	float GetMuffling() const { return m_Amount.load(std::memory_order_relaxed); }

private:
	SoundPathNode() = default;
	static void Process(ma_node* node, const float** in, ma_uint32* framesIn, float** out, ma_uint32* framesOut);

	struct Node
	{
		ma_node_base Base; // first: miniaudio's ma_node* is this struct's address
		SoundPathNode* Owner = nullptr;
	};
	Node m_Node = {};
	bool m_Initialized = false;
	uint32_t m_Channels = 2;
	std::atomic<float> m_Amount{ 0.0f };
	bool m_Started = false; // the audio thread's: its first samples start at the amount, no fade to it
	MuffleFilter m_Filter;
};

class RoomReverbNode
{
public:
	static std::unique_ptr<RoomReverbNode> Create(ma_engine* engine, ma_node* bus);
	~RoomReverbNode();
	RoomReverbNode(const RoomReverbNode&) = delete;
	RoomReverbNode& operator=(const RoomReverbNode&) = delete;

	ma_node* GetNode() { return &m_Node.Base; }
	void Forget() { m_Initialized = false; }
	void SetRoom(float decaySeconds, float wet)
	{
		m_Decay.store(decaySeconds, std::memory_order_relaxed);
		m_Wet.store(wet, std::memory_order_relaxed);
	}

private:
	RoomReverbNode() = default;
	static void Process(ma_node* node, const float** in, ma_uint32* framesIn, float** out, ma_uint32* framesOut);

	struct Node
	{
		ma_node_base Base;
		RoomReverbNode* Owner = nullptr;
	};
	Node m_Node = {};
	bool m_Initialized = false;
	std::atomic<float> m_Decay{ 0.5f }, m_Wet{ 0.0f };
	RoomReverb m_Reverb;
};
