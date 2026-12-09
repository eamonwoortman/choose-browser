#pragma once
#include <windows.h>

// Opens the modeless Settings window, or brings the existing one to the front (spec 3.4).
void OpenSettings();
// Repopulates the Rules page after the rule list changed outside it (a no-op when Settings is closed).
void SettingsWindowRulesChanged();
// Refreshes the History page after an entry was added or its result changed (a no-op when Settings is closed).
void HistoryChanged();
// Destroys the window if it exists (used on quit).
void CloseSettingsWindow();
// Lets the window's dialog navigation see a message first. Returns true when it consumed the message.
bool SettingsWindowTranslate(MSG* msg);
