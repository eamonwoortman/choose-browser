#pragma once
#include <windows.h>

// Tray icon owned by the hidden top-level window (message-only windows don't receive TaskbarCreated).
bool TrayAdd(HWND owner);
void TrayRemove();
// Handles the tray callback and the TaskbarCreated message. Returns true when the message was consumed.
bool TrayHandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT* result);
// The copied-link command (spec 3.5). foreground is the window to take the source context from.
void TrayChooseCopiedLink(HWND foreground);
