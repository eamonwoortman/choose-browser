#include "picker.h"

#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cwctype>
#include <map>
#include <memory>
#include <string>

#include "theme.h"

namespace {

constexpr UINT kDestinationBase = 1000;
constexpr UINT kDiscardCommand = 900;
constexpr UINT kAlwaysBase = 3000;  // + destIndex * kAlwaysStride + AlwaysKind
constexpr UINT kAlwaysStride = 16;
constexpr UINT_PTR kHoldTimerId = 0x4B48;
constexpr UINT kHoldMs = 400;
constexpr wchar_t kOpenSentinel = 0xE000;  // private-use WM_CHAR that makes WM_MENUCHAR open a row's sub menu

struct KeyPosition {
    int key;
    int position;
    int destIndex;
    bool hasSubmenu;
};

struct RowItem;

struct SubMenu {
    HMENU menu;
    std::vector<std::pair<wchar_t, bool>> letters;  // per position: upper-case letter (0 for the separator), enabled
    std::vector<const RowItem*> items;              // per position
};

struct RowInfo {
    int destIndex;
    bool hasSubmenu;
};

HMENU g_menu = nullptr;
HWND g_owner = nullptr;
std::vector<RowInfo> g_rowInfo;  // per main-menu position
int g_pendingKey = 0;            // digit currently down on a row with a sub menu (0 = none)
int g_pendingPosition = -1;
bool g_holdFired = false;
int g_openPosition = -1;    // row to open on the sentinel character
bool g_openRetried = false;  // the sentinel already went round once after closing an open sub menu
HMENU g_selMenu = nullptr;  // last WM_MENUSELECT
UINT g_selIndex = 0;
UINT g_selFlags = 0;
int g_clickRow = -1;  // main-menu row whose button-down was swallowed
UINT g_clickUp = 0;   // the matching button-up message
std::vector<KeyPosition> g_keys;
std::vector<SubMenu> g_subMenus;
int g_onceDest = -1;  // set when a digit chose a row with a sub menu: open once, no rule
std::map<std::wstring, HBITMAP> g_icons;  // process-lifetime cache; entries may be null (extraction failed)

// Every row is owner-drawn: a disabled native item dims its icon, and any custom drawing drops the whole menu
// to the classic light renderer, so the picker paints its own dark/light rows instead.
struct RowItem {
    PickerRowKind kind;
    std::wstring text;
    std::wstring fullText;  // untruncated label ('&' escaped) when text was shortened before drawing
    int key;
    bool checked;
    bool enabled;
    HBITMAP icon;
    wchar_t letter = 0;  // drawn instead of a digit on sub-menu rows
    bool arrow = false;  // main row with a sub menu
    bool isSubRow = false;
};

struct Palette {
    COLORREF back, hover, text, dim, separator;
};

std::vector<std::unique_ptr<RowItem>> g_rows;  // owner-draw item data, alive while the menu runs
HFONT g_font = nullptr;
HFONT g_glyphFont = nullptr;
HWND g_tip = nullptr;  // tooltip with the full text of a truncated sub menu item, alive while the menu runs
Palette g_palette{};

Palette PaletteFor(bool dark)
{
    if (dark) return {RGB(43, 43, 43), RGB(65, 65, 65), RGB(255, 255, 255), RGB(150, 150, 150), RGB(80, 80, 80)};
    return {GetSysColor(COLOR_MENU), RGB(218, 218, 218), GetSysColor(COLOR_MENUTEXT), GetSysColor(COLOR_GRAYTEXT),
            RGB(200, 200, 200)};
}

int Scaled(int px) { return MulDiv(px, GetSystemMetrics(SM_CXSMICON), 16); }

void PaintMenuFrame(HWND hwnd, HDC dc)
{
    RECT window{}, client{};
    GetWindowRect(hwnd, &window);
    GetClientRect(hwnd, &client);
    MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&client), 2);
    OffsetRect(&client, -window.left, -window.top);
    OffsetRect(&window, -window.left, -window.top);

    const int saved = SaveDC(dc);
    ExcludeClipRect(dc, client.left, client.top, client.right, client.bottom);
    HBRUSH back = CreateSolidBrush(g_palette.back);
    FillRect(dc, &window, back);
    DeleteObject(back);
    HBRUSH edge = CreateSolidBrush(g_palette.separator);
    FrameRect(dc, &window, edge);
    DeleteObject(edge);
    RestoreDC(dc, saved);
}

// Replaces the classic 3D frame of the picker's menu window, which ignores the dark palette.
LRESULT CALLBACK MenuFrameProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
    switch (msg) {
    case WM_NCPAINT: {
        HDC dc = GetWindowDC(hwnd);
        PaintMenuFrame(hwnd, dc);
        ReleaseDC(hwnd, dc);
        return 0;
    }
    case WM_PRINT: {  // used to capture the menu for its open animation
        const LRESULT r = DefSubclassProc(hwnd, msg, wParam, lParam);
        if (lParam & PRF_NONCLIENT) PaintMenuFrame(hwnd, reinterpret_cast<HDC>(wParam));
        return r;
    }
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, MenuFrameProc, id);
        break;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK MenuCreateHook(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HC_ACTION) {
        const auto* cwp = reinterpret_cast<const CWPSTRUCT*>(lParam);
        wchar_t cls[16]{};
        if (cwp->message == WM_CREATE && GetClassNameW(cwp->hwnd, cls, 16) && wcscmp(cls, L"#32768") == 0)
            SetWindowSubclass(cwp->hwnd, MenuFrameProc, 1, 0);
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

int DigitOfKey(WPARAM vk)
{
    if (vk >= '1' && vk <= '9') return static_cast<int>(vk - '0');
    if (vk >= VK_NUMPAD1 && vk <= VK_NUMPAD9) return static_cast<int>(vk - VK_NUMPAD0);
    return 0;
}

const KeyPosition* SubmenuKeyFor(int digit)
{
    for (const KeyPosition& k : g_keys)
        if (k.key == digit && k.hasSubmenu) return &k;
    return nullptr;
}

void ResetPending()
{
    if (g_owner) KillTimer(g_owner, kHoldTimerId);
    g_pendingKey = 0;
    g_pendingPosition = -1;
    g_holdFired = false;
}

void OpenOnce(int destIndex)
{
    g_onceDest = destIndex;
    EndMenu();
}

void CALLBACK HoldTimerProc(HWND hwnd, UINT, UINT_PTR id, DWORD)
{
    KillTimer(hwnd, id);
    if (g_pendingKey == 0 || g_holdFired) return;
    g_holdFired = true;
    g_openPosition = g_pendingPosition;
    g_openRetried = false;
    PostMessageW(g_owner, WM_CHAR, kOpenSentinel, 0);
}

// Main-menu row under a screen point, or -1. rightEdge receives the row's right edge.
int MainRowAt(POINT pt, LONG* rightEdge)
{
    if (!g_menu) return -1;
    const int index = MenuItemFromPoint(nullptr, g_menu, pt);
    if (index < 0 || index >= static_cast<int>(g_rowInfo.size())) return -1;
    RECT rc{};
    if (!GetMenuItemRect(nullptr, g_menu, static_cast<UINT>(index), &rc) || !PtInRect(&rc, pt)) return -1;
    if (rightEdge) *rightEdge = rc.right;
    return index;
}

// Menu-loop input (spec 5.5): taps open once, holds open the sub menu, clicks and Enter open once.
LRESULT CALLBACK MenuMsgFilter(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == MSGF_MENU && g_menu) {
        const MSG* msg = reinterpret_cast<const MSG*>(lParam);
        switch (msg->message) {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            if (const int digit = DigitOfKey(msg->wParam)) {
                if (const KeyPosition* k = SubmenuKeyFor(digit)) {
                    const bool repeat = (msg->lParam & (1 << 30)) != 0;
                    if (!repeat && g_pendingKey == 0) {
                        g_pendingKey = digit;
                        g_pendingPosition = k->position;
                        g_holdFired = false;
                        SetTimer(g_owner, kHoldTimerId, kHoldMs, HoldTimerProc);
                    }
                    return 1;
                }
            } else if (msg->wParam == VK_ESCAPE && g_pendingKey != 0) {
                ResetPending();
            } else if (msg->wParam == VK_RETURN && g_selMenu == g_menu && (g_selFlags & MF_POPUP) &&
                       g_selIndex < g_rowInfo.size() && g_rowInfo[g_selIndex].hasSubmenu) {
                OpenOnce(g_rowInfo[g_selIndex].destIndex);
                return 1;
            }
            break;
        }
        case WM_KEYUP:
        case WM_SYSKEYUP: {
            const int digit = DigitOfKey(msg->wParam);
            if (digit && digit == g_pendingKey) {
                const bool fired = g_holdFired;
                const int position = g_pendingPosition;
                ResetPending();
                if (!fired && position >= 0 && position < static_cast<int>(g_rowInfo.size()))
                    OpenOnce(g_rowInfo[position].destIndex);
                return 1;
            }
            if (digit && SubmenuKeyFor(digit)) return 1;
            break;
        }
        case WM_CHAR:
            if (msg->wParam >= L'1' && msg->wParam <= L'9' && SubmenuKeyFor(static_cast<int>(msg->wParam - L'0')))
                return 1;
            break;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN: {
            LONG right = 0;
            const int row = MainRowAt(msg->pt, &right);
            if (row >= 0 && g_rowInfo[row].hasSubmenu && msg->pt.x < right - Scaled(28)) {
                g_clickRow = row;
                g_clickUp = msg->message == WM_LBUTTONDOWN ? WM_LBUTTONUP : WM_RBUTTONUP;
                return 1;
            }
            break;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
            if (g_clickRow >= 0 && msg->message == g_clickUp) {
                const int row = g_clickRow;
                g_clickRow = -1;
                if (MainRowAt(msg->pt, nullptr) == row) OpenOnce(g_rowInfo[row].destIndex);
                return 1;
            }
            break;
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

const RowItem* FindRow(ULONG_PTR itemData)
{
    const auto* item = reinterpret_cast<const RowItem*>(itemData);
    for (const auto& r : g_rows)
        if (r.get() == item) return item;
    return nullptr;
}

HBITMAP IconToBitmap(HICON icon, int size)
{
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HDC mem = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    if (!bmp || !mem) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return nullptr;
    }
    const size_t count = static_cast<size_t>(size) * size;
    auto* px = static_cast<unsigned int*>(bits);
    ZeroMemory(px, count * 4);
    HGDIOBJ old = SelectObject(mem, bmp);
    DrawIconEx(mem, 0, 0, icon, size, size, 0, nullptr, DI_NORMAL);
    GdiFlush();
    SelectObject(mem, old);
    DeleteDC(mem);

    // An icon without a usable alpha channel comes out fully transparent: make drawn pixels opaque.
    bool anyAlpha = false;
    for (size_t i = 0; i < count && !anyAlpha; ++i) anyAlpha = (px[i] >> 24) != 0;
    if (!anyAlpha)
        for (size_t i = 0; i < count; ++i)
            if (px[i] & 0x00FFFFFF) px[i] |= 0xFF000000;
    return bmp;
}

HBITMAP IconFor(const std::filesystem::path& exe)
{
    if (exe.empty()) return nullptr;
    const std::wstring key = exe.wstring();
    if (auto it = g_icons.find(key); it != g_icons.end()) return it->second;

    HBITMAP bmp = nullptr;
    SHFILEINFOW sfi{};
    if (SHGetFileInfoW(key.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_SMALLICON) && sfi.hIcon) {
        bmp = IconToBitmap(sfi.hIcon, GetSystemMetrics(SM_CXSMICON));
        DestroyIcon(sfi.hIcon);
    }
    g_icons[key] = bmp;
    return bmp;
}

// The rect a row's label is drawn in, shared by the painter and the truncation check.
RECT TextRectFor(const RowItem& item, const RECT& rc)
{
    const int checkLeft = rc.left + Scaled(4);
    const int iconLeft = checkLeft + Scaled(20);
    const int textLeft = item.isSubRow ? checkLeft + Scaled(4) : iconLeft + GetSystemMetrics(SM_CXSMICON) + Scaled(8);
    const bool mainKeyed = !item.isSubRow && (item.key > 0 || item.arrow);
    return {textLeft, rc.top, rc.right - Scaled(12) - (mainKeyed ? Scaled(20) : 0), rc.bottom};
}

bool IsTruncated(const RowItem& item, const RECT& rc)
{
    const RECT tr = TextRectFor(item, rc);
    RECT calc{};
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, g_font);
    DrawTextW(dc, item.text.c_str(), static_cast<int>(item.text.size()), &calc,
              DT_SINGLELINE | DT_CALCRECT | DT_HIDEPREFIX);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    return calc.right - calc.left > tr.right - tr.left;
}

void HideTip()
{
    if (!g_tip) return;
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.hwnd = g_owner;
    ti.uId = 1;
    SendMessageW(g_tip, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&ti));
}

void ShowTipFor(HMENU menu, UINT index)
{
    HideTip();
    if (!g_tip) return;
    for (const SubMenu& sub : g_subMenus) {
        if (sub.menu != menu) continue;
        if (index >= sub.items.size() || !sub.items[index] || sub.items[index]->kind == PickerRowKind::Separator) return;
        RECT rc{};
        const RowItem& row = *sub.items[index];
        if (!GetMenuItemRect(nullptr, menu, index, &rc)) return;
        if (row.fullText.empty() && !IsTruncated(row, rc)) return;
        std::wstring tip = row.fullText.empty() ? row.text : row.fullText;
        for (size_t at = tip.find(L"&&"); at != std::wstring::npos; at = tip.find(L"&&", at + 1)) tip.erase(at, 1);
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.hwnd = g_owner;
        ti.uId = 1;
        ti.lpszText = tip.data();
        SendMessageW(g_tip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
        SendMessageW(g_tip, TTM_TRACKPOSITION, 0, MAKELPARAM(rc.left, rc.bottom + Scaled(2)));
        SendMessageW(g_tip, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&ti));
        RECT tipRc{};
        if (GetWindowRect(g_tip, &tipRc)) {
            MONITORINFO mi{sizeof(mi)};
            GetMonitorInfoW(MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST), &mi);
            const int above = rc.top - (tipRc.bottom - tipRc.top) - Scaled(2);
            if (above >= mi.rcMonitor.top)
                SendMessageW(g_tip, TTM_TRACKPOSITION, 0, MAKELPARAM(rc.left, above));
        }
        SetWindowPos(g_tip, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return;
    }
}

HWND CreateTip(HWND owner)
{
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_WIN95_CLASSES};
    InitCommonControlsEx(&icc);
    HWND tip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                               WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                               CW_USEDEFAULT, owner, nullptr, nullptr, nullptr);
    if (!tip) return nullptr;
    wchar_t empty[] = L"";
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_TRACK | TTF_ABSOLUTE;
    ti.hwnd = owner;
    ti.uId = 1;
    ti.lpszText = empty;
    SendMessageW(tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    SendMessageW(tip, TTM_SETMAXTIPWIDTH, 0, 600);
    return tip;
}

HMENU BuildSubMenu(const std::vector<AlwaysOption>& options, int destIndex, HBRUSH back)
{
    HMENU sub = CreatePopupMenu();
    if (!sub) return nullptr;
    MENUINFO mi{};
    mi.cbSize = sizeof(mi);
    mi.fMask = MIM_BACKGROUND;
    mi.hbrBack = back;
    SetMenuInfo(sub, &mi);

    SubMenu info{sub, {}};
    UINT position = 0;
    for (const AlwaysOption& option : options) {
        const bool separator = option.IsSeparator();
        auto item = std::make_unique<RowItem>(
            RowItem{separator ? PickerRowKind::Separator : PickerRowKind::Destination, option.text, option.fullText, 0, false,
                    option.enabled && !separator, nullptr, option.letter, false, true});

        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_DATA;
        mii.fType = MFT_OWNERDRAW | (separator ? MFT_SEPARATOR : 0);
        mii.fState = option.enabled && !separator ? MFS_ENABLED : MFS_DISABLED;
        if (!separator)
            mii.wID = kAlwaysBase + static_cast<UINT>(destIndex) * kAlwaysStride + static_cast<UINT>(option.kind);
        mii.dwItemData = reinterpret_cast<ULONG_PTR>(item.get());
        info.items.push_back(item.get());
        g_rows.push_back(std::move(item));
        InsertMenuItemW(sub, position++, TRUE, &mii);
        info.letters.push_back({static_cast<wchar_t>(std::towupper(option.letter)), option.enabled});
    }
    g_subMenus.push_back(std::move(info));
    return sub;
}

void AddRow(HMENU menu, const PickerRow& row, const std::vector<Destination>& dests, int position,
            const std::vector<AlwaysOption>& options, HBRUSH back)
{
    const bool hasDest = row.destIndex >= 0 && row.destIndex < static_cast<int>(dests.size());
    const bool showIcon = row.kind == PickerRowKind::GroupHeader || row.kind == PickerRowKind::Remembered;
    auto item = std::make_unique<RowItem>(RowItem{row.kind, row.text, std::wstring(), row.key, row.checked, row.enabled,
                                                  hasDest && showIcon ? IconFor(dests[row.destIndex].exe) : nullptr,
                                                  0, false, false});

    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_DATA;
    mii.fType = MFT_OWNERDRAW | (row.kind == PickerRowKind::Separator ? MFT_SEPARATOR : 0);
    mii.fState = row.enabled && row.kind != PickerRowKind::Separator ? MFS_ENABLED : MFS_DISABLED;
    if (row.kind == PickerRowKind::Discard)
        mii.wID = kDiscardCommand;
    else if (row.destIndex >= 0 && row.kind != PickerRowKind::GroupHeader && row.kind != PickerRowKind::Separator)
        mii.wID = kDestinationBase + static_cast<UINT>(row.destIndex);
    if (row.hasSubmenu && hasDest && !options.empty()) {
        if (HMENU sub = BuildSubMenu(options, row.destIndex, back)) {
            mii.fMask |= MIIM_SUBMENU;
            mii.hSubMenu = sub;
            item->arrow = true;
        }
    }
    mii.dwItemData = reinterpret_cast<ULONG_PTR>(item.get());
    g_rows.push_back(std::move(item));
    InsertMenuItemW(menu, static_cast<UINT>(position), TRUE, &mii);
}

}  // namespace

PickerResult ShowPicker(HWND owner, const std::vector<PickerRow>& model, const std::vector<Destination>& destinations,
                        const std::vector<AlwaysOption>& options, POINT pt)
{
    PickerResult result;
    EnableDarkMenus();

    HMENU menu = CreatePopupMenu();
    if (!menu) return result;

    g_palette = PaletteFor(IsAppDarkMode());
    HBRUSH back = CreateSolidBrush(g_palette.back);
    MENUINFO mi{};
    mi.cbSize = sizeof(mi);
    mi.fMask = MIM_BACKGROUND;
    mi.hbrBack = back;
    SetMenuInfo(menu, &mi);

    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    g_font = CreateFontIndirectW(&ncm.lfMenuFont);
    LOGFONTW glyph = ncm.lfMenuFont;
    wcscpy_s(glyph.lfFaceName, L"Segoe MDL2 Assets");
    g_glyphFont = CreateFontIndirectW(&glyph);

    g_keys.clear();
    g_rows.clear();
    g_subMenus.clear();
    g_onceDest = -1;
    g_rowInfo.clear();
    g_owner = owner;
    ResetPending();
    g_openPosition = -1;
    g_selMenu = nullptr;
    g_selIndex = g_selFlags = 0;
    g_clickRow = -1;
    int position = 0;
    for (const PickerRow& row : model) {
        AddRow(menu, row, destinations, position, options, back);
        if (row.key > 0) g_keys.push_back({row.key, position, row.destIndex, row.hasSubmenu});
        g_rowInfo.push_back({row.destIndex, row.hasSubmenu});
        ++position;
    }
    g_menu = menu;
    g_tip = CreateTip(owner);

    HHOOK hook = SetWindowsHookExW(WH_CALLWNDPROC, MenuCreateHook, nullptr, GetCurrentThreadId());
    HHOOK filter = SetWindowsHookExW(WH_MSGFILTER, MenuMsgFilter, nullptr, GetCurrentThreadId());
    SetForegroundWindow(owner);
    const UINT cmd = static_cast<UINT>(TrackPopupMenuEx(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, owner, nullptr));
    PostMessageW(owner, WM_NULL, 0, 0);
    if (hook) UnhookWindowsHookEx(hook);
    if (filter) UnhookWindowsHookEx(filter);
    ResetPending();
    if (g_tip) DestroyWindow(g_tip);
    g_tip = nullptr;

    const int onceDest = g_onceDest;
    g_menu = nullptr;
    g_keys.clear();
    g_rowInfo.clear();
    g_subMenus.clear();
    g_onceDest = -1;
    g_openPosition = -1;
    g_owner = nullptr;
    g_selMenu = nullptr;
    DestroyMenu(menu);
    g_rows.clear();
    DeleteObject(back);
    DeleteObject(g_font);
    DeleteObject(g_glyphFont);
    g_font = g_glyphFont = nullptr;

    if (onceDest >= 0 && onceDest < static_cast<int>(destinations.size())) {
        result.outcome = PickerOutcome::Destination;
        result.destIndex = onceDest;
    } else if (cmd >= kAlwaysBase && (cmd - kAlwaysBase) / kAlwaysStride < destinations.size() &&
               (cmd - kAlwaysBase) % kAlwaysStride <= static_cast<UINT>(AlwaysKind::WindowFirst)) {
        result.outcome = PickerOutcome::Destination;
        result.destIndex = static_cast<int>((cmd - kAlwaysBase) / kAlwaysStride);
        result.always = static_cast<AlwaysKind>((cmd - kAlwaysBase) % kAlwaysStride);
    } else if (cmd == kDiscardCommand) {
        result.outcome = PickerOutcome::Discard;
    } else if (cmd >= kDestinationBase && cmd - kDestinationBase < destinations.size()) {
        result.outcome = PickerOutcome::Destination;
        result.destIndex = static_cast<int>(cmd - kDestinationBase);
    }
    return result;
}

LRESULT HandlePickerMenuChar(WPARAM wParam, LPARAM lParam)
{
    const HMENU menu = reinterpret_cast<HMENU>(lParam);
    if (static_cast<wchar_t>(LOWORD(wParam)) == kOpenSentinel && menu != g_menu && g_openPosition >= 0) {
        // The hold happened while a sub menu was open: close it, then deliver the sentinel to the main menu.
        if (!g_openRetried) {
            g_openRetried = true;
            PostMessageW(g_owner, WM_KEYDOWN, VK_LEFT, 0);
            PostMessageW(g_owner, WM_KEYUP, VK_LEFT, 0);
            PostMessageW(g_owner, WM_CHAR, kOpenSentinel, 0);
        } else {
            g_openPosition = -1;
        }
        return MAKELRESULT(0, MNC_IGNORE);
    }
    const wchar_t ch = static_cast<wchar_t>(LOWORD(wParam));
    if (g_menu && menu == g_menu) {
        if (ch >= L'1' && ch <= L'9') {
            for (const KeyPosition& k : g_keys) {
                if (k.key != ch - L'0') continue;
                // Rows with a sub menu are handled by the message filter (tap or hold).
                if (!k.hasSubmenu) return MAKELRESULT(k.position, MNC_EXECUTE);
            }
        }
        if (ch == kOpenSentinel && g_openPosition >= 0) {
            const int position = g_openPosition;
            g_openPosition = -1;
            return MAKELRESULT(position, MNC_EXECUTE);
        }
        return MAKELRESULT(0, MNC_IGNORE);
    }
    for (const SubMenu& sub : g_subMenus) {
        if (sub.menu != menu) continue;
        const wchar_t upper = static_cast<wchar_t>(std::towupper(ch));
        for (size_t i = 0; i < sub.letters.size(); ++i)
            if (sub.letters[i].first == upper && sub.letters[i].second)
                return MAKELRESULT(static_cast<WORD>(i), MNC_EXECUTE);
        break;
    }
    return MAKELRESULT(0, MNC_IGNORE);
}

void HandlePickerMenuSelect(WPARAM wParam, LPARAM lParam)
{
    g_selIndex = LOWORD(wParam);
    g_selFlags = HIWORD(wParam);
    g_selMenu = reinterpret_cast<HMENU>(lParam);
    // For a non-popup item WM_MENUSELECT carries the command id, not the position.
    UINT position = static_cast<UINT>(-1);
    if (g_selMenu && !(g_selFlags & MF_POPUP) && g_selFlags != 0xFFFF)
        for (int i = 0, n = GetMenuItemCount(g_selMenu); i < n; ++i)
            if (GetMenuItemID(g_selMenu, i) == g_selIndex) {
                position = static_cast<UINT>(i);
                break;
            }
    if (position != static_cast<UINT>(-1))
        ShowTipFor(g_selMenu, position);
    else
        HideTip();
}

bool HandlePickerMeasureItem(MEASUREITEMSTRUCT* mis)
{
    if (!mis || mis->CtlType != ODT_MENU || !g_menu) return false;
    const RowItem* item = FindRow(mis->itemData);
    if (!item) return false;

    if (item->kind == PickerRowKind::Separator) {
        mis->itemWidth = 0;
        mis->itemHeight = static_cast<UINT>(Scaled(9));
        return true;
    }

    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, g_font);
    SIZE text{}, key{};
    RECT tr{};
    DrawTextW(dc, item->text.c_str(), static_cast<int>(item->text.size()), &tr, DT_SINGLELINE | DT_CALCRECT);
    text = {tr.right - tr.left, tr.bottom - tr.top};
    GetTextExtentPoint32W(dc, L"0", 1, &key);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);

    const int icon = GetSystemMetrics(SM_CXSMICON);
    const int lead = item->isSubRow ? Scaled(4) : Scaled(4) + Scaled(20) + icon + Scaled(8);
    const int width = lead + text.cx + Scaled(28) + key.cx + Scaled(12) + (item->arrow ? Scaled(20) : 0);
    // The system adds room for a check mark to every owner-drawn menu item; we draw our own.
    mis->itemWidth = static_cast<UINT>(std::max(0, width - GetSystemMetrics(SM_CXMENUCHECK)));
    mis->itemHeight = static_cast<UINT>(std::max<int>(icon, text.cy) + Scaled(10));
    return true;
}

bool HandlePickerDrawItem(const DRAWITEMSTRUCT* dis)
{
    if (!dis || dis->CtlType != ODT_MENU || !g_menu) return false;
    const RowItem* item = FindRow(dis->itemData);
    if (!item) return false;

    HDC dc = dis->hDC;
    const RECT& rc = dis->rcItem;
    const bool interactive = item->enabled && item->kind != PickerRowKind::GroupHeader &&
                             item->kind != PickerRowKind::Heading && item->kind != PickerRowKind::Separator;
    const bool hot = interactive && (dis->itemState & ODS_SELECTED);

    HBRUSH bg = CreateSolidBrush(g_palette.back);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);

    if (item->kind == PickerRowKind::Separator) {
        RECT line{rc.left + Scaled(4), (rc.top + rc.bottom) / 2, rc.right - Scaled(4), (rc.top + rc.bottom) / 2 + 1};
        HBRUSH br = CreateSolidBrush(g_palette.separator);
        FillRect(dc, &line, br);
        DeleteObject(br);
        return true;
    }

    if (hot) {
        RECT hr{rc.left + Scaled(4), rc.top + Scaled(1), rc.right - Scaled(4), rc.bottom - Scaled(1)};
        HBRUSH br = CreateSolidBrush(g_palette.hover);
        HGDIOBJ oldBrush = SelectObject(dc, br);
        HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        RoundRect(dc, hr.left, hr.top, hr.right + 1, hr.bottom + 1, Scaled(6), Scaled(6));
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(br);
    }

    const int icon = GetSystemMetrics(SM_CXSMICON);
    const int checkLeft = rc.left + Scaled(4);
    const int iconLeft = checkLeft + Scaled(20);
    // Main rows reserve the arrow column so the digits line up whether or not a row has an arrow.
    RECT tr = TextRectFor(*item, rc);
    const int arrowWidth = rc.right - Scaled(12) - tr.right;
    const COLORREF fg = interactive ? g_palette.text : g_palette.dim;

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, fg);
    HGDIOBJ oldFont = SelectObject(dc, g_glyphFont);
    if (item->arrow) {
        RECT ar{rc.right - Scaled(12) - arrowWidth, rc.top, rc.right - Scaled(12), rc.bottom};
        DrawTextW(dc, L"", 1, &ar, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    }
    if (item->checked) {
        RECT cr{checkLeft, rc.top, iconLeft, rc.bottom};
        DrawTextW(dc, L"\uE73E", 1, &cr, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    }

    if (item->icon) {
        HDC mem = CreateCompatibleDC(dc);
        HGDIOBJ oldBmp = SelectObject(mem, item->icon);
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        AlphaBlend(dc, iconLeft, rc.top + (rc.bottom - rc.top - icon) / 2, icon, icon, mem, 0, 0, icon, icon, bf);
        SelectObject(mem, oldBmp);
        DeleteDC(mem);
    }

    SelectObject(dc, g_font);
    DrawTextW(dc, item->text.c_str(), static_cast<int>(item->text.size()), &tr,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_HIDEPREFIX);
    if (item->key > 0) {
        const wchar_t digit = static_cast<wchar_t>(L'0' + item->key);
        DrawTextW(dc, &digit, 1, &tr, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    } else if (item->letter) {
        DrawTextW(dc, &item->letter, 1, &tr, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    }
    SelectObject(dc, oldFont);
    // The system paints its own sub-menu arrow over owner-drawn popup items; it must not be drawn (S4).
    if (item->arrow) ExcludeClipRect(dc, rc.left, rc.top, rc.right, rc.bottom);
    return true;
}
