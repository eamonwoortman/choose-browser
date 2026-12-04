#pragma once
#include <windows.h>

#include <optional>
#include <string>

#include "ipc.h"
#include "settings.h"

struct AppOptions {
    bool background = false;
    bool resident = true;  // false: a one-shot that handles one link and exits
};

// Source and host of the most recent link, kept in memory only (spec 8.3 "Last link").
struct LastLink {
    std::wstring host;
    std::wstring exe;
    std::wstring title;
    bool valid = false;
};

// Creates the windows, loads settings and, for a resident instance, applies first-run or refresh registration.
bool AppInit(HINSTANCE instance, const AppOptions& options);
// Queues a link for the 3.2 flow. pt is the picker position; the cursor position at delivery is used when empty.
void AppEnqueueLink(IpcMessage message, std::optional<POINT> pt = std::nullopt);
// Message loop. A one-shot returns once its queue has drained.
int AppRun();
void AppShutdown();
void AppQuit();

HWND AppWindow();
const std::wstring& AppExePath();
const std::wstring& AppSettingsPath();
Settings& AppSettings();
bool AppSaveSettings();
const LoadResult& AppLoadResult();
const LastLink& AppLastLink();
bool AppIsFirstRun();

// Turns the Ctrl-click hook on or off and saves the setting. When the hook cannot be installed an error box is
// shown, the setting stays off and false is returned.
bool AppSetCtrlClick(bool enabled);

void AppShowMessage(const wchar_t* title, const wchar_t* text, UINT icon = MB_ICONWARNING);

