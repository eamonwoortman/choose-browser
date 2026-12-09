#include "tray.h"

#include <windowsx.h>
#include <shellapi.h>
#include <shlwapi.h>

#include <optional>
#include <string>

#include "app.h"
#include "resource.h"
#include "settings_window.h"
#include "source_app.h"
#include "theme.h"
#include "url.h"

namespace {

constexpr UINT WM_APP_TRAY = WM_APP + 2;
constexpr UINT kCmdInfo = 1;
constexpr UINT kCmdSettings = 2;
constexpr UINT kCmdCopiedLink = 3;
constexpr UINT kCmdQuit = 4;

HWND g_owner = nullptr;
UINT g_taskbarCreated = 0;
bool g_added = false;
bool g_balloonShown = false;

NOTIFYICONDATAW BaseData()
{
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_owner;
    nid.uID = 1;
    return nid;
}

bool AddIcon()
{
    NOTIFYICONDATAW nid = BaseData();
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                              GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    lstrcpynW(nid.szTip, L"Choose Browser", ARRAYSIZE(nid.szTip));
    g_added = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    if (nid.hIcon) DestroyIcon(nid.hIcon);
    if (!g_added) return false;
    nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid);
    return true;
}

void ShowCorruptBalloon()
{
    const LoadResult& load = AppLoadResult();
    if (g_balloonShown || !load.corrupt) return;
    g_balloonShown = true;
    std::wstring text = std::wstring(L"Settings were reset; the old file was kept as ") +
                        PathFindFileNameW(load.backupPath.c_str());

    NOTIFYICONDATAW nid = BaseData();
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_WARNING;
    lstrcpynW(nid.szInfoTitle, L"Choose Browser", ARRAYSIZE(nid.szInfoTitle));
    lstrcpynW(nid.szInfo, text.c_str(), ARRAYSIZE(nid.szInfo));
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

std::optional<std::wstring> ReadClipboardText(HWND owner)
{
    if (!OpenClipboard(owner)) return std::nullopt;
    std::optional<std::wstring> text;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            const size_t maxChars = GlobalSize(h) / sizeof(wchar_t);
            size_t n = 0;
            while (n < maxChars && p[n]) ++n;
            text.emplace(p, n);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return text;
}

// The copied-link command (spec 3.5). source is the window that was foreground when the tray message arrived.
void ChooseForCopiedLink(HWND foreground)
{
    auto text = ReadClipboardText(AppWindow());
    if (!text || !ParseWebUrl(*text)) {
        AppShowMessage(L"Copy a web link first", L"Copy an HTTP or HTTPS link and try again.", MB_ICONINFORMATION);
        return;
    }
    SourceContext source = SourceFromWindow(foreground);
    IpcMessage m;
    m.command = IpcCommand::Open;
    m.flags = 0;
    m.url = std::move(*text);
    m.sourceExe = std::move(source.exe);
    m.sourceTitle = std::move(source.title);
    POINT pt{};
    GetCursorPos(&pt);
    AppEnqueueLink(std::move(m), pt);
}

void ShowMenu(HWND hwnd, POINT pt, HWND foreground)
{
    if (!AppBeginMenu()) return;
    EnableDarkMenus();
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        AppEndMenu();
        return;
    }
    const bool ctrl = AppSettings().ctrlClick;
    AppendMenuW(menu, ctrl ? (MF_STRING | MF_GRAYED) : MF_STRING, kCmdInfo,
                ctrl ? L"Ctrl-click a link to choose its browser" : L"Enable Ctrl-Click\u2026");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdSettings, L"Settings\u2026");
    AppendMenuW(menu, MF_STRING, kCmdCopiedLink, L"Choose Browser for Copied Link\u2026");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdQuit, L"Quit Choose Browser");

    SetForegroundWindow(hwnd);
    const UINT cmd = static_cast<UINT>(TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x,
                                                        pt.y, hwnd, nullptr));
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    AppEndMenu();

    switch (cmd) {
    case kCmdInfo:
    case kCmdSettings: OpenSettings(); break;
    case kCmdCopiedLink: ChooseForCopiedLink(foreground); break;
    case kCmdQuit: AppQuit(); break;
    }
}

}  // namespace

void TrayChooseCopiedLink(HWND foreground) { ChooseForCopiedLink(foreground); }

bool TrayAdd(HWND owner)
{
    g_owner = owner;
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    if (!AddIcon()) return false;
    ShowCorruptBalloon();
    return true;
}

void TrayRemove()
{
    if (!g_added) return;
    NOTIFYICONDATAW nid = BaseData();
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g_added = false;
}

bool TrayHandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT* result)
{
    if (hwnd != g_owner) return false;
    *result = 0;
    if (g_taskbarCreated && msg == g_taskbarCreated) {
        AddIcon();
        return true;
    }
    if (msg != WM_APP_TRAY) return false;

    switch (LOWORD(lParam)) {
    case NIN_SELECT:
    case NIN_KEYSELECT: OpenSettings(); break;
    case WM_CONTEXTMENU: {
        HWND foreground = GetForegroundWindow();
        POINT pt{GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)};
        ShowMenu(hwnd, pt, foreground);
        break;
    }
    }
    return true;
}
