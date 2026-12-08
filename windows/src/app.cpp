#include "app.h"

#include <deque>
#include <memory>

#include "always_rules.h"
#include "browsers.h"
#include "ctrl_click.h"
#include "picker.h"
#include "picker_model.h"
#include "registration.h"
#include "rules.h"
#include "settings_window.h"
#include "title_prompt.h"
#include "tray.h"
#include "url.h"

namespace {

constexpr UINT WM_APP_LINK = WM_APP + 1;
constexpr wchar_t kHiddenClass[] = L"ChooseBrowser.Hidden";

struct Pending {
    IpcMessage message;
    std::optional<POINT> pt;
};

HINSTANCE g_instance = nullptr;
HWND g_hidden = nullptr;
HWND g_receiver = nullptr;
std::wstring g_exePath;
std::wstring g_settingsPath;
Settings g_settings;
LoadResult g_load;
bool g_firstRun = false;
bool g_oneShot = false;
bool g_busy = false;
LastLink g_last;
std::deque<Pending> g_queue;

bool IsHidden(const std::wstring& id)
{
    for (const auto& h : g_settings.hiddenProfiles)
        if (h == id) return true;
    return false;
}

void LaunchAndReport(const Destination& d, const std::wstring& url)
{
    std::wstring error;
    if (!LaunchDestination(d, url, &error))
        AppShowMessage(L"Couldn't open the link", error.empty() ? L"The browser could not be started." : error.c_str());
}

// Spec 3.5 steps 1-2: prompt for the title when the option needs one, then upsert the rule at the top.
void SaveAlwaysRule(AlwaysKind kind, const WebUrl& url, const SourceContext& source, const std::wstring& target)
{
    std::wstring title;
    bool needsTitle = false;
    for (const AlwaysOption& o : BuildAlwaysOptions(url, source))
        if (o.kind == kind) needsTitle = o.needsTitle;
    if (needsTitle) {
        auto prompted = PromptWindowTitle(g_hidden, DefaultWindowTitle(kind, source));
        if (!prompted) return;
        title = *prompted;
    }
    Rule rule = MakeAlwaysRule(kind, url, source, title);
    rule.target = target;
    UpsertRule(g_settings.rules, rule);
    if (!AppSaveSettings())
        AppShowMessage(L"Couldn't save settings", L"The rule was added for this session only.");
    SettingsWindowRulesChanged();
}

// The 3.2 flow for one link.
void ProcessLink(const Pending& item)
{
    const IpcMessage& m = item.message;
    auto url = ParseWebUrl(m.url);
    if (!url) return;

    g_last = {url->host, m.sourceExe, m.sourceTitle, true};

    std::vector<Destination> dests = DiscoverDestinations();
    if (dests.empty()) {
        AppShowMessage(L"No supported browser found",
                       L"Install Google Chrome, Microsoft Edge or Firefox to open this link.");
        return;
    }

    if (!(m.flags & kIpcFlagShift) && !g_settings.rules.empty()) {
        RuleSet rules(g_settings.rules);
        if (auto index = rules.Match(*url, SourceContext{m.sourceExe, m.sourceTitle})) {
            const std::wstring& target = rules.Rules()[*index].target;
            if (target == kDiscardId) return;
            const Destination* d = FindDestination(dests, target);
            if (d && !IsHidden(d->id)) {
                LaunchAndReport(*d, url->full);
                return;
            }
        }
    }

    POINT pt{};
    if (item.pt) pt = *item.pt;
    else GetCursorPos(&pt);

    std::vector<PickerRow> model = BuildPickerModel(url->host, dests, g_settings.hiddenProfiles, g_settings.lastChoice);
    const SourceContext source{m.sourceExe, m.sourceTitle};
    PickerResult result = ShowPicker(g_hidden, model, dests, BuildAlwaysOptions(*url, source), pt);
    if (result.outcome == PickerOutcome::Destination) {
        const Destination& d = dests[result.destIndex];
        if (result.always) SaveAlwaysRule(*result.always, *url, source, d.id);
        g_settings.lastChoice = d.id;
        AppSaveSettings();
        LaunchAndReport(d, url->full);
    } else if (result.outcome == PickerOutcome::Discard) {
        g_settings.lastChoice = kDiscardId;
        AppSaveSettings();
    }
}

// Links that arrive while a picker is open are queued and presented once it closes.
void Drain()
{
    if (g_busy) return;
    g_busy = true;
    bool any = false;
    while (!g_queue.empty()) {
        Pending item = std::move(g_queue.front());
        g_queue.pop_front();
        any = true;
        if (item.message.command == IpcCommand::Settings) OpenSettings();
        else ProcessLink(item);
    }
    g_busy = false;
    if (any) SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
    if (g_oneShot) PostQuitMessage(0);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    LRESULT trayResult = 0;
    if (TrayHandleMessage(hwnd, msg, wParam, lParam, &trayResult)) return trayResult;
    switch (msg) {
    case WM_COPYDATA: {
        if (hwnd != g_receiver) break;
        const auto* cds = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
        if (!cds) return FALSE;
        auto decoded = DecodePayload(static_cast<unsigned long>(cds->dwData), cds->lpData, cds->cbData);
        if (!decoded) return FALSE;
        // Copy and return so the sender is released before any menu tracking starts.
        auto* item = new Pending{std::move(*decoded), std::nullopt};
        if (!PostMessageW(hwnd, WM_APP_LINK, 0, reinterpret_cast<LPARAM>(item))) delete item;
        return TRUE;
    }
    case WM_APP_LINK: {
        std::unique_ptr<Pending> item(reinterpret_cast<Pending*>(lParam));
        if (item) {
            if (!item->pt) {
                POINT pt{};
                GetCursorPos(&pt);
                item->pt = pt;
            }
            g_queue.push_back(std::move(*item));
            Drain();
        }
        return 0;
    }
    case WM_MENUCHAR:
        if (hwnd == g_hidden) return HandlePickerMenuChar(wParam, lParam);
        break;
    case WM_MENUSELECT:
        if (hwnd == g_hidden) HandlePickerMenuSelect(wParam, lParam);
        break;
    case WM_MEASUREITEM:
        if (hwnd == g_hidden && HandlePickerMeasureItem(reinterpret_cast<MEASUREITEMSTRUCT*>(lParam))) return TRUE;
        break;
    case WM_DRAWITEM:
        if (hwnd == g_hidden && HandlePickerDrawItem(reinterpret_cast<const DRAWITEMSTRUCT*>(lParam))) return TRUE;
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool RegisterClasses()
{
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_instance;
    wc.lpszClassName = kHiddenClass;
    if (!RegisterClassW(&wc)) return false;
    wc.lpszClassName = kReceiverClass;
    return RegisterClassW(&wc) != 0;
}

std::wstring ModulePath()
{
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (n == 0) return {};
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

void ApplyRegistration()
{
    RegistryRoot root;
    if (g_firstRun) {
        g_settings.startAtSignIn = true;
        g_settings.didShowSetup = true;
        if (RegisterApp(root, g_exePath)) SetStartAtSignIn(root, g_exePath, true);
        AppSaveSettings();
    } else if (g_settings.registered) {
        if (RegisterApp(root, g_exePath)) SetStartAtSignIn(root, g_exePath, g_settings.startAtSignIn);
    }
}

}  // namespace

bool AppInit(HINSTANCE instance, const AppOptions& options)
{
    g_instance = instance;
    g_oneShot = !options.resident;
    g_exePath = ModulePath();
    g_settingsPath = DefaultSettingsPath();
    g_load = LoadSettings(g_settingsPath);
    g_settings = g_load.settings;

    if (!RegisterClasses()) return false;
    g_hidden = CreateWindowExW(0, kHiddenClass, L"Choose Browser", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance,
                               nullptr);
    if (!g_hidden) return false;

    if (options.resident) {
        g_receiver = CreateWindowExW(0, kReceiverClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
        if (!g_receiver) return false;
        ChangeWindowMessageFilterEx(g_receiver, WM_COPYDATA, MSGFLT_ALLOW, nullptr);

        TrayAdd(g_hidden);
        g_firstRun = !g_load.corrupt && !g_settings.didShowSetup;
        ApplyRegistration();
        if (g_settings.ctrlClick) AppSetCtrlClick(true);
        if (g_firstRun && !options.background) OpenSettings();
    }
    return true;
}

void AppEnqueueLink(IpcMessage message, std::optional<POINT> pt)
{
    HWND target = g_receiver ? g_receiver : g_hidden;
    if (!target) return;
    auto* item = new Pending{std::move(message), pt};
    if (!PostMessageW(target, WM_APP_LINK, 0, reinterpret_cast<LPARAM>(item))) delete item;
}

int AppRun()
{
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (SettingsWindowTranslate(&msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

void AppShutdown()
{
    CtrlClickDisable();
    CloseSettingsWindow();
    TrayRemove();
    if (g_receiver) DestroyWindow(g_receiver);
    if (g_hidden) DestroyWindow(g_hidden);
    g_receiver = g_hidden = nullptr;
}

void AppQuit() { PostQuitMessage(0); }

HWND AppWindow() { return g_hidden; }
const std::wstring& AppExePath() { return g_exePath; }
const std::wstring& AppSettingsPath() { return g_settingsPath; }
Settings& AppSettings() { return g_settings; }
bool AppSaveSettings() { return SaveSettings(g_settingsPath, g_settings); }
const LoadResult& AppLoadResult() { return g_load; }
const LastLink& AppLastLink() { return g_last; }
bool AppIsFirstRun() { return g_firstRun; }

bool AppSetCtrlClick(bool enabled)
{
    if (enabled) {
        DWORD error = 0;
        if (!CtrlClickEnable(&error)) {
            g_settings.ctrlClick = false;
            AppSaveSettings();
            wchar_t* system = nullptr;
            FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                           nullptr, error, 0, reinterpret_cast<wchar_t*>(&system), 0, nullptr);
            std::wstring text = L"Ctrl-click could not be enabled.";
            if (system) {
                text += L"\n\n";
                text += system;
                LocalFree(system);
            }
            AppShowMessage(L"Ctrl-click could not be enabled", text.c_str());
            return false;
        }
    } else {
        CtrlClickDisable();
    }
    g_settings.ctrlClick = enabled;
    AppSaveSettings();
    return true;
}

void AppShowMessage(const wchar_t* title, const wchar_t* text, UINT icon)
{
    MessageBoxW(g_hidden, text, title, MB_OK | icon | MB_SETFOREGROUND | MB_TOPMOST);
}

