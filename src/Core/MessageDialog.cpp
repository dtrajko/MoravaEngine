#include "MessageDialog.h"

#if defined(_WIN32)
#include <windows.h>
#elif defined(__ANDROID__)
#include "Platform/Android/AndroidApp.h"
#else
#include "Process.h"
#endif


namespace MessageDialog
{
#if defined(_WIN32)
	static int Show(const std::string& title, const std::string& message, UINT type)
	{
		const auto toWide = [](const std::string& text)
		{
			std::wstring wide(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), (int)wide.size());
			return wide;
		};
		// A window in full screen would stay in front of the message. Async: the window's thread may be the one that crashed
		DWORD process = 0;
		HWND foreground = GetForegroundWindow();
		GetWindowThreadProcessId(foreground, &process);
		if (foreground && process == GetCurrentProcessId())
		{
			ShowWindowAsync(foreground, SW_HIDE);
		}
		return MessageBoxW(nullptr, toWide(message).c_str(), toWide(title).c_str(), type | MB_TOPMOST | MB_SETFOREGROUND);
	}

	void ShowError(const std::string& title, const std::string& message)
	{
		Show(title, message, MB_OK | MB_ICONERROR);
	}

	bool Ask(const std::string& title, const std::string& message)
	{
		return Show(title, message, MB_YESNO | MB_ICONERROR) == IDYES;
	}
#elif defined(__APPLE__)
	// The texts go in as arguments of the script: nothing in them can be read as AppleScript
	void ShowError(const std::string& title, const std::string& message)
	{
		std::string error;
		Process::Run("/usr/bin/osascript", { "-e", "on run {title, message}", "-e", "display alert title message message as critical", "-e", "end run", title, message },
			std::string(), [](const std::string&) {}, error);
	}

	bool Ask(const std::string& title, const std::string& message)
	{
		std::string error;
		bool yes = false;
		Process::Run("/usr/bin/osascript", { "-e", "on run {title, message}", "-e",
			"display alert title message message as critical buttons {\"No\", \"Yes\"} default button \"Yes\"", "-e", "end run", title, message },
			std::string(), [&](const std::string& line) { yes |= line.find("button returned:Yes") != std::string::npos; }, error);
		return yes;
	}
#elif defined(__ANDROID__)
	void ShowError(const std::string& title, const std::string& message)
	{
		AndroidApp::ShowMessage(title, message, false);
	}

	bool Ask(const std::string& title, const std::string& message)
	{
		return AndroidApp::ShowMessage(title, message, true);
	}
#else
	// Linux has no message window of its own: what the desktop brings
	void ShowError(const std::string& title, const std::string& message)
	{
		std::string error;
		const auto ignore = [](const std::string&) {};
		std::string program = Process::FindOnPath("zenity");
		if (!program.empty())
		{
			Process::Run(program, { "--error", "--no-markup", "--title", title, "--text", message }, std::string(), ignore, error);
		}
		else if (!(program = Process::FindOnPath("kdialog")).empty())
		{
			Process::Run(program, { "--title", title, "--error", message }, std::string(), ignore, error);
		}
	}

	bool Ask(const std::string& title, const std::string& message)
	{
		std::string error;
		const auto ignore = [](const std::string&) {};
		std::string program = Process::FindOnPath("zenity");
		if (!program.empty())
		{
			return Process::Run(program, { "--question", "--no-markup", "--title", title, "--text", message }, std::string(), ignore, error) == 0;
		}
		if (!(program = Process::FindOnPath("kdialog")).empty())
		{
			return Process::Run(program, { "--title", title, "--yesno", message }, std::string(), ignore, error) == 0;
		}
		return false;
	}
#endif
}
