#pragma once

#include <cstdarg>
#include <cstdio>

#if defined(_WIN32)
	#define SPIKE_EXPORT __declspec(dllexport)
#else
	#define SPIKE_EXPORT __attribute__((visibility("default"), used))
#endif

// Each step prints PASS or FAIL; the page and the server's log show the lines
void SpikeLog(const char* format, ...);
void SpikeCheck(const char* what, bool passed);
int SpikeFailures();
