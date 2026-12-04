#pragma once
#include <windows.h>

// Dark popup menus via undocumented uxtheme ordinals 135/136; guarded by OS build and GetProcAddress, light on failure.
void EnableDarkMenus();
bool IsAppDarkMode();
// Follows the system app theme; no-op where the attribute is unsupported.
void ApplyDarkTitleBar(HWND hwnd);
