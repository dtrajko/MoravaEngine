#pragma once

#include <glm/glm.hpp>

#include <functional>


/**
 * How a place sounds, measured with rays (docs/engine/Game_Engine_Runtime_Guide.html, 5.4; the shooter's E9): the room round
 * the listener (nothing placed by hand: its size and whether it has walls and a roof), and what is between the listener and
 * a sound. The rays are the caller's (SceneAudio: the physics' walls, floors and doors, not the characters).
 */
namespace RoomAcoustics
{
	// A ray from origin along direction (length 1), maxDistance meters: true when it hits, how far
	using Ray = std::function<bool(const glm::vec3& origin, const glm::vec3& direction, float maxDistance, float& distance)>;

	// What is in the way of a sound: 0 nothing, about 0.6 a wall, up to 1 several walls or a thick one. Less when the sound
	// gets round it (an open door, a corner): the ways to points beside the source and beside the listener are tried too
	float MeasureMuffling(const Ray& ray, const glm::vec3& listener, const glm::vec3& source);

	struct Room
	{
		float Enclosure = 0.0f;    // 0 outdoors to 1 a closed room: walls all round and a roof
		float Size = 0.0f;         // meters: the mean way to its walls, floor and roof
		float DecaySeconds = 0.0f; // the echo's time to 60 dB down (Sabine's: longer in a larger room)
	};

	// The room round a point, a few rays at a time: Update casts some of its directions and takes the last answers of the
	// others. Measure: all of them at once (the first time, and after a jump elsewhere)
	class RoomProbe
	{
	public:
		static constexpr int DirectionCount = 32;
		void Measure(const Ray& ray, const glm::vec3& position) { Update(ray, position, DirectionCount); }
		void Update(const Ray& ray, const glm::vec3& position, int rays);
		const Room& GetRoom() const { return m_Room; }

	private:
		float m_Distances[DirectionCount] = {}; // negative: no hit
		int m_Next = 0;
		Room m_Room;
	};

	// Checks the two with a room and walls made in code, and the filter and the echo (AcousticNodes.h) on samples. Logs
	// "Room acoustics self-test failed: ..." or that it passed
	bool SelfTest();
}
