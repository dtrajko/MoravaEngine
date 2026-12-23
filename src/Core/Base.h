/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "Core/CommonValues.h"

#include <memory>


// __VA_ARGS__ expansion to get past MSVC "bug"
#define MORAVA_EXPAND_VARGS(x) x

#define BIT(x) (1 << x)

#define APP_BIND_EVENT_FN(x) std::bind(&Application::x, this, std::placeholders::_1)
#define MORAVA_BIND_EVENT_FN(fn) std::bind(&fn, this, std::placeholders::_1)

using byte = uint8_t;
