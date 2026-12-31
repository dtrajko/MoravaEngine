#pragma once

#include <string>


// The system's own message window, for what has to be said when the program can't draw any more (it can't start, it crashed,
// the GPU is lost). It waits until it is closed. Windows: a message box; macOS: an alert; Linux: zenity or kdialog where the
// desktop has one, else nothing is shown (the log has the text). All text is UTF-8
namespace MessageDialog
{
	void ShowError(const std::string& title, const std::string& message);

	// A question with two buttons. True: yes; false: no, closed, or nothing could be shown
	bool Ask(const std::string& title, const std::string& message);
}
