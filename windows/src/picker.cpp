#include "picker.h"

#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <map>
#include <memory>
#include <string>

#include "theme.h"

namespace {

constexpr UINT kDestinationBase = 1000;
constexpr UINT kDiscardCommand = 900;

struct KeyPosition {
    int key;
    int position;
};

HMENU g_menu = nullptr;
std::vector<KeyPosition> g_keys;
std::map<std::wstring, HBITMAP> g_icons;  // process-lifetime cache; entries may be null (extraction failed)

// Every row is owner-drawn: a disabled native item dims its icon, and any custom drawing drops the whole menu
// to the classic light renderer, so the picker paints its own dark/light rows instead.
struct RowItem {
    PickerRowKind kind;
    std::wstring text;
    int key;
    bool checked;
    bool enabled;
    HBITMAP icon;
};

struct Palette {
    COLORREF back, hover, text, dim, separator;
};

std::vector<std::unique_ptr<RowItem>> g_rows;  // owner-draw item data, alive while the menu runs
HFONT g_font = nullptr;
HFONT g_glyphFont = nullptr;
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

void AddRow(HMENU menu, const PickerRow& row, const std::vector<Destination>& dests, int position)
{
    const bool hasDest = row.destIndex >= 0 && row.destIndex < static_cast<int>(dests.size());
    const bool showIcon = row.kind == PickerRowKind::GroupHeader || row.kind == PickerRowKind::Remembered;
    auto item = std::make_unique<RowItem>(RowItem{row.kind, row.text, row.key, row.checked, row.enabled,
                                                  hasDest && showIcon ? IconFor(dests[row.destIndex].exe) : nullptr});

    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_DATA;
    mii.fType = MFT_OWNERDRAW | (row.kind == PickerRowKind::Separator ? MFT_SEPARATOR : 0);
    mii.fState = row.enabled && row.kind != PickerRowKind::Separator ? MFS_ENABLED : MFS_DISABLED;
    if (row.kind == PickerRowKind::Discard)
        mii.wID = kDiscardCommand;
    else if (row.destIndex >= 0 && row.kind != PickerRowKind::GroupHeader && row.kind != PickerRowKind::Separator)
        mii.wID = kDestinationBase + static_cast<UINT>(row.destIndex);
    mii.dwItemData = reinterpret_cast<ULONG_PTR>(item.get());
    g_rows.push_back(std::move(item));
    InsertMenuItemW(menu, static_cast<UINT>(position), TRUE, &mii);
}

}  // namespace

PickerResult ShowPicker(HWND owner, const std::vector<PickerRow>& model, const std::vector<Destination>& destinations,
                        POINT pt)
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
    int position = 0;
    for (const PickerRow& row : model) {
        AddRow(menu, row, destinations, position);
        if (row.key > 0) g_keys.push_back({row.key, position});
        ++position;
    }
    g_menu = menu;

    HHOOK hook = SetWindowsHookExW(WH_CALLWNDPROC, MenuCreateHook, nullptr, GetCurrentThreadId());
    SetForegroundWindow(owner);
    const UINT cmd = static_cast<UINT>(TrackPopupMenuEx(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, owner, nullptr));
    PostMessageW(owner, WM_NULL, 0, 0);
    if (hook) UnhookWindowsHookEx(hook);

    g_menu = nullptr;
    g_keys.clear();
    DestroyMenu(menu);
    g_rows.clear();
    DeleteObject(back);
    DeleteObject(g_font);
    DeleteObject(g_glyphFont);
    g_font = g_glyphFont = nullptr;

    if (cmd == kDiscardCommand) {
        result.outcome = PickerOutcome::Discard;
    } else if (cmd >= kDestinationBase && cmd - kDestinationBase < destinations.size()) {
        result.outcome = PickerOutcome::Destination;
        result.destIndex = static_cast<int>(cmd - kDestinationBase);
    }
    return result;
}

LRESULT HandlePickerMenuChar(WPARAM wParam, LPARAM lParam)
{
    if (g_menu && reinterpret_cast<HMENU>(lParam) == g_menu) {
        const wchar_t ch = static_cast<wchar_t>(LOWORD(wParam));
        if (ch >= L'1' && ch <= L'9') {
            for (const KeyPosition& k : g_keys)
                if (k.key == ch - L'0') return MAKELRESULT(k.position, MNC_EXECUTE);
        }
    }
    return MAKELRESULT(0, MNC_IGNORE);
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
    const int width = Scaled(4) + Scaled(20) + icon + Scaled(8) + text.cx + Scaled(28) + key.cx + Scaled(12);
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
    const int textLeft = iconLeft + icon + Scaled(8);
    const COLORREF fg = interactive ? g_palette.text : g_palette.dim;

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, fg);
    HGDIOBJ oldFont = SelectObject(dc, g_glyphFont);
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
    RECT tr{textLeft, rc.top, rc.right - Scaled(12), rc.bottom};
    DrawTextW(dc, item->text.c_str(), static_cast<int>(item->text.size()), &tr,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_HIDEPREFIX);
    if (item->key > 0) {
        const wchar_t digit = static_cast<wchar_t>(L'0' + item->key);
        DrawTextW(dc, &digit, 1, &tr, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    }
    SelectObject(dc, oldFont);
    return true;
}
