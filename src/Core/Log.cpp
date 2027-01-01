#include "Core/Log.h"

#if defined(__ANDROID__)
#include "spdlog/sinks/android_sink.h"
#else
#include "spdlog/sinks/stdout_color_sinks.h"
#endif


std::shared_ptr<spdlog::logger>& Log::s_CoreLogger = *new std::shared_ptr<spdlog::logger>();
std::shared_ptr<spdlog::logger>& Log::s_ClientLogger = *new std::shared_ptr<spdlog::logger>();

void Log::Init()
{
#if defined(__ANDROID__)
	// The system's log (adb logcat -s Morava), which has the time and the level itself
	const auto sink = std::make_shared<spdlog::sinks::android_sink_mt>("Morava");
	sink->set_pattern("%n: %v");
	s_CoreLogger = std::make_shared<spdlog::logger>("MORAVA_CORE", sink);
	s_ClientLogger = std::make_shared<spdlog::logger>("MORAVA", sink);
	spdlog::register_logger(s_CoreLogger); // (spdlog::flush_every reaches them)
	spdlog::register_logger(s_ClientLogger);
#else
	spdlog::set_pattern("%^[%T] %n: %v%$");
	s_CoreLogger = spdlog::stdout_color_mt("MORAVA_CORE");
	s_ClientLogger = spdlog::stdout_color_mt("MORAVA");
#endif
	s_CoreLogger->set_level(spdlog::level::trace);
	s_ClientLogger->set_level(spdlog::level::trace);
}

void Log::AddSink(const spdlog::sink_ptr& sink)
{
	s_CoreLogger->sinks().push_back(sink);
	s_ClientLogger->sinks().push_back(sink);
}
