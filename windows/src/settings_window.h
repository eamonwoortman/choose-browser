#pragma once
#include <windows.h>

// Opens the modeless Settings window, or brings the existing one to the front (spec 3.4).
void OpenSettings();
// Destroys the window if it exists (used on quit).
void CloseSettingsWindow();
// Lets the window's dialog navigation see a message first. Returns true when it consumed the message.
bool SettingsWindowTranslate(MSG* msg);
