#pragma once
#include <windows.h>

#include <optional>
#include <string>

#include "ipc.h"
#include "link_history.h"
#include "settings.h"

struct AppOptions {
    bool background = false;
    bool resident = true;  // false: a one-shot that handles one link and exits
    bool automaticLink = false;  // the launch carries an automatic link: nothing may take focus
};

// Creates the windows, loads settings and, for a resident instance, applies first-run or refresh registration.
bool AppInit(HINSTANCE instance, const AppOptions& options);
// Queues a link for the 3.2 flow. pt is the picker position; the cursor position at delivery is used when empty.
void AppEnqueueLink(IpcMessage message, std::optional<POINT> pt = std::nullopt);
// Message loop. A one-shot returns once no link is queued, waiting in a popup or being resolved.
int AppRun();
void AppShutdown();
void AppQuit();

HWND AppWindow();
const std::wstring& AppExePath();
const std::wstring& AppSettingsPath();
Settings& AppSettings();
bool AppSaveSettings();
const LoadResult& AppLoadResult();
const LinkHistory& AppHistory();
bool AppIsFirstRun();

// Only one popup menu tracks at a time. AppBeginMenu returns false when one already is; the caller then skips its
// menu. AppEndMenu releases it and lets links that arrived meanwhile be handled.
bool AppBeginMenu();
void AppEndMenu();

// Turns the Ctrl-click hook on or off and saves the setting. When the hook cannot be installed the setting stays off,
// false is returned and, when report is set, an error box is shown.
bool AppSetCtrlClick(bool enabled, bool report = true);

void AppShowMessage(const wchar_t* title, const wchar_t* text, UINT icon = MB_ICONWARNING);

