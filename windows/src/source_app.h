#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "launch_kind.h"
#include "rules.h"

// Source of a default-browser launch: the live parent process and its foreground or first titled window, else
// the CLAUDE_PID process when it is a live, older claude.exe. Does not close s.parent.
SourceContext SourceFromLaunch(const LaunchSignals& s);

// Source taken from a window (copied link, Ctrl-click). Uses the root window; the taskbar and our own
// windows yield an unknown source.
SourceContext SourceFromWindow(HWND hwnd);

// Sorted, de-duplicated exe names of processes that own a visible titled top-level window.
std::vector<std::wstring> RunningAppExeNames();
