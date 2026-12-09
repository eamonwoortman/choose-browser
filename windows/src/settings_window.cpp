#include "settings_window.h"

#include <commctrl.h>
#include <uxtheme.h>

#include <algorithm>
#include <cwchar>
#include <optional>
#include <string>
#include <vector>

#include "always_rules.h"
#include "app.h"
#include "browsers.h"
#include "picker_model.h"
#include "popup_model.h"
#include "registration.h"
#include "resource.h"
#include "source_app.h"
#include "text.h"
#include "theme.h"
#include "tray.h"
#include "url.h"

namespace {

HWND g_main = nullptr;
HWND g_general = nullptr;
HWND g_profiles = nullptr;
HWND g_history = nullptr;
bool g_historyPopulating = false;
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

std::wstring ControlText(HWND hwnd, int id)
{
    const int len = GetWindowTextLengthW(GetDlgItem(hwnd, id));
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    GetDlgItemTextW(hwnd, id, text.data(), len + 1);
    text.resize(static_cast<size_t>(len));
    return text;
}

std::wstring ChooseRunningApp(HWND owner, HWND anchor)
{
    const std::vector<std::wstring> names = RunningAppExeNames();
    if (names.empty() || !AppBeginMenu()) return {};
    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < names.size() && i < 200; ++i) {
        std::wstring text;
        for (wchar_t c : names[i]) {
            if (c == L'&') text += L'&';
            text += c;
        }
        AppendMenuW(menu, MF_STRING, static_cast<UINT_PTR>(i + 1), text.c_str());
    }
    RECT rc;
    GetWindowRect(anchor, &rc);
    const int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, rc.left, rc.bottom, 0, owner, nullptr);
    DestroyMenu(menu);
    AppEndMenu();
    if (cmd > 0 && static_cast<size_t>(cmd) <= names.size()) return names[static_cast<size_t>(cmd) - 1];
    return {};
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
    CheckDlgButton(g_general, IDC_CTRL_CLICK, AppSettings().ctrlClick ? BST_CHECKED : BST_UNCHECKED);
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

std::wstring JoinPickerApps(const std::vector<std::wstring>& apps)
{
    std::wstring out;
    for (const std::wstring& app : apps) {
        if (!out.empty()) out += L", ";
        out += app;
    }
    return out;
}

std::vector<std::wstring> SplitPickerApps(const std::wstring& text)
{
    std::vector<std::wstring> out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L',', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring item = Trim(std::wstring_view(text).substr(start, end - start));
        if (!item.empty()) out.push_back(std::move(item));
        start = end + 1;
    }
    return out;
}

void SavePickerApps()
{
    std::vector<std::wstring> apps = SplitPickerApps(ControlText(g_general, IDC_PICKER_APPS));
    SetDlgItemTextW(g_general, IDC_PICKER_APPS, JoinPickerApps(apps).c_str());
    if (apps == AppSettings().pickerApps) return;
    AppSettings().pickerApps = std::move(apps);
    AppSaveSettings();
}

void PickPickerApp()
{
    const std::wstring name = ChooseRunningApp(g_general, GetDlgItem(g_general, IDC_PICKER_APPS_PICK));
    if (name.empty()) return;
    const std::wstring current = Trim(ControlText(g_general, IDC_PICKER_APPS));
    SetDlgItemTextW(g_general, IDC_PICKER_APPS, (current.empty() ? name : current + L", " + name).c_str());
    SavePickerApps();
}

void ToggleCtrlClick()
{
    const bool on = IsDlgButtonChecked(g_general, IDC_CTRL_CLICK) == BST_CHECKED;
    AppSetCtrlClick(on);
    RefreshGeneral();
}

INT_PTR CALLBACK GeneralProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM)
{
    switch (msg) {
    case WM_INITDIALOG:
        EnableThemeDialogTexture(hwnd, ETDT_ENABLETAB);
        SetDlgItemTextW(hwnd, IDC_MAKE_DEFAULT, L"Make Default Browser…");
        SetDlgItemTextW(hwnd, IDC_COPIED_LINK, L"Choose Browser for Copied Link…");
        SetDlgItemTextW(hwnd, IDC_PICKER_APPS_PICK, L"Pick…");
        SetDlgItemTextW(hwnd, IDC_PICKER_APPS, JoinPickerApps(AppSettings().pickerApps).c_str());
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDCANCEL) {
            SendMessageW(g_main, WM_COMMAND, IDC_CLOSE, 0);
            return TRUE;
        }
        if (LOWORD(wParam) == IDC_PICKER_APPS && HIWORD(wParam) == EN_KILLFOCUS) {
            SavePickerApps();
            return TRUE;
        }
        if (HIWORD(wParam) != BN_CLICKED) break;
        switch (LOWORD(wParam)) {
        case IDC_PICKER_APPS_PICK: PickPickerApp(); break;
        case IDC_MAKE_DEFAULT: OpenDefaultAppsSettings(); break;
        case IDC_REGISTER: ToggleRegistration(); break;
        case IDC_START_SIGNIN: ToggleStartAtSignIn(); break;
        case IDC_CTRL_CLICK: ToggleCtrlClick(); break;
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
    std::vector<std::wstring> groupIds;
    for (const Destination& d : dests) {
        int group = static_cast<int>(std::find(groupIds.begin(), groupIds.end(), d.browserId) - groupIds.begin());
        if (group == static_cast<int>(groupIds.size())) {
            groupIds.push_back(d.browserId);
            LVGROUP g{};
            g.cbSize = sizeof(g);
            g.mask = LVGF_HEADER | LVGF_GROUPID;
            g.pszHeader = const_cast<wchar_t*>(d.browserName.c_str());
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

// ---- Rules tab ----

struct TargetChoice {
    std::wstring id;
    std::wstring text;
};

std::vector<Destination> g_dests;
HWND g_rules = nullptr;

bool IsUnavailable(const std::wstring& target)
{
    if (target == kDiscardId) return false;
    return !FindDestination(g_dests, target) || IsHidden(target);
}

std::wstring TargetText(const std::wstring& target)
{
    if (target == kDiscardId) return L"Discard";
    const Destination* d = FindDestination(g_dests, target);
    std::wstring text = d ? DestinationDisplayText(*d) : target;
    if (IsUnavailable(target)) text += L" ⚠ (unavailable)";
    return text;
}

std::vector<TargetChoice> BuildTargetChoices(const std::wstring& current)
{
    std::vector<TargetChoice> out;
    for (const Destination& d : g_dests) {
        std::wstring text = DestinationDisplayText(d);
        if (IsHidden(d.id)) text += L" (hidden)";
        out.push_back({d.id, text});
    }
    out.push_back({kDiscardId, L"Discard"});
    const bool known = std::any_of(out.begin(), out.end(), [&](const TargetChoice& c) { return c.id == current; });
    if (!current.empty() && !known) out.push_back({current, current + L" ⚠ (unavailable)"});
    return out;
}

int SelectedRule()
{
    return ListView_GetNextItem(GetDlgItem(g_rules, IDC_RULES), -1, LVNI_SELECTED);
}

void UpdateRuleButtons()
{
    const int sel = SelectedRule();
    const int count = static_cast<int>(AppSettings().rules.size());
    EnableWindow(GetDlgItem(g_rules, IDC_RULE_EDIT), sel >= 0);
    EnableWindow(GetDlgItem(g_rules, IDC_RULE_REMOVE), sel >= 0);
    EnableWindow(GetDlgItem(g_rules, IDC_RULE_UP), sel > 0);
    EnableWindow(GetDlgItem(g_rules, IDC_RULE_DOWN), sel >= 0 && sel < count - 1);
}

void PopulateRules(int select = -1)
{
    HWND list = GetDlgItem(g_rules, IDC_RULES);
    g_dests = DiscoverDestinations();
    const RuleSet compiled(AppSettings().rules);
    ListView_DeleteAllItems(list);
    for (size_t i = 0; i < compiled.Rules().size(); ++i) {
        const Rule& rule = compiled.Rules()[i];
        const std::wstring number = std::to_wstring(i + 1);
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(i);
        item.pszText = const_cast<wchar_t*>(number.c_str());
        ListView_InsertItem(list, &item);
        std::wstring conditions = SummarizeConditions(rule);
        if (compiled.IsInvalid(i)) conditions += L" ⚠ (invalid)";
        ListView_SetItemText(list, static_cast<int>(i), 1, const_cast<wchar_t*>(conditions.c_str()));
        const std::wstring target = TargetText(rule.target);
        ListView_SetItemText(list, static_cast<int>(i), 2, const_cast<wchar_t*>(target.c_str()));
    }
    const int count = ListView_GetItemCount(list);
    if (count > 0) {
        select = std::clamp(select, 0, count - 1);
        ListView_SetItemState(list, select, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(list, select, FALSE);
    }
    UpdateRuleButtons();
}

void InitRules(HWND hwnd)
{
    HWND list = GetDlgItem(hwnd, IDC_RULES);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    RECT rc;
    GetClientRect(list, &rc);
    const int width = rc.right - GetSystemMetrics(SM_CXVSCROLL);
    const int numberWidth = width / 10;
    const int targetWidth = width * 3 / 10;
    const wchar_t* titles[3] = {L"#", L"Conditions", L"Target"};
    const int widths[3] = {numberWidth, width - numberWidth - targetWidth, targetWidth};
    for (int i = 0; i < 3; ++i) {
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.pszText = const_cast<wchar_t*>(titles[i]);
        col.cx = widths[i];
        ListView_InsertColumn(list, i, &col);
    }
    SetDlgItemTextW(hwnd, IDC_RULE_ADD, L"Add…");
    SetDlgItemTextW(hwnd, IDC_RULE_EDIT, L"Edit…");
}

// ---- Rule editor ----

struct EditorState {
    Rule rule;
    std::vector<TargetChoice> targets;
};

void SetEditorEnabled(HWND hwnd)
{
    auto checked = [&](int id) { return IsDlgButtonChecked(hwnd, id) == BST_CHECKED; };
    EnableWindow(GetDlgItem(hwnd, IDC_RE_URL_TYPE), checked(IDC_RE_URL_CHECK));
    EnableWindow(GetDlgItem(hwnd, IDC_RE_URL_PATTERN), checked(IDC_RE_URL_CHECK));
    EnableWindow(GetDlgItem(hwnd, IDC_RE_APP), checked(IDC_RE_APP_CHECK));
    EnableWindow(GetDlgItem(hwnd, IDC_RE_PICK), checked(IDC_RE_APP_CHECK));
    EnableWindow(GetDlgItem(hwnd, IDC_RE_TITLE), checked(IDC_RE_TITLE_CHECK));
}

Rule ReadEditorRule(HWND hwnd, const EditorState& state)
{
    Rule rule;
    if (IsDlgButtonChecked(hwnd, IDC_RE_URL_CHECK) == BST_CHECKED) {
        UrlCondition c;
        const int type = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_RE_URL_TYPE, CB_GETCURSEL, 0, 0));
        c.type = type == 1 ? UrlMatchType::Wildcard : type == 2 ? UrlMatchType::Regex : UrlMatchType::Host;
        c.pattern = ControlText(hwnd, IDC_RE_URL_PATTERN);
        if (c.type != UrlMatchType::Regex) c.pattern = Trim(c.pattern);
        rule.url = c;
    }
    if (IsDlgButtonChecked(hwnd, IDC_RE_APP_CHECK) == BST_CHECKED) rule.app = Trim(ControlText(hwnd, IDC_RE_APP));
    if (IsDlgButtonChecked(hwnd, IDC_RE_TITLE_CHECK) == BST_CHECKED) rule.title = ControlText(hwnd, IDC_RE_TITLE);
    const int target = static_cast<int>(SendDlgItemMessageW(hwnd, IDC_RE_TARGET, CB_GETCURSEL, 0, 0));
    if (target >= 0 && static_cast<size_t>(target) < state.targets.size())
        rule.target = state.targets[static_cast<size_t>(target)].id;
    return rule;
}

void Revalidate(HWND hwnd, const EditorState& state)
{
    const std::wstring error = ValidateRule(ReadEditorRule(hwnd, state));
    SetDlgItemTextW(hwnd, IDC_RE_ERROR, error.c_str());
    EnableWindow(GetDlgItem(hwnd, IDOK), error.empty());
}

INT_PTR CALLBACK EditorProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    auto* state = reinterpret_cast<EditorState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_INITDIALOG: {
        state = reinterpret_cast<EditorState*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        ApplyDarkTitleBar(hwnd);
        SetDlgItemTextW(hwnd, IDC_RE_PICK, L"Pick running app…");
        for (const wchar_t* t : {L"Exact host", L"Wildcard", L"Regex"})
            SendDlgItemMessageW(hwnd, IDC_RE_URL_TYPE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(t));
        const Rule& rule = state->rule;
        int type = 0;
        if (rule.url) {
            CheckDlgButton(hwnd, IDC_RE_URL_CHECK, BST_CHECKED);
            type = rule.url->type == UrlMatchType::Wildcard ? 1 : rule.url->type == UrlMatchType::Regex ? 2 : 0;
            SetDlgItemTextW(hwnd, IDC_RE_URL_PATTERN, rule.url->pattern.c_str());
        }
        SendDlgItemMessageW(hwnd, IDC_RE_URL_TYPE, CB_SETCURSEL, static_cast<WPARAM>(type), 0);
        if (rule.app) {
            CheckDlgButton(hwnd, IDC_RE_APP_CHECK, BST_CHECKED);
            SetDlgItemTextW(hwnd, IDC_RE_APP, rule.app->c_str());
        }
        if (rule.title) {
            CheckDlgButton(hwnd, IDC_RE_TITLE_CHECK, BST_CHECKED);
            SetDlgItemTextW(hwnd, IDC_RE_TITLE, rule.title->c_str());
        }
        int selected = 0;
        for (size_t i = 0; i < state->targets.size(); ++i) {
            SendDlgItemMessageW(hwnd, IDC_RE_TARGET, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(state->targets[i].text.c_str()));
            if (state->targets[i].id == rule.target) selected = static_cast<int>(i);
        }
        SendDlgItemMessageW(hwnd, IDC_RE_TARGET, CB_SETCURSEL, static_cast<WPARAM>(selected), 0);
        SetEditorEnabled(hwnd);
        Revalidate(hwnd, *state);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:
        if (reinterpret_cast<HWND>(lParam) == GetDlgItem(hwnd, IDC_RE_ERROR)) {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, RGB(192, 0, 0));
            SetBkMode(dc, TRANSPARENT);
            return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_3DFACE));
        }
        break;
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);
        if (id == IDCANCEL) {
            EndDialog(hwnd, IDCANCEL);
        } else if (id == IDOK) {
            if (!IsWindowEnabled(GetDlgItem(hwnd, IDOK))) return TRUE;
            state->rule = ReadEditorRule(hwnd, *state);
            EndDialog(hwnd, IDOK);
        } else if (id == IDC_RE_PICK && code == BN_CLICKED) {
            const std::wstring name = ChooseRunningApp(hwnd, GetDlgItem(hwnd, IDC_RE_PICK));
            if (!name.empty()) SetDlgItemTextW(hwnd, IDC_RE_APP, name.c_str());
        } else if ((id == IDC_RE_URL_CHECK || id == IDC_RE_APP_CHECK || id == IDC_RE_TITLE_CHECK) && code == BN_CLICKED) {
            SetEditorEnabled(hwnd);
            Revalidate(hwnd, *state);
        } else if ((code == EN_CHANGE && (id == IDC_RE_URL_PATTERN || id == IDC_RE_APP || id == IDC_RE_TITLE)) ||
                   (code == CBN_SELCHANGE && (id == IDC_RE_URL_TYPE || id == IDC_RE_TARGET))) {
            Revalidate(hwnd, *state);
        }
        return TRUE;
    }
    }
    return FALSE;
}

bool EditRule(Rule& rule)
{
    EditorState state;
    state.rule = rule;
    state.targets = BuildTargetChoices(rule.target);
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_RULE_EDITOR), g_main, EditorProc,
                        reinterpret_cast<LPARAM>(&state)) != IDOK)
        return false;
    rule = state.rule;
    return true;
}

void SaveRules(int select)
{
    if (!AppSaveSettings()) AppShowMessage(L"Couldn't save settings", L"The rules were changed for this session only.");
    PopulateRules(select);
}

void AddRule()
{
    Rule rule;
    rule.target = g_dests.empty() ? std::wstring(kDiscardId) : g_dests.front().id;
    if (!EditRule(rule)) return;
    auto& rules = AppSettings().rules;
    rules.push_back(rule);
    SaveRules(static_cast<int>(rules.size()) - 1);
}

void EditSelectedRule()
{
    const int sel = SelectedRule();
    auto& rules = AppSettings().rules;
    if (sel < 0 || static_cast<size_t>(sel) >= rules.size()) return;
    Rule rule = rules[static_cast<size_t>(sel)];
    if (!EditRule(rule)) return;
    rules[static_cast<size_t>(sel)] = rule;
    SaveRules(sel);
}

void RemoveSelectedRule()
{
    const int sel = SelectedRule();
    auto& rules = AppSettings().rules;
    if (sel < 0 || static_cast<size_t>(sel) >= rules.size()) return;
    rules.erase(rules.begin() + sel);
    SaveRules(sel);
}

void MoveSelectedRule(int delta)
{
    const int sel = SelectedRule();
    auto& rules = AppSettings().rules;
    const int other = sel + delta;
    if (sel < 0 || other < 0 || static_cast<size_t>(sel) >= rules.size() || static_cast<size_t>(other) >= rules.size())
        return;
    std::swap(rules[static_cast<size_t>(sel)], rules[static_cast<size_t>(other)]);
    SaveRules(other);
}

INT_PTR CALLBACK RulesProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_INITDIALOG:
        EnableThemeDialogTexture(hwnd, ETDT_ENABLETAB);
        g_rules = hwnd;
        InitRules(hwnd);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDCANCEL) {
            SendMessageW(g_main, WM_COMMAND, IDC_CLOSE, 0);
            return TRUE;
        }
        if (HIWORD(wParam) != BN_CLICKED) return TRUE;
        switch (LOWORD(wParam)) {
        case IDC_RULE_ADD: AddRule(); break;
        case IDC_RULE_EDIT: EditSelectedRule(); break;
        case IDC_RULE_REMOVE: RemoveSelectedRule(); break;
        case IDC_RULE_UP: MoveSelectedRule(-1); break;
        case IDC_RULE_DOWN: MoveSelectedRule(1); break;
        }
        return TRUE;
    case WM_NOTIFY: {
        const auto* nm = reinterpret_cast<const NMHDR*>(lParam);
        if (nm->idFrom != IDC_RULES) break;
        if (nm->code == LVN_ITEMCHANGED) UpdateRuleButtons();
        else if (nm->code == NM_DBLCLK) EditSelectedRule();
        return TRUE;
    }
    }
    return FALSE;
}

// ---- History tab ----

constexpr const wchar_t* kUnknownText = L"—";

std::wstring OrUnknown(const std::wstring& text)
{
    return text.empty() ? std::wstring(kUnknownText) : text;
}

std::vector<AlwaysOption> AlwaysOptionsFor(const HistoryEntry& entry, std::optional<WebUrl>& url)
{
    url = ParseWebUrl(entry.url);
    if (!url) return {};
    return BuildAlwaysOptions(*url, SourceContext{entry.exe, entry.title});
}

uint64_t SelectedHistoryId()
{
    HWND list = GetDlgItem(g_history, IDC_HISTORY);
    const int sel = ListView_GetNextItem(list, -1, LVNI_SELECTED);
    if (sel < 0) return 0;
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.iItem = sel;
    ListView_GetItem(list, &item);
    return static_cast<uint64_t>(item.lParam);
}

void UpdateHistoryButtons()
{
    bool canAdd = false;
    if (const HistoryEntry* entry = AppHistory().Find(SelectedHistoryId())) {
        std::optional<WebUrl> url;
        const auto options = AlwaysOptionsFor(*entry, url);
        canAdd = std::any_of(options.begin(), options.end(), [](const AlwaysOption& o) { return !o.IsSeparator() && o.enabled; });
    }
    EnableWindow(GetDlgItem(g_history, IDC_HISTORY_ADDRULE), canAdd);
}

void PopulateHistory()
{
    HWND list = GetDlgItem(g_history, IDC_HISTORY);
    const uint64_t selectedId = SelectedHistoryId();
    g_historyPopulating = true;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    for (const HistoryEntry& entry : AppHistory().Entries()) {
        wchar_t time[8];
        swprintf_s(time, L"%02d:%02d", entry.time.wHour, entry.time.wMinute);
        const std::wstring cells[6] = {time, OrUnknown(entry.exe), OrUnknown(entry.title), OrUnknown(entry.host),
                                       entry.automatic ? L"Automatic" : L"Clicked", OrUnknown(entry.result)};
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = ListView_GetItemCount(list);
        item.pszText = const_cast<wchar_t*>(cells[0].c_str());
        item.lParam = static_cast<LPARAM>(entry.id);
        const int index = ListView_InsertItem(list, &item);
        for (int col = 1; col < 6; ++col) ListView_SetItemText(list, index, col, const_cast<wchar_t*>(cells[col].c_str()));
        if (entry.id == selectedId) {
            ListView_SetItemState(list, index, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ListView_EnsureVisible(list, index, FALSE);
        }
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    g_historyPopulating = false;
    UpdateHistoryButtons();
}

void InitHistory(HWND hwnd)
{
    HWND list = GetDlgItem(hwnd, IDC_HISTORY);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP);
    RECT rc;
    GetClientRect(list, &rc);
    const int width = rc.right - GetSystemMetrics(SM_CXVSCROLL);
    const wchar_t* titles[6] = {L"Time", L"App", L"Window title", L"Host", L"How", L"Result"};
    const int percents[5] = {9, 16, 24, 20, 12};
    int used = 0;
    for (int i = 0; i < 6; ++i) {
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.pszText = const_cast<wchar_t*>(titles[i]);
        col.cx = i < 5 ? width * percents[i] / 100 : width - used;
        if (i < 5) used += col.cx;
        ListView_InsertColumn(list, i, &col);
    }
    SetDlgItemTextW(hwnd, IDC_HISTORY_ADDRULE, L"Add rule…");
    UpdateHistoryButtons();
}

void AddRuleFromHistory()
{
    const HistoryEntry* found = AppHistory().Find(SelectedHistoryId());
    if (!found) return;
    const HistoryEntry entry = *found;
    std::optional<WebUrl> url;
    const std::vector<AlwaysOption> options = AlwaysOptionsFor(entry, url);
    const bool anyEnabled = std::any_of(options.begin(), options.end(), [](const AlwaysOption& o) { return !o.IsSeparator() && o.enabled; });
    if (!anyEnabled || !AppBeginMenu()) return;

    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < options.size(); ++i) {
        const AlwaysOption& option = options[i];
        if (option.IsSeparator()) {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            continue;
        }
        const std::wstring text = L"&" + std::wstring(1, option.letter) + L"  " + option.text;
        AppendMenuW(menu, MF_STRING | (option.enabled ? MF_ENABLED : MF_GRAYED), static_cast<UINT_PTR>(i + 1), text.c_str());
    }
    RECT rc;
    GetWindowRect(GetDlgItem(g_history, IDC_HISTORY_ADDRULE), &rc);
    const int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, rc.left, rc.bottom, 0, g_history, nullptr);
    DestroyMenu(menu);
    AppEndMenu();
    if (cmd <= 0 || static_cast<size_t>(cmd) > options.size() || !g_main) return;

    const SourceContext source{entry.exe, entry.title};
    const AlwaysKind kind = options[static_cast<size_t>(cmd) - 1].kind;
    Rule rule = MakeAlwaysRule(kind, *url, source, DefaultWindowTitle(kind, source));
    g_dests = DiscoverDestinations();
    if (!EditRule(rule)) return;
    UpsertRule(AppSettings().rules, rule);
    if (!AppSaveSettings()) AppShowMessage(L"Couldn't save settings", L"The rules were changed for this session only.");
    SettingsWindowRulesChanged();
}

INT_PTR CALLBACK HistoryProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_INITDIALOG:
        EnableThemeDialogTexture(hwnd, ETDT_ENABLETAB);
        g_history = hwnd;
        InitHistory(hwnd);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDCANCEL) {
            SendMessageW(g_main, WM_COMMAND, IDC_CLOSE, 0);
        } else if (LOWORD(wParam) == IDC_HISTORY_ADDRULE && HIWORD(wParam) == BN_CLICKED) {
            AddRuleFromHistory();
        }
        return TRUE;
    case WM_NOTIFY: {
        const auto* nm = reinterpret_cast<const NMHDR*>(lParam);
        if (nm->idFrom != IDC_HISTORY) break;
        if (nm->code == LVN_ITEMCHANGED) {
            if (!g_historyPopulating) UpdateHistoryButtons();
        } else if (nm->code == NM_DBLCLK) {
            if (IsWindowEnabled(GetDlgItem(hwnd, IDC_HISTORY_ADDRULE))) AddRuleFromHistory();
        } else if (nm->code == LVN_GETINFOTIP) {
            auto* tip = reinterpret_cast<NMLVGETINFOTIPW*>(lParam);
            LVITEMW item{};
            item.mask = LVIF_PARAM;
            item.iItem = tip->iItem;
            if (ListView_GetItem(nm->hwndFrom, &item))
                if (const HistoryEntry* entry = AppHistory().Find(static_cast<uint64_t>(item.lParam)))
                    lstrcpynW(tip->pszText, entry->url.c_str(), tip->cchTextMax);
        }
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
    ShowWindow(g_rules, index == 2 ? SW_SHOW : SW_HIDE);
    ShowWindow(g_history, index == 3 ? SW_SHOW : SW_HIDE);
    if (index == 0) RefreshGeneral();
    else if (index == 1) PopulateProfiles();
    else if (index == 2) PopulateRules(SelectedRule());
    else PopulateHistory();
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
    tab.pszText = const_cast<wchar_t*>(L"Rules");
    TabCtrl_InsertItem(tabs, 2, &tab);
    tab.pszText = const_cast<wchar_t*>(L"History");
    TabCtrl_InsertItem(tabs, 3, &tab);

    RECT rc;
    GetWindowRect(tabs, &rc);
    MapWindowPoints(nullptr, hwnd, reinterpret_cast<POINT*>(&rc), 2);
    TabCtrl_AdjustRect(tabs, FALSE, &rc);

    g_general = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_PAGE_GENERAL), hwnd, GeneralProc, 0);
    g_profiles = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_PAGE_PROFILES), hwnd, ProfilesProc, 0);
    g_rules = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_PAGE_RULES), hwnd, RulesProc, 0);
    g_history = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_PAGE_HISTORY), hwnd, HistoryProc, 0);
    for (HWND page : {g_general, g_profiles, g_rules, g_history})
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
        g_main = g_general = g_profiles = g_rules = g_history = nullptr;
        g_dests.clear();
        g_dests.shrink_to_fit();
        g_profileIds.clear();
        g_profileIds.shrink_to_fit();
        SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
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
    if (!AppSettings().didShowSetup) {
        AppSettings().didShowSetup = true;
        AppSaveSettings();
    }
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

void SettingsWindowRulesChanged()
{
    if (g_main && g_rules) PopulateRules(-1);
}

void HistoryChanged()
{
    if (g_main && g_history) PopulateHistory();
}

void CloseSettingsWindow()
{
    if (g_main) DestroyWindow(g_main);
}

bool SettingsWindowTranslate(MSG* msg)
{
    return g_main && IsDialogMessageW(g_main, msg);
}
