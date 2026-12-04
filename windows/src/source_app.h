#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "rules.h"

// Source of a default-browser launch: our parent process and its foreground or first titled window.
SourceContext SourceFromParentProcess();

// Source taken from a window (copied link, Ctrl-click). Uses the root window; the taskbar and our own
// windows yield an unknown source.
SourceContext SourceFromWindow(HWND hwnd);

// Sorted, de-duplicated exe names of processes that own a visible titled top-level window.
std::vector<std::wstring> RunningAppExeNames();
