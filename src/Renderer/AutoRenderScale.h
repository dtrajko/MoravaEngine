#pragma once

#include <cstdint>
#include <vector>


/**
 * The render scale while it is automatic (docs/rendering/RHI_Plan.html, #auto-render-scale): the scene is drawn smaller while
 * the GPU can't keep up with the frame rate wanted, and larger again when it can.
 *
 * Why: a GPU's speed isn't constant. A laptop's or a phone's slows down when it gets hot, some to a tenth (the laptop of
 * 2026-12-31), and a fight costs more than an empty road. The quality level is chosen once, for the GPU's full speed.
 *
 * It looks at the GPU's time for a frame, not at the frame rate: when the processor is what is slow, fewer pixels wouldn't
 * help. Every WindowSeconds the median of the frames' times is compared with the budget (1 / the frame rate wanted):
 *
 * - Over it: down at once, by as many steps as the time says.
 * - Room for the next step for some seconds: up by one step. If the GPU can't hold that step, the next try waits twice as
 *   long (MaxWait at most), so the picture doesn't go back and forth.
 *
 * In steps, not freely: another size makes the scene's images again, and ambient occlusion and reflections gather anew.
 */
class AutoRenderScale
{
public:
	static constexpr float WindowSeconds = 0.5f;
	static constexpr float FirstWait = 3.0f;  // seconds with room before a step up
	static constexpr float MaxWait = 60.0f;

	// Once a frame. gpuMs: the GPU's time of a frame that finished since the last call (0: none). seconds: since the last call.
	// budgetMs: a frame's time at the frame rate wanted. maxScale: the quality level's, where it starts and never goes above.
	// True: the scale changed
	bool Update(float gpuMs, float seconds, float budgetMs, float maxScale);
	float Get() const { return m_Scale; }
	float GetMeasuredMs() const { return m_Measured; } // the median the last change was decided by
	// As at the start: the largest scale, nothing measured
	void Reset(float maxScale);

	// Plays GPUs that are fast, slow, slow for a while or going back and forth. False (and the log says it): it is wrong
	static bool SelfTest();

private:
	void Set(float scale);

	float m_Scale = 1.0f;
	float m_MaxScale = 1.0f;
	std::vector<float> m_Times;    // the window's
	float m_WindowTime = 0.0f;
	float m_Measured = 0.0f;
	uint32_t m_Skip = 0;           // frames that still come from before the last change
	float m_RoomTime = 0.0f;       // how long there has been room for the next step
	float m_Wait = FirstWait;
	float m_SinceRaise = 1.0e6f;   // seconds since the last step up
};
