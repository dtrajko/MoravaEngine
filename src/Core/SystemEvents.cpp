#include "SystemEvents.h"

#include <thread>
#include <utility>


namespace SystemEvents
{
	static std::function<void()> s_Answer;
	static std::thread::id s_Thread;

	void SetAnswer(std::function<void()> answer)
	{
		s_Answer = std::move(answer);
		s_Thread = std::this_thread::get_id();
	}

	void Answer()
	{
		if (s_Answer && std::this_thread::get_id() == s_Thread)
		{
			s_Answer();
		}
	}
}
