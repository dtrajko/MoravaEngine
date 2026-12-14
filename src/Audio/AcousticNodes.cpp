#include "AcousticNodes.h"

#include <algorithm>
#include <cmath>
#include <cstring>


static constexpr float TwoPi = 6.28318530718f;

// ---- MuffleFilter

float MuffleFilter::GetGain(float amount)
{
	return std::pow(10.0f, -0.7f * std::clamp(amount, 0.0f, 1.0f));
}

float MuffleFilter::GetCutoff(float amount)
{
	return 18000.0f * std::pow(500.0f / 18000.0f, std::clamp(amount, 0.0f, 1.0f));
}

void MuffleFilter::Initialize(uint32_t channels, uint32_t sampleRate)
{
	m_Channels = std::clamp(channels, 1u, MaxChannels);
	m_SampleRate = (float)std::max(sampleRate, 8000u);
	m_Amount = 0.0f;
	std::memset(m_Low, 0, sizeof(m_Low));
}

void MuffleFilter::Process(const float* in, float* out, uint32_t frames, float amount)
{
	amount = std::clamp(amount, 0.0f, 1.0f);
	if (amount <= 0.0f && m_Amount <= 0.0f)
	{
		// Nothing in the way: the sound as it is. The filter keeps up with it, for a smooth start later
		if (in != out)
		{
			std::memcpy(out, in, (size_t)frames * m_Channels * sizeof(float));
		}
		for (uint32_t c = 0; frames > 0 && c < m_Channels; c++)
		{
			m_Low[0][c] = m_Low[1][c] = in[(size_t)(frames - 1) * m_Channels + c];
		}
		return;
	}
	constexpr uint32_t BlockFrames = 32; // the filter's settings change this often
	for (uint32_t start = 0; start < frames; start += BlockFrames)
	{
		const uint32_t count = std::min(BlockFrames, frames - start);
		const float gainBefore = GetGain(m_Amount);
		const float step = 1.0f - std::exp(-(float)count / (SmoothSeconds * m_SampleRate));
		m_Amount += (amount - m_Amount) * step;
		if (std::abs(amount - m_Amount) < 1e-4f)
		{
			m_Amount = amount;
		}
		const float gainAfter = GetGain(m_Amount);
		const float follow = 1.0f - std::exp(-TwoPi * std::min(GetCutoff(m_Amount), m_SampleRate * 0.45f) / m_SampleRate);
		const float filtered = std::min(1.0f, m_Amount * 8.0f); // the filter itself comes in with the first bit of wall
		for (uint32_t i = 0; i < count; i++)
		{
			const float gain = gainBefore + (gainAfter - gainBefore) * (float)(i + 1) / (float)count;
			for (uint32_t c = 0; c < m_Channels; c++)
			{
				const size_t at = (size_t)(start + i) * m_Channels + c;
				const float sample = in[at];
				m_Low[0][c] += (sample - m_Low[0][c]) * follow;
				m_Low[1][c] += (m_Low[0][c] - m_Low[1][c]) * follow;
				out[at] = (sample + (m_Low[1][c] - sample) * filtered) * gain;
			}
		}
	}
	for (uint32_t c = 0; c < m_Channels; c++) // (no denormals left in a sound's silent end)
	{
		m_Low[0][c] = std::abs(m_Low[0][c]) < 1e-15f ? 0.0f : m_Low[0][c];
		m_Low[1][c] = std::abs(m_Low[1][c]) < 1e-15f ? 0.0f : m_Low[1][c];
	}
}

// ---- RoomReverb

void RoomReverb::Initialize(uint32_t channels, uint32_t sampleRate)
{
	static const float lengths[LineCount] = { 0.0211f, 0.0263f, 0.0307f, 0.0353f, 0.0401f, 0.0457f, 0.0521f, 0.0593f }; // seconds
	static const float diffusers[2] = { 0.0043f, 0.0071f };
	m_Channels = std::max(channels, 1u);
	m_SampleRate = (float)std::max(sampleRate, 8000u);
	auto initialize = [this](Line& line, float seconds)
	{
		line.Samples.assign((size_t)std::max(1.0f, std::round(seconds * m_SampleRate)), 0.0f);
		line.At = 0;
		line.Low = 0.0f;
	};
	for (int i = 0; i < LineCount; i++)
	{
		initialize(m_Lines[i], lengths[i]);
	}
	for (int i = 0; i < 2; i++)
	{
		initialize(m_Diffusers[i], diffusers[i]);
	}
	m_Damping = 1.0f - std::exp(-TwoPi * std::min(5500.0f, m_SampleRate * 0.45f) / m_SampleRate);
	m_QuietFrames = UINT32_MAX;
}

void RoomReverb::Process(const float* in, float* out, uint32_t frames, float decay, float wet)
{
	decay = std::clamp(decay, 0.1f, 10.0f);
	wet = std::max(wet, 0.0f);
	std::memset(out, 0, (size_t)frames * m_Channels * sizeof(float));

	bool heard = false;
	for (size_t i = 0; in && !heard && i < (size_t)frames * m_Channels; i++)
	{
		heard = std::abs(in[i]) > 1e-6f;
	}
	// Twice the decay after the last sound: 120 dB down, over. Nothing to do until the next one
	const float over = (2.0f * std::max(m_Decay, decay) + 0.1f) * m_SampleRate;
	if (heard)
	{
		m_QuietFrames = 0;
	}
	else if ((float)m_QuietFrames > over)
	{
		if (m_QuietFrames != UINT32_MAX)
		{
			for (Line& line : m_Lines) { std::fill(line.Samples.begin(), line.Samples.end(), 0.0f); line.Low = 0.0f; }
			for (Line& line : m_Diffusers) { std::fill(line.Samples.begin(), line.Samples.end(), 0.0f); }
			m_QuietFrames = UINT32_MAX;
		}
		m_Decay = decay;
		m_Wet = wet;
		return;
	}
	else
	{
		m_QuietFrames += frames;
	}

	constexpr uint32_t BlockFrames = 64;
	for (uint32_t start = 0; start < frames; start += BlockFrames)
	{
		const uint32_t count = std::min(BlockFrames, frames - start);
		const float step = 1.0f - std::exp(-(float)count / (0.15f * m_SampleRate));
		const float wetBefore = m_Wet;
		m_Decay += (decay - m_Decay) * step;
		m_Wet += (wet - m_Wet) * step;
		float gains[LineCount];
		float loss = 0.0f;
		for (int i = 0; i < LineCount; i++)
		{
			// What a trip through the line leaves: 60 dB down after the decay's seconds
			gains[i] = std::pow(10.0f, -3.0f * (float)m_Lines[i].Samples.size() / (m_Decay * m_SampleRate));
			loss += 1.0f - gains[i] * gains[i];
		}
		const float level = std::sqrt(loss / (float)LineCount); // the same energy in all, however long it rings
		for (uint32_t f = 0; f < count; f++)
		{
			const size_t at = (size_t)(start + f) * m_Channels;
			float x = 0.0f;
			if (in)
			{
				x = m_Channels > 1 ? 0.5f * (in[at] + in[at + 1]) : in[at];
			}
			for (Line& diffuser : m_Diffusers)
			{
				float& kept = diffuser.Samples[diffuser.At];
				const float delayed = kept;
				const float through = x - 0.6f * delayed;
				kept = through;
				x = delayed + 0.6f * through;
				diffuser.At = diffuser.At + 1 == diffuser.Samples.size() ? 0 : diffuser.At + 1;
			}

			float s[LineCount];
			for (int i = 0; i < LineCount; i++)
			{
				Line& line = m_Lines[i];
				line.Low += (line.Samples[line.At] - line.Low) * m_Damping;
				s[i] = line.Low * gains[i];
			}
			const float left = s[0] - s[2] + s[4] - s[6], right = s[1] - s[3] + s[5] - s[7];
			// The Hadamard matrix by its butterflies: every line into every other, no energy made or lost
			for (int half = 1; half < LineCount; half *= 2)
			{
				for (int i = 0; i < LineCount; i += 2 * half)
				{
					for (int j = i; j < i + half; j++)
					{
						const float a = s[j], b = s[j + half];
						s[j] = a + b;
						s[j + half] = a - b;
					}
				}
			}
			for (int i = 0; i < LineCount; i++)
			{
				Line& line = m_Lines[i];
				line.Samples[line.At] = s[i] * 0.35355339f + x + 1e-18f; // (the last: no denormals in the tail)
				line.At = line.At + 1 == line.Samples.size() ? 0 : line.At + 1;
			}
			const float amount = level * (wetBefore + (m_Wet - wetBefore) * (float)(f + 1) / (float)count);
			if (m_Channels > 1)
			{
				out[at] = left * amount;
				out[at + 1] = right * amount;
			}
			else
			{
				out[at] = 0.5f * (left + right) * amount;
			}
		}
	}
}

// ---- The nodes

std::unique_ptr<SoundPathNode> SoundPathNode::Create(ma_engine* engine, ma_node* bus, ma_node* reverb)
{
	static ma_node_vtable vtable = { SoundPathNode::Process, nullptr, 1, 2, 0 };
	std::unique_ptr<SoundPathNode> path(new SoundPathNode());
	const ma_uint32 channels = ma_engine_get_channels(engine);
	if (channels > MuffleFilter::MaxChannels)
	{
		return nullptr;
	}
	path->m_Channels = channels;
	path->m_Filter.Initialize(channels, ma_engine_get_sample_rate(engine));
	path->m_Node.Owner = path.get();
	const ma_uint32 inputs[1] = { channels }, outputs[2] = { channels, channels };
	ma_node_config config = ma_node_config_init();
	config.vtable = &vtable;
	config.pInputChannels = inputs;
	config.pOutputChannels = outputs;
	if (ma_node_init(ma_engine_get_node_graph(engine), &config, nullptr, &path->m_Node.Base) != MA_SUCCESS)
	{
		return nullptr;
	}
	path->m_Initialized = true;
	if (ma_node_attach_output_bus(path->GetNode(), 0, bus, 0) != MA_SUCCESS ||
		(reverb && ma_node_attach_output_bus(path->GetNode(), 1, reverb, 0) != MA_SUCCESS))
	{
		return nullptr;
	}
	return path;
}

SoundPathNode::~SoundPathNode()
{
	if (m_Initialized)
	{
		ma_node_uninit(&m_Node.Base, nullptr);
	}
}

void SoundPathNode::Process(ma_node* node, const float** in, ma_uint32* framesIn, float** out, ma_uint32* framesOut)
{
	SoundPathNode& path = *reinterpret_cast<Node*>(node)->Owner;
	const ma_uint32 frames = std::min(*framesIn, *framesOut);
	const float amount = path.m_Amount.load(std::memory_order_relaxed);
	if (!path.m_Started)
	{
		path.m_Started = true;
		path.m_Filter.Snap(amount);
	}
	path.m_Filter.Process(in[0], out[0], frames, amount);
	std::memcpy(out[1], out[0], (size_t)frames * path.m_Channels * sizeof(float));
	*framesIn = *framesOut = frames;
}

std::unique_ptr<RoomReverbNode> RoomReverbNode::Create(ma_engine* engine, ma_node* bus)
{
	// Continuous: an echo goes on after its sounds ended
	static ma_node_vtable vtable = { RoomReverbNode::Process, nullptr, 1, 1, MA_NODE_FLAG_CONTINUOUS_PROCESSING };
	std::unique_ptr<RoomReverbNode> reverb(new RoomReverbNode());
	const ma_uint32 channels = ma_engine_get_channels(engine);
	reverb->m_Reverb.Initialize(channels, ma_engine_get_sample_rate(engine));
	reverb->m_Node.Owner = reverb.get();
	ma_node_config config = ma_node_config_init();
	config.vtable = &vtable;
	config.pInputChannels = &channels;
	config.pOutputChannels = &channels;
	if (ma_node_init(ma_engine_get_node_graph(engine), &config, nullptr, &reverb->m_Node.Base) != MA_SUCCESS)
	{
		return nullptr;
	}
	reverb->m_Initialized = true;
	if (ma_node_attach_output_bus(reverb->GetNode(), 0, bus, 0) != MA_SUCCESS)
	{
		return nullptr;
	}
	return reverb;
}

RoomReverbNode::~RoomReverbNode()
{
	if (m_Initialized)
	{
		ma_node_uninit(&m_Node.Base, nullptr);
	}
}

void RoomReverbNode::Process(ma_node* node, const float** in, ma_uint32* framesIn, float** out, ma_uint32* framesOut)
{
	RoomReverbNode& reverb = *reinterpret_cast<Node*>(node)->Owner;
	const ma_uint32 frames = std::min(*framesIn, *framesOut);
	reverb.m_Reverb.Process(in ? in[0] : nullptr, out[0], frames, reverb.m_Decay.load(std::memory_order_relaxed),
		reverb.m_Wet.load(std::memory_order_relaxed));
	*framesIn = *framesOut = frames;
}
