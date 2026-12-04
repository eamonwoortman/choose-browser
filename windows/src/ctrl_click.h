#pragma once
#include <windows.h>

// Ctrl-click hook (spec 9). Threads, the hook and COM exist only between a successful Enable and Disable.
// Found links are delivered with AppEnqueueLink. On failure returns false and sets *error to the Win32/HRESULT code.
bool CtrlClickEnable(DWORD* error);
void CtrlClickDisable();
bool CtrlClickEnabled();
