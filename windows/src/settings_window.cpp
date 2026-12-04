#include "settings_window.h"

#include <commctrl.h>
#include <uxtheme.h>

#include <algorithm>
#include <string>
#include <vector>

#include "app.h"
#include "browsers.h"
#include "registration.h"
#include "resource.h"
#include "theme.h"
#include "tray.h"

namespace {

HWND g_main = nullptr;
HWND g_general = nullptr;
HWND g_profiles = nullptr;
std::vector<std::wstring> g_profileIds;  // selection ID per list item (item lParam is the index)
bool g_populating = false;

bool IsHidden(const std::wstring& id)
{
    const auto& hidden = AppSettings().hiddenProfiles;
    return std::find(hidden.begin(), hidden.end(), id) != hidden.end();
}

void SetHidden(const std::wstring& id, bool hide)
{
    auto& hidden = AppSettings().hiddenProfiles;
    auto it = std::find(hidden.begin(), hidden.end(), id);
    if (hide && it == hidden.end()) hidden.push_back(id);
    else if (!hide && it != hidden.end()) hidden.erase(it);
    else return;
    AppSaveSettings();
}

// ---- General tab ----

void RefreshGeneral()
{
    if (!g_general) return;
    const bool registered = AppSettings().registered;
    const bool isDefault = IsDefaultBrowser(AppExePath());
    SetDlgItemTextW(g_general, IDC_STATUS,
                    isDefault ? L"Choose Browser is your default browser."
                              : L"Choose Browser is not your default browser.");
    SetDlgItemTextW(g_general, IDC_REGISTER, registered ? L"Unregister" : L"Register");
    CheckDlgButton(g_general, IDC_START_SIGNIN, AppSettings().startAtSignIn ? BST_CHECKED : BST_UNCHECKED);
    EnableWindow(GetDlgItem(g_general, IDC_MAKE_DEFAULT), registered && !isDefault);
    EnableWindow(GetDlgItem(g_general, IDC_START_SIGNIN), registered);
}

void ToggleRegistration()
{
    Settings& s = AppSettings();
    RegistryRoot root;
    if (s.registered) {
        if (!UnregisterApp(root)) {
            AppShowMessage(L"Couldn't unregister", L"Windows refused the registry change.");
            return;
        }
        s.registered = false;
        SetDlgItemTextW(g_general, IDC_NOTE, L"Windows will ask which browser to use the next time a link opens.");
    } else {
        if (!RegisterApp(root, AppExePath())) {
            AppShowMessage(L"Couldn't register", L"Windows refused the registry change.");
            return;
        }
        SetStartAtSignIn(root, AppExePath(), s.startAtSignIn);
        s.registered = true;
        SetDlgItemTextW(g_general, IDC_NOTE, L"");
    }
    AppSaveSettings();
    RefreshGeneral();
}

void ToggleStartAtSignIn()
{
    Settings& s = AppSettings();
    const bool on = IsDlgButtonChecked(g_general, IDC_START_SIGNIN) == BST_CHECKED;
    s.startAtSignIn = on;
    if (s.registered && !SetStartAtSignIn(RegistryRoot{}, AppExePath(), on))
        AppShowMessage(L"Couldn't update sign-in startup", L"Windows refused the registry change.");
    AppSaveSettings();
}

INT_PTR CALLBACK GeneralProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM)
{
    switch (msg) {
    case WM_INITDIALOG:
        EnableThemeDialogTexture(hwnd, ETDT_ENABLETAB);
        SetDlgItemTextW(hwnd, IDC_MAKE_DEFAULT, L"Make Default Browser…");
        SetDlgItemTextW(hwnd, IDC_COPIED_LINK, L"Choose Browser for Copied Link…");
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDCANCEL) {
            SendMessageW(g_main, WM_COMMAND, IDC_CLOSE, 0);
            return TRUE;
        }
        if (HIWORD(wParam) != BN_CLICKED) break;
        switch (LOWORD(wParam)) {
        case IDC_MAKE_DEFAULT: OpenDefaultAppsSettings(); break;
        case IDC_REGISTER: ToggleRegistration(); break;
        case IDC_START_SIGNIN: ToggleStartAtSignIn(); break;
        case IDC_COPIED_LINK: TrayChooseCopiedLink(GetForegroundWindow()); break;
        case IDC_QUIT: AppQuit(); break;
        }
        return TRUE;
    }
    return FALSE;
}

// ---- Profiles tab ----

void PopulateProfiles()
{
    HWND list = GetDlgItem(g_profiles, IDC_PROFILES);
    g_populating = true;
    ListView_DeleteAllItems(list);
    ListView_RemoveAllGroups(list);
    g_profileIds.clear();

    const std::vector<Destination> dests = DiscoverDestinations();
    bool groupAdded[3] = {};
    for (const Destination& d : dests) {
        const int group = static_cast<int>(d.browser);
        if (!groupAdded[group]) {
            groupAdded[group] = true;
            LVGROUP g{};
            g.cbSize = sizeof(g);
            g.mask = LVGF_HEADER | LVGF_GROUPID;
            g.pszHeader = const_cast<wchar_t*>(BrowserName(d.browser));
            g.iGroupId = group;
            ListView_InsertGroup(list, -1, &g);
        }
        g_profileIds.push_back(d.id);
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM | LVIF_GROUPID;
        item.iItem = ListView_GetItemCount(list);
        item.pszText = const_cast<wchar_t*>(d.label.c_str());
        item.lParam = static_cast<LPARAM>(g_profileIds.size() - 1);
        item.iGroupId = group;
        const int index = ListView_InsertItem(list, &item);
        ListView_SetCheckState(list, index, !IsHidden(d.id));
    }
    g_populating = false;

    RECT rc;
    GetClientRect(list, &rc);
    ListView_SetColumnWidth(list, 0, std::max<int>(0, rc.right - GetSystemMetrics(SM_CXVSCROLL)));
}

void InitProfiles(HWND hwnd)
{
    HWND list = GetDlgItem(hwnd, IDC_PROFILES);
    ListView_SetExtendedListViewStyle(list, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    LVCOLUMNW col{};
    col.mask = LVCF_WIDTH;
    col.cx = 100;
    ListView_InsertColumn(list, 0, &col);
    ListView_EnableGroupView(list, TRUE);
}

INT_PTR CALLBACK ProfilesProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_INITDIALOG:
        EnableThemeDialogTexture(hwnd, ETDT_ENABLETAB);
        InitProfiles(hwnd);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDCANCEL) SendMessageW(g_main, WM_COMMAND, IDC_CLOSE, 0);
        return TRUE;
    case WM_NOTIFY: {
        const auto* nm = reinterpret_cast<const NMLISTVIEW*>(lParam);
        if (nm->hdr.idFrom != IDC_PROFILES || nm->hdr.code != LVN_ITEMCHANGED || g_populating) break;
        if (!(nm->uChanged & LVIF_STATE) || !((nm->uOldState ^ nm->uNewState) & LVIS_STATEIMAGEMASK)) break;
        if (nm->lParam < 0 || static_cast<size_t>(nm->lParam) >= g_profileIds.size()) break;
        const bool visible = ((nm->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2;
        SetHidden(g_profileIds[static_cast<size_t>(nm->lParam)], !visible);
        return TRUE;
    }
    }
    return FALSE;
}

// ---- Window ----

void ShowPage(int index)
{
    ShowWindow(g_general, index == 0 ? SW_SHOW : SW_HIDE);
    ShowWindow(g_profiles, index == 1 ? SW_SHOW : SW_HIDE);
    if (index == 0) RefreshGeneral();
    else PopulateProfiles();
}

void InitWindow(HWND hwnd)
{
    g_main = hwnd;
    ApplyDarkTitleBar(hwnd);
    HINSTANCE inst = GetModuleHandleW(nullptr);
    for (int big = 0; big < 2; ++big) {
        const int cx = GetSystemMetrics(big ? SM_CXICON : SM_CXSMICON);
        const int cy = GetSystemMetrics(big ? SM_CYICON : SM_CYSMICON);
        HANDLE icon = LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, cx, cy, LR_SHARED);
        SendMessageW(hwnd, WM_SETICON, big ? ICON_BIG : ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    }

    HWND tabs = GetDlgItem(hwnd, IDC_TABS);
    TCITEMW tab{};
    tab.mask = TCIF_TEXT;
    tab.pszText = const_cast<wchar_t*>(L"General");
    TabCtrl_InsertItem(tabs, 0, &tab);
    tab.pszText = const_cast<wchar_t*>(L"Profiles");
    TabCtrl_InsertItem(tabs, 1, &tab);

    RECT rc;
    GetWindowRect(tabs, &rc);
    MapWindowPoints(nullptr, hwnd, reinterpret_cast<POINT*>(&rc), 2);
    TabCtrl_AdjustRect(tabs, FALSE, &rc);

    g_general = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_PAGE_GENERAL), hwnd, GeneralProc, 0);
    g_profiles = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_PAGE_PROFILES), hwnd, ProfilesProc, 0);
    for (HWND page : {g_general, g_profiles})
        SetWindowPos(page, HWND_TOP, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_NOACTIVATE);
    ShowPage(0);
}

INT_PTR CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_INITDIALOG:
        InitWindow(hwnd);
        return TRUE;
    case WM_NOTIFY: {
        const auto* nm = reinterpret_cast<const NMHDR*>(lParam);
        if (nm->idFrom == IDC_TABS && nm->code == TCN_SELCHANGE)
            ShowPage(TabCtrl_GetCurSel(GetDlgItem(hwnd, IDC_TABS)));
        return TRUE;
    }
    case WM_ACTIVATE:
        if (LOWORD(wParam) != WA_INACTIVE) RefreshGeneral();
        return TRUE;
    case WM_SETTINGCHANGE:
        ApplyDarkTitleBar(hwnd);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_CLOSE || LOWORD(wParam) == IDCANCEL) DestroyWindow(hwnd);
        return TRUE;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return TRUE;
    case WM_DESTROY:
        g_main = g_general = g_profiles = nullptr;
        g_profileIds.clear();
        g_profileIds.shrink_to_fit();
        return TRUE;
    }
    return FALSE;
}

void EnsureCommonControls()
{
    static bool done = false;
    if (done) return;
    done = true;
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icc);
}

}  // namespace

void OpenSettings()
{
    if (g_main) {
        if (IsIconic(g_main)) ShowWindow(g_main, SW_RESTORE);
        SetForegroundWindow(g_main);
        return;
    }
    EnsureCommonControls();
    HWND hwnd = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_SETTINGS), nullptr, MainProc, 0);
    if (!hwnd) return;
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
}

void CloseSettingsWindow()
{
    if (g_main) DestroyWindow(g_main);
}

bool SettingsWindowTranslate(MSG* msg)
{
    return g_main && IsDialogMessageW(g_main, msg);
}
