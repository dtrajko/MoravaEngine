#pragma once


/**
 * For runs nobody watches (--background): a failed check of a Debug build (an assert, a vector's subscript out of range) goes
 * to the log with the functions that led to it, and the program ends with exit code 3. Without this, a message window
 * waits for a click, in front of whatever the user does.
 *
 * Windows' Debug builds only: elsewhere a failed check writes to the terminal and ends the program by itself.
 */
namespace FailureLog
{
	void Use();
}
