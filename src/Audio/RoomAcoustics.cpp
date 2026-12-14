#include "RoomAcoustics.h"

#include "AcousticNodes.h"

#include "Core/Log.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>


namespace RoomAcoustics
{
	static constexpr float NearListener = 1.2f;   // meters: the listener's own sounds are never behind a wall
	static constexpr float SourceMargin = 0.12f;  // meters: a sound on a wall (a bullet's hit, a card reader) isn't in it
	static constexpr float OneWall = 0.6f;
	static constexpr float ProbeDistance = 40.0f; // meters: no wall within it, open that way

	static float SmoothStep(float from, float to, float x)
	{
		const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
		return t * t * (3.0f - 2.0f * t);
	}

	// Nothing between two points
	static bool IsClear(const Ray& ray, const glm::vec3& from, const glm::vec3& to, float margin)
	{
		const glm::vec3 way = to - from;
		const float length = glm::length(way);
		float distance;
		return length <= margin + 1e-3f || !ray(from, way / length, length - margin, distance);
	}

	float MeasureMuffling(const Ray& ray, const glm::vec3& listener, const glm::vec3& source)
	{
		const glm::vec3 way = source - listener;
		const float length = glm::length(way);
		if (length < NearListener)
		{
			return 0.0f;
		}
		const glm::vec3 forward = way / length;
		float first;
		if (!ray(listener, forward, length - SourceMargin, first))
		{
			return 0.0f;
		}

		// How much is in the way: from the first wall's near side to the last one's far side
		const glm::vec3 from = source - forward * SourceMargin;
		float last;
		const float behind = ray(from, -forward, length - SourceMargin, last) ? last + SourceMargin : 0.0f;
		const float between = std::max(0.0f, length - first - behind);
		const float direct = OneWall + (1.0f - OneWall) * SmoothStep(0.6f, 4.0f, between);

		// The ways round it: to a point beside the source it reaches freely, and from a point beside the listener
		glm::vec3 side = glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f));
		side = glm::length(side) > 1e-3f ? glm::normalize(side) : glm::vec3(1.0f, 0.0f, 0.0f);
		const glm::vec3 up = glm::cross(side, forward);
		const glm::vec3 offsets[] = { side * 1.2f, side * -1.2f, up * 1.2f, side * 3.0f, side * -3.0f };
		int open = 0;
		for (const glm::vec3& offset : offsets)
		{
			if (IsClear(ray, listener, from + offset, 0.0f) && IsClear(ray, from, from + offset, 0.0f))
			{
				open++;
			}
			if (open < 2 && IsClear(ray, listener, listener + offset, 0.0f) && IsClear(ray, listener + offset, source, SourceMargin))
			{
				open++;
			}
			if (open >= 2)
			{
				break;
			}
		}
		return direct * (open == 0 ? 1.0f : open == 1 ? 0.6f : 0.35f);
	}

	void RoomProbe::Update(const Ray& ray, const glm::vec3& position, int rays)
	{
		// The directions evenly round a sphere (a Fibonacci spiral), taken in steps of 13 so a few in a row look all round
		auto direction = [](int i)
		{
			const float y = 1.0f - 2.0f * ((float)i + 0.5f) / (float)DirectionCount;
			const float r = std::sqrt(std::max(0.0f, 1.0f - y * y)), turn = 2.39996323f * (float)i;
			return glm::vec3(r * std::cos(turn), y, r * std::sin(turn));
		};
		for (int n = 0; n < std::min(rays, (int)DirectionCount); n++)
		{
			const int i = (m_Next * 13) % DirectionCount;
			m_Next = (m_Next + 1) % DirectionCount;
			float distance;
			m_Distances[i] = ray(position, direction(i), ProbeDistance, distance) ? distance : -1.0f;
		}

		int up = 0, upHits = 0, sides = 0, sideHits = 0, hits = 0;
		float sum = 0.0f;
		for (int i = 0; i < DirectionCount; i++)
		{
			const bool hit = m_Distances[i] >= 0.0f;
			const float y = direction(i).y;
			if (y > 0.5f) { up++; upHits += hit; }
			else if (y > -0.2f) { sides++; sideHits += hit; }
			if (hit) { hits++; sum += m_Distances[i]; }
		}
		// Both: a yard between walls has no roof, a canopy no walls
		const float closed = ((float)upHits / (float)up) * ((float)sideHits / (float)sides);
		m_Room.Enclosure = SmoothStep(0.3f, 0.9f, closed);
		m_Room.Size = hits > 0 ? sum / (float)hits : 0.0f;
		// Sabine: 0.161 V / (S a). A room's mean way between its walls is 4 V / S, about 4/3 of the way from its middle to
		// them; with a = 0.18 (concrete with furniture and people) about 0.3 seconds a meter
		m_Room.DecaySeconds = std::clamp(0.3f * m_Room.Size, 0.25f, 3.0f);
	}

	bool SelfTest()
	{
		auto fail = [](const char* what)
		{
			Log::GetLogger()->error("Room acoustics self-test failed: {0}", what);
			return false;
		};

		struct Box { glm::vec3 Min, Max; };
		auto cast = [](const std::vector<Box>& boxes) -> Ray
		{
			return [boxes](const glm::vec3& origin, const glm::vec3& direction, float maxDistance, float& distance)
			{
				distance = std::numeric_limits<float>::max();
				for (const Box& box : boxes)
				{
					float from = 0.0f, to = maxDistance;
					for (int a = 0; a < 3 && from <= to; a++)
					{
						if (std::abs(direction[a]) < 1e-7f)
						{
							to = origin[a] < box.Min[a] || origin[a] > box.Max[a] ? -1.0f : to;
							continue;
						}
						const float p = (box.Min[a] - origin[a]) / direction[a], q = (box.Max[a] - origin[a]) / direction[a];
						from = std::max(from, std::min(p, q));
						to = std::min(to, std::max(p, q));
					}
					if (from <= to)
					{
						distance = std::min(distance, from);
					}
				}
				return distance <= maxDistance;
			};
		};

		// Walls across the way (x = 0), 20 m wide and high
		const glm::vec3 listener(-3.0f, 1.6f, 0.0f), source(3.0f, 1.2f, 0.0f);
		const Box wall = { { -0.1f, -10.0f, -10.0f }, { 0.1f, 10.0f, 10.0f } };
		const Box second = { { 1.9f, -10.0f, -10.0f }, { 2.1f, 10.0f, 10.0f } };
		const Box wallLeft = { { -0.1f, -10.0f, -10.0f }, { 0.1f, 10.0f, -0.5f } };
		const Box wallRight = { { -0.1f, -10.0f, 0.5f }, { 0.1f, 10.0f, 10.0f } };
		const Box corner = { { -0.1f, -10.0f, -10.0f }, { 0.1f, 10.0f, 0.4f } };
		const float open = MeasureMuffling(cast({}), listener, source);
		const float one = MeasureMuffling(cast({ wall }), listener, source);
		const float two = MeasureMuffling(cast({ wall, second }), listener, source);
		const float door = MeasureMuffling(cast({ wallLeft, wallRight }), listener, source);
		const float beside = MeasureMuffling(cast({ corner }), listener, source);
		if (open != 0.0f || door != 0.0f)
		{
			return fail("a sound in sight (in the open, through an open door) is muffled");
		}
		if (std::abs(one - OneWall) > 0.01f || two <= one + 0.02f || beside <= 0.05f || beside >= one - 0.1f)
		{
			return fail("a wall, two walls and a corner don't muffle as they should");
		}
		if (MeasureMuffling(cast({ wall }), listener, glm::vec3(-0.1f, 1.2f, 0.0f)) != 0.0f ||
			MeasureMuffling(cast({ wall }), listener, glm::vec3(0.1f, 1.2f, 0.0f)) <= 0.0f)
		{
			return fail("a sound on a wall: clear on its side of it, muffled on the other");
		}

		// A room of 4 x 3 x 4 m, a hall of 24 x 8 x 16 m, the hall's walls without its roof, and the open ground
		auto room = [](const glm::vec3& half, bool roof)
		{
			const float t = 0.2f;
			std::vector<Box> boxes = { { { -half.x - t, -t, -half.z - t }, { half.x + t, 0.0f, half.z + t } } };
			const float top = 2.0f * half.y;
			boxes.push_back({ { -half.x - t, 0.0f, -half.z - t }, { -half.x, top, half.z + t } });
			boxes.push_back({ { half.x, 0.0f, -half.z - t }, { half.x + t, top, half.z + t } });
			boxes.push_back({ { -half.x, 0.0f, -half.z - t }, { half.x, top, -half.z } });
			boxes.push_back({ { -half.x, 0.0f, half.z }, { half.x, top, half.z + t } });
			if (roof)
			{
				boxes.push_back({ { -half.x - t, top, -half.z - t }, { half.x + t, top + t, half.z + t } });
			}
			return boxes;
		};
		const glm::vec3 head(0.3f, 1.6f, 0.2f);
		RoomProbe office, hall, yard, ground;
		office.Measure(cast(room({ 2.0f, 1.5f, 2.0f }, true)), head);
		hall.Measure(cast(room({ 12.0f, 4.0f, 8.0f }, true)), head);
		yard.Measure(cast(room({ 12.0f, 4.0f, 8.0f }, false)), head);
		ground.Measure(cast({ { { -500.0f, -1.0f, -500.0f }, { 500.0f, 0.0f, 500.0f } } }), head);
		if (office.GetRoom().Enclosure < 0.99f || hall.GetRoom().Enclosure < 0.99f || yard.GetRoom().Enclosure > 0.1f ||
			ground.GetRoom().Enclosure > 0.0f)
		{
			return fail("rooms, a yard and the open ground aren't told apart");
		}
		if (office.GetRoom().DecaySeconds > 0.8f || hall.GetRoom().DecaySeconds < 2.0f * office.GetRoom().DecaySeconds)
		{
			return fail("a hall doesn't echo longer than an office");
		}

		// The filter: untouched samples in the open; behind a wall a high tone much quieter than a low one
		static constexpr uint32_t Rate = 48000;
		auto muffled = [](float frequency, float amount)
		{
			MuffleFilter filter;
			filter.Initialize(1, Rate);
			filter.Snap(amount);
			std::vector<float> in(Rate / 4), out(Rate / 4);
			for (size_t i = 0; i < in.size(); i++)
			{
				in[i] = std::sin(6.2831853f * frequency * (float)i / (float)Rate);
			}
			filter.Process(in.data(), out.data(), (uint32_t)in.size(), amount);
			if (amount == 0.0f && in != out)
			{
				return -1.0f;
			}
			float peak = 0.0f;
			for (size_t i = out.size() / 2; i < out.size(); i++)
			{
				peak = std::max(peak, std::abs(out[i]));
			}
			return peak;
		};
		if (muffled(1000.0f, 0.0f) < 0.0f)
		{
			return fail("a sound with nothing in its way isn't left as it is");
		}
		const float low = muffled(150.0f, OneWall), high = muffled(6000.0f, OneWall);
		if (low < 0.3f || low > 0.42f || high > 0.2f * low)
		{
			return fail("the filter behind a wall");
		}

		// The echo of one click: 60 dB down about when it should be, as loud in all when it is short, over in the end
		auto echo = [](float decay, float& energy, float& measured, bool& over)
		{
			RoomReverb reverb;
			reverb.Initialize(2, Rate);
			reverb.Snap(decay, 1.0f);
			const uint32_t frames = (uint32_t)(Rate * (decay * 2.0f + 1.0f)), block = 480;
			std::vector<float> in(block * 2, 0.0f), out(block * 2), power;
			in[0] = in[1] = 1.0f;
			energy = 0.0f;
			for (uint32_t at = 0; at < frames; at += block)
			{
				reverb.Process(in.data(), out.data(), block, decay, 1.0f);
				in[0] = in[1] = 0.0f;
				float sum = 0.0f;
				for (float sample : out)
				{
					sum += sample * sample;
				}
				power.push_back(sum);
				energy += sum;
			}
			// Schroeder: the energy still to come, from 5 dB down to 25 dB down, times three
			float left = energy;
			size_t from = 0, to = 0;
			for (size_t i = 0; i < power.size(); i++)
			{
				if (left > energy * 0.3162f) { from = i; }
				if (left > energy * 0.003162f) { to = i; }
				left -= power[i];
			}
			measured = 3.0f * (float)(to - from) * (float)block / (float)Rate;
			reverb.Process(in.data(), out.data(), block, decay, 1.0f);
			over = std::all_of(out.begin(), out.end(), [](float sample) { return sample == 0.0f; });
		};
		float shortEnergy, longEnergy, shortDecay, longDecay;
		bool shortOver, longOver;
		echo(0.5f, shortEnergy, shortDecay, shortOver);
		echo(2.0f, longEnergy, longDecay, longOver);
		if (!(shortDecay > 0.3f && shortDecay < 0.65f && longDecay > 1.0f && longDecay < 2.4f))
		{
			return fail("the echo's length");
		}
		if (!(longEnergy > 0.4f * shortEnergy && longEnergy < 2.5f * shortEnergy) || !shortOver || !longOver)
		{
			return fail("the echo's loudness, or its end");
		}

		Log::GetLogger()->info("Room acoustics self-test passed (an office echoes {0:.2f} s, a hall {1:.2f} s; a click's echo energy {2:.2f})",
			office.GetRoom().DecaySeconds, hall.GetRoom().DecaySeconds, shortEnergy);
		return true;
	}
}
