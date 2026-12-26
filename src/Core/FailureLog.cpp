#include "Core/FailureLog.h"

#if defined(_WIN32) && defined(_DEBUG)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <crtdbg.h>

#include <cstdio>
#include <cstdlib>

#pragma comment(lib, "dbghelp.lib")


static void WriteCallStack()
{
	void* addresses[48];
	const USHORT count = CaptureStackBackTrace(1, 48, addresses, nullptr);
	const HANDLE process = GetCurrentProcess();
	SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
	SymInitialize(process, nullptr, TRUE);
	for (USHORT i = 0; i < count; i++)
	{
		alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + 512] = {};
		SYMBOL_INFO* symbol = (SYMBOL_INFO*)memory;
		symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
		symbol->MaxNameLen = 511;
		const bool named = SymFromAddr(process, (DWORD64)addresses[i], nullptr, symbol);
		IMAGEHLP_LINE64 line = { sizeof(IMAGEHLP_LINE64) };
		DWORD offset = 0;
		const bool placed = SymGetLineFromAddr64(process, (DWORD64)addresses[i], &offset, &line);
		std::fprintf(stderr, "    %s (%s:%lu)\n", named ? symbol->Name : "?", placed ? line.FileName : "?", placed ? line.LineNumber : 0ul);
	}
}

static int OnReport(int type, char* message, int* result)
{
	if (type == _CRT_WARN)
	{
		return FALSE; // (as always)
	}
	std::fprintf(stderr, "FAILED CHECK (--background: no message window): %s\n", message);
	WriteCallStack();
	std::fflush(stderr);
	std::fflush(stdout);
	*result = 0;
	std::_Exit(3);
}

void FailureLog::Use()
{
	_CrtSetReportHook(OnReport);
}

#else

void FailureLog::Use()
{
}

#endif
