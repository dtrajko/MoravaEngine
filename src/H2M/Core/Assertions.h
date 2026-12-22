/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Core/Log.h"
#include "H2M/Core/Base.h"

#include <signal.h>


#ifdef HZ_PLATFORM_WINDOWS
#define MORAVA_DEBUGBREAK __debugbreak()
#else
#define MORAVA_DEBUGBREAK raise(SIGTRAP)
#endif

#ifdef HZ_DEBUG
	#define MORAVA_ENABLE_ASSERTS
#endif

#ifdef MORAVA_ENABLE_ASSERTS
	#define MORAVA_ASSERT_NO_MESSAGE(condition) { if(!(condition)) { LOG_ERROR("Assertion Failed"); MORAVA_DEBUGBREAK; } } // __debugbreak() not supported by GCC
	#define MORAVA_ASSERT_MESSAGE(condition, ...) { if(!(condition)) { LOG_ERROR("Assertion Failed: {0}", __VA_ARGS__); MORAVA_DEBUGBREAK; } } // __debugbreak() not supported by GCC

	#define MORAVA_ASSERT_RESOLVE(arg1, arg2, macro, ...) macro
	#define MORAVA_GET_ASSERT_MACRO(...) MORAVA_EXPAND_VARGS(MORAVA_ASSERT_RESOLVE(__VA_ARGS__, MORAVA_ASSERT_MESSAGE, MORAVA_ASSERT_NO_MESSAGE))

	#define MORAVA_ASSERT(...) MORAVA_EXPAND_VARGS( MORAVA_GET_ASSERT_MACRO(__VA_ARGS__)(__VA_ARGS__) )
	#define MORAVA_CORE_ASSERT(...) MORAVA_EXPAND_VARGS( MORAVA_GET_ASSERT_MACRO(__VA_ARGS__)(__VA_ARGS__) )
#else
	#define MORAVA_ASSERT(...)
	#define MORAVA_CORE_ASSERT(...)
#endif

#ifdef MORAVA_ENABLE_VERIFY
#define MORAVA_VERIFY_NO_MESSAGE(condition) { if(!(condition)) { LOG_ERROR("Verify Failed"); MORAVA_DEBUGBREAK; } }
#define MORAVA_VERIFY_MESSAGE(condition, ...) { if(!(condition)) { LOG_ERROR("Verify Failed: {0}", __VA_ARGS__); MORAVA_DEBUGBREAK; } }

#define MORAVA_VERIFY_RESOLVE(arg1, arg2, macro, ...) macro
#define MORAVA_GET_VERIFY_MACRO(...) MORAVA_EXPAND_VARGS(MORAVA_VERIFY_RESOLVE(__VA_ARGS__, MORAVA_VERIFY_MESSAGE, MORAVA_VERIFY_NO_MESSAGE))

#define MORAVA_VERIFY(...) MORAVA_EXPAND_VARGS( MORAVA_GET_VERIFY_MACRO(__VA_ARGS__)(__VA_ARGS__) )
#define MORAVA_CORE_VERIFY(...) MORAVA_EXPAND_VARGS( MORAVA_GET_VERIFY_MACRO(__VA_ARGS__)(__VA_ARGS__) )
#else
#define MORAVA_VERIFY(...)
#define MORAVA_CORE_VERIFY(...)
#endif
