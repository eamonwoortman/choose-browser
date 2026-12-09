#pragma once
#include <windows.h>

// Dark popup menus via undocumented uxtheme ordinals 135/136; guarded by OS build and GetProcAddress, light on failure.
void EnableDarkMenus();
bool IsAppDarkMode();
// Follows the system app theme; no-op where the attribute is unsupported.
void ApplyDarkTitleBar(HWND hwnd);

// Colors of the self-drawn picker and popup.
struct Palette {
    COLORREF back, hover, text, dim, separator;
};
Palette PaletteFor(bool dark);
// Scales a length given for 16 px small icons to the current small-icon size.
int Scaled(int px);
