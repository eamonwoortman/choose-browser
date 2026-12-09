#include "app.h"

#include <deque>
#include <map>
#include <memory>

#include "always_rules.h"
#include "browsers.h"
#include "ctrl_click.h"
#include "picker.h"
#include "picker_model.h"
#include "popup.h"
#include "popup_model.h"
#include "registration.h"
#include "rules.h"
#include "settings_window.h"
#include "title_prompt.h"
#include "tray.h"
#include "url.h"

namespace {

constexpr UINT WM_APP_LINK = WM_APP + 1;
constexpr UINT WM_APP_DRAIN = WM_APP + 3;  // WM_APP + 2 is the tray's
constexpr wchar_t kHiddenClass[] = L"ChooseBrowser.Hidden";
constexpr wchar_t kNoBrowserText[] =
    L"No supported browser found. Install Google Chrome, Microsoft Edge or Firefox to open this link.";
constexpr wchar_t kNoBrowserBoxTitle[] = L"No supported browser found";
constexpr wchar_t kNoBrowserBoxText[] = L"Install Google Chrome, Microsoft Edge or Firefox to open this link.";

struct Pending {
    IpcMessage message;
    std::optional<POINT> pt;
};

// A link taken off the input queue and not yet resolved: waiting for a popup slot, in a popup or in the picker.
struct ActiveLink {
    uint64_t id = 0;
    IpcMessage message;
    std::optional<POINT> pt;
    PopupModel model;
    bool pickerPending = false;
    bool noBrowser = false;  // its popup is the "No supported browser" message
};

struct PickerRequest {
    uint64_t id = 0;
    bool fromPopup = false;  // Other…: opens at the popup's corner instead of the link's cursor point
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
bool g_servicing = false;
bool g_menuBusy = false;
int g_pendingPosts = 0;  // one-shot only: WM_APP_LINK posted by AppEnqueueLink and not yet received
LinkHistory g_history;
std::deque<Pending> g_queue;
std::deque<PickerRequest> g_pickerQueue;
std::deque<uint64_t> g_popupQueue;
std::map<uint64_t, ActiveLink> g_active;

bool IsHidden(const std::wstring& id)
{
    for (const auto& h : g_settings.hiddenProfiles)
        if (h == id) return true;
    return false;
}

bool IsAutomatic(const ActiveLink& link) { return (link.message.flags & kIpcFlagAutomatic) != 0; }

bool LaunchAndReport(const Destination& d, const std::wstring& url, bool report)
{
    std::wstring error;
    if (LaunchDestination(d, url, &error)) return true;
    if (report)
        AppShowMessage(L"Couldn't open the link", error.empty() ? L"The browser could not be started." : error.c_str());
    return false;
}

std::wstring LaunchResult(bool launched, const Destination& d, const wchar_t* suffix = L"")
{
    return launched ? DestinationDisplayText(d) + suffix : L"Failed to open " + DestinationDisplayText(d);
}

// Sets lastChoice and optionally upserts a rule, then saves. A one-shot reloads first so it only adds its own change
// to what the resident may have saved meanwhile.
bool SaveLinkChoice(const std::wstring& lastChoice, const Rule* rule)
{
    if (g_oneShot) {
        LoadResult fresh = LoadSettings(g_settingsPath);
        if (!fresh.corrupt) g_settings = std::move(fresh.settings);
    }
    g_settings.lastChoice = lastChoice;
    if (rule) UpsertRule(g_settings.rules, *rule);
    return AppSaveSettings();
}

// Spec 3.5 step 1: prompts for the title when the option needs one. Empty when the prompt was cancelled.
std::optional<Rule> BuildAlwaysRule(AlwaysKind kind, const WebUrl& url, const SourceContext& source,
                                    const std::wstring& target)
{
    std::wstring title;
    bool needsTitle = false;
    for (const AlwaysOption& o : BuildAlwaysOptions(url, source))
        if (o.kind == kind) needsTitle = o.needsTitle;
    if (needsTitle) {
        auto prompted = PromptWindowTitle(g_hidden, DefaultWindowTitle(kind, source));
        if (!prompted) return std::nullopt;
        title = *prompted;
    }
    Rule rule = MakeAlwaysRule(kind, url, source, title);
    rule.target = target;
    return rule;
}

void MaybeQuitOneShot()
{
    if (g_oneShot && !g_servicing && !g_menuBusy && g_pendingPosts == 0 && g_queue.empty() && g_pickerQueue.empty() &&
        g_popupQueue.empty() && g_active.empty())
        PostQuitMessage(0);
}

PopupShowResult ShowPopupFor(const ActiveLink& link)
{
    return link.noBrowser ? PopupShowMessage(link.id, kNoBrowserText) : PopupShow(link.id, link.model, link.message.url);
}

void Complete(uint64_t id, std::wstring result);

// A popup that couldn't be created must not leave its link waiting invisibly.
void PopupFailed(ActiveLink& link)
{
    if (link.noBrowser) {
        Complete(link.id, L"No browser");
        return;
    }
    g_pickerQueue.push_back({link.id, false});
    PostMessageW(g_hidden, WM_APP_DRAIN, 0, 0);
}

// A queued popup is shown later than its link arrived, so what it offers is rebuilt from the current settings.
PopupShowResult ShowQueuedPopup(ActiveLink& link)
{
    if (!link.noBrowser) {
        const auto url = ParseWebUrl(link.message.url);
        const std::vector<Destination> dests = DiscoverDestinations();
        if (dests.empty()) link.noBrowser = true;
        else
            link.model = BuildPopupModel(
                BuildPickerModel(url->host, dests, g_settings.hiddenProfiles, g_settings.lastChoice), dests,
                link.message.sourceExe);
    }
    return ShowPopupFor(link);
}

// Closes the link's popup, if any, and fills the freed slots from the popup queue.
void ClosePopup(uint64_t id)
{
    PopupClose(id);
    while (!g_popupQueue.empty()) {
        const auto it = g_active.find(g_popupQueue.front());
        if (it == g_active.end()) {
            g_popupQueue.pop_front();
            continue;
        }
        const PopupShowResult shown = ShowQueuedPopup(it->second);
        if (shown == PopupShowResult::Full) break;
        g_popupQueue.pop_front();
        if (shown == PopupShowResult::Failed) PopupFailed(it->second);
    }
}

// The one terminal path of a link (R8).
void Complete(uint64_t id, std::wstring result)
{
    g_history.SetResult(id, std::move(result));
    HistoryChanged();
    ClosePopup(id);
    g_active.erase(id);
    MaybeQuitOneShot();
}

void DiscardLink(uint64_t id)
{
    SaveLinkChoice(kDiscardId, nullptr);
    Complete(id, L"Discarded");
}

// Shows the link's popup, or queues it behind the others so their order is kept. False when it couldn't be created.
bool ShowOrQueuePopup(const ActiveLink& link)
{
    if (!g_popupQueue.empty()) {
        g_popupQueue.push_back(link.id);
        return true;
    }
    switch (ShowPopupFor(link)) {
    case PopupShowResult::Shown: return true;
    case PopupShowResult::Full: g_popupQueue.push_back(link.id); return true;
    case PopupShowResult::Failed: break;
    }
    return false;
}

// What follows the picker, for the cursor and Other… alike.
void CompletePicker(ActiveLink& link, const PickerResult& result, const std::vector<Destination>& dests)
{
    const uint64_t id = link.id;
    const IpcMessage m = link.message;
    const bool automatic = IsAutomatic(link);
    if (result.outcome == PickerOutcome::Destination) {
        const Destination d = dests[static_cast<size_t>(result.destIndex)];
        const auto url = ParseWebUrl(m.url);
        std::optional<Rule> rule;
        if (result.always) rule = BuildAlwaysRule(*result.always, *url, SourceContext{m.sourceExe, m.sourceTitle}, d.id);
        const bool saved = SaveLinkChoice(d.id, rule ? &*rule : nullptr);
        if (rule) {
            if (!saved) AppShowMessage(L"Couldn't save settings", L"The rule was added for this session only.");
            SettingsWindowRulesChanged();
        }
        Complete(id, LaunchResult(LaunchAndReport(d, url->full, !automatic), d));
    } else if (result.outcome == PickerOutcome::Discard) {
        DiscardLink(id);
    } else {
        Complete(id, L"Dismissed");
    }
}

// Runs the oldest picker request (one menu at a time, R1).
void RunPicker()
{
    const PickerRequest request = g_pickerQueue.front();
    g_pickerQueue.pop_front();
    const auto it = g_active.find(request.id);
    if (it == g_active.end() || (request.fromPopup && !it->second.pickerPending)) return;
    ActiveLink& link = it->second;
    const auto url = ParseWebUrl(link.message.url);

    std::vector<Destination> dests = DiscoverDestinations();
    if (dests.empty()) {
        if (!IsAutomatic(link)) AppShowMessage(kNoBrowserBoxTitle, kNoBrowserBoxText);
        Complete(request.id, L"No browser");
        return;
    }

    // Read at run time: the popup may have moved down since Other… was clicked.
    const std::optional<POINT> anchor = request.fromPopup ? PopupAnchor(request.id) : std::nullopt;
    POINT pt{};
    if (anchor) pt = *anchor;
    else if (link.pt) pt = *link.pt;
    else GetCursorPos(&pt);

    if (!AppBeginMenu()) {
        g_pickerQueue.push_front(request);
        return;
    }
    std::vector<PickerRow> model = BuildPickerModel(url->host, dests, g_settings.hiddenProfiles, g_settings.lastChoice);
    const SourceContext source{link.message.sourceExe, link.message.sourceTitle};
    const uint64_t id = request.id;
    PickerResult result = ShowPicker(g_hidden, model, dests, BuildAlwaysOptions(*url, source), pt, request.fromPopup,
                                     [id] { ClosePopup(id); });
    AppEndMenu();

    if (result.outcome == PickerOutcome::NoForeground) {
        link.pickerPending = false;
        PopupSetBusy(id, false);
        return;
    }
    CompletePicker(link, result, dests);
}

// Spec section 3 for one link taken off the input queue.
void ProcessLink(Pending item)
{
    const auto url = ParseWebUrl(item.message.url);
    if (!url) return;

    HistoryEntry entry;
    GetLocalTime(&entry.time);
    entry.url = url->full;
    entry.host = url->host;
    entry.exe = item.message.sourceExe;
    entry.title = item.message.sourceTitle;
    entry.automatic = (item.message.flags & kIpcFlagAutomatic) != 0;
    const uint64_t id = g_history.Add(std::move(entry));
    HistoryChanged();
    ActiveLink& link = g_active[id];
    link.id = id;
    link.message = std::move(item.message);
    link.message.url = url->full;
    link.pt = item.pt;
    const IpcMessage& m = link.message;
    const bool automatic = IsAutomatic(link);

    std::vector<Destination> dests = DiscoverDestinations();
    if (dests.empty()) {
        if (automatic) {
            link.noBrowser = true;
            if (!ShowOrQueuePopup(link)) Complete(id, L"No browser");
        } else {
            AppShowMessage(kNoBrowserBoxTitle, kNoBrowserBoxText);
            Complete(id, L"No browser");
        }
        return;
    }

    if (!(m.flags & kIpcFlagShift) && !g_settings.rules.empty()) {
        RuleSet rules(g_settings.rules);
        if (auto index = rules.Match(*url, SourceContext{m.sourceExe, m.sourceTitle})) {
            const std::wstring& target = rules.Rules()[*index].target;
            if (target == kDiscardId) {
                Complete(id, L"Discarded (rule)");
                return;
            }
            const Destination* d = FindDestination(dests, target);
            if (d && !IsHidden(d->id)) {
                Complete(id, LaunchResult(LaunchAndReport(*d, url->full, !automatic), *d, L" (rule)"));
                return;
            }
        }
    }

    if (automatic && !IsPickerApp(g_settings, m.sourceExe)) {
        link.model = BuildPopupModel(
            BuildPickerModel(url->host, dests, g_settings.hiddenProfiles, g_settings.lastChoice), dests, m.sourceExe);
        if (ShowOrQueuePopup(link)) return;
    }
    g_pickerQueue.push_back({id, false});
}

// Takes links off the input queue, unless a menu is tracking.
bool Drain()
{
    bool any = false;
    while (!g_menuBusy && !g_queue.empty()) {
        Pending item = std::move(g_queue.front());
        g_queue.pop_front();
        any = true;
        if (item.message.command == IpcCommand::Settings) OpenSettings();
        else ProcessLink(std::move(item));
    }
    return any;
}

// Drains the input queue, then runs queued picker requests one at a time. Links that arrive while a picker, message
// box or other menu is open stay queued and are picked up by the loop or by the drain AppEndMenu posts.
void Service()
{
    if (g_servicing) return;
    g_servicing = true;
    bool any = false;
    for (;;) {
        any |= Drain();
        if (g_menuBusy || g_pickerQueue.empty()) break;
        RunPicker();
        any = true;
    }
    g_servicing = false;
    if (any) SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
    MaybeQuitOneShot();
}

void OnPopupAction(uint64_t id, PopupAction action)
{
    const auto it = g_active.find(id);
    if (it == g_active.end()) {
        ClosePopup(id);
        return;
    }
    ActiveLink& link = it->second;
    switch (action) {
    case PopupAction::Close:
        Complete(id, link.noBrowser ? L"No browser" : L"Dismissed");
        return;
    case PopupAction::Discard:
        DiscardLink(id);
        return;
    case PopupAction::Main:
        if (link.model.main == PopupMain::Discard) {
            DiscardLink(id);
            return;
        }
        if (link.model.main == PopupMain::Open) {
            const std::vector<Destination> dests = DiscoverDestinations();
            const Destination* d = FindDestination(dests, link.model.mainDestId);
            if (d && !IsHidden(d->id)) {
                Complete(id, LaunchResult(LaunchAndReport(*d, link.message.url, !IsAutomatic(link)), *d));
                return;
            }
        }
        break;  // gone or hidden since the popup was shown: like Other…
    case PopupAction::Other:
        break;
    }
    if (link.pickerPending) return;
    link.pickerPending = true;
    PopupSetBusy(id, true);
    g_pickerQueue.push_back({id, true});
    PostMessageW(g_hidden, WM_APP_DRAIN, 0, 0);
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
        if (g_oneShot) --g_pendingPosts;
        if (item) {
            if (!item->pt) {
                POINT pt{};
                GetCursorPos(&pt);
                item->pt = pt;
            }
            g_queue.push_back(std::move(*item));
        }
        Service();
        return 0;
    }
    case WM_APP_DRAIN:
        if (hwnd != g_hidden) break;
        Service();
        return 0;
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
    PopupRegisterClass(instance);
    PopupSetHandler(OnPopupAction);
    g_hidden = CreateWindowExW(0, kHiddenClass, L"Choose Browser", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance,
                               nullptr);
    if (!g_hidden) return false;

    if (options.resident) {
        g_receiver = CreateWindowExW(0, kReceiverClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
        if (!g_receiver) return false;
        ChangeWindowMessageFilterEx(g_receiver, WM_COPYDATA, MSGFLT_ALLOW, nullptr);

        TrayAdd(g_hidden);
        g_firstRun = !g_load.corrupt && !g_settings.didShowSetup;
        // An automatic link must not lose focus to Settings; didShowSetup stays false so the next start shows it.
        if (g_firstRun) g_settings.didShowSetup = !options.automaticLink;
        ApplyRegistration();
        if (g_settings.ctrlClick) AppSetCtrlClick(true, !options.automaticLink);
        if (g_firstRun && !options.background && !options.automaticLink) OpenSettings();
    }
    return true;
}

void AppEnqueueLink(IpcMessage message, std::optional<POINT> pt)
{
    HWND target = g_receiver ? g_receiver : g_hidden;
    if (!target) return;
    auto* item = new Pending{std::move(message), pt};
    if (g_oneShot) ++g_pendingPosts;
    if (!PostMessageW(target, WM_APP_LINK, 0, reinterpret_cast<LPARAM>(item))) {
        delete item;
        if (g_oneShot) --g_pendingPosts;
    }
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
const LinkHistory& AppHistory() { return g_history; }
bool AppIsFirstRun() { return g_firstRun; }

bool AppBeginMenu()
{
    if (g_menuBusy) return false;
    g_menuBusy = true;
    return true;
}

void AppEndMenu()
{
    g_menuBusy = false;
    if (g_hidden) PostMessageW(g_hidden, WM_APP_DRAIN, 0, 0);
}

bool AppSetCtrlClick(bool enabled, bool report)
{
    if (enabled) {
        DWORD error = 0;
        if (!CtrlClickEnable(&error)) {
            if (!report) return false;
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

