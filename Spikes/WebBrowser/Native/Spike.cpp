#include "Spike.h"

static int s_Failures = 0;

void SpikeLog(const char* format, ...)
{
	char line[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	printf("%s\n", line);
	fflush(stdout);
}

void SpikeCheck(const char* what, bool passed)
{
	SpikeLog("%s %s", passed ? "PASS" : "FAIL", what);
	if (!passed) s_Failures++;
}

int SpikeFailures() { return s_Failures; }
