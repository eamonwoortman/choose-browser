#include "picker.h"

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
std::map<std::wstring, HBITMAP> g_icons;
struct HeaderItem {
    std::wstring text;
    HBITMAP icon;
};
std::vector<std::unique_ptr<HeaderItem>> g_headers;  // owner-draw item data, alive while the menu runs
constexpr int kHeaderGap = 6;  // process-lifetime cache; entries may be null (extraction failed)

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
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(mii);

    if (row.kind == PickerRowKind::Separator) {
        mii.fMask = MIIM_FTYPE;
        mii.fType = MFT_SEPARATOR;
        InsertMenuItemW(menu, static_cast<UINT>(position), TRUE, &mii);
        return;
    }

    std::wstring text = row.text;
    if (row.key > 0) {
        text += L'\t';
        text += static_cast<wchar_t>(L'0' + row.key);
    }
    mii.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_STRING;
    mii.fType = MFT_STRING;
    mii.fState = (row.enabled ? MFS_ENABLED : MFS_DISABLED) | (row.checked ? MFS_CHECKED : MFS_UNCHECKED);
    if (row.kind == PickerRowKind::Discard)
        mii.wID = kDiscardCommand;
    else if (row.destIndex >= 0 && row.kind != PickerRowKind::GroupHeader)
        mii.wID = kDestinationBase + static_cast<UINT>(row.destIndex);
    mii.dwTypeData = text.data();

    const bool hasDest = row.destIndex >= 0 && row.destIndex < static_cast<int>(dests.size());
    if (row.kind == PickerRowKind::GroupHeader) {
        auto item = std::make_unique<HeaderItem>();
        item->text = row.text;
        if (hasDest) item->icon = IconFor(dests[row.destIndex].exe);
        mii.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_DATA;
        mii.fType = MFT_OWNERDRAW;
        mii.fState = MFS_DISABLED;
        mii.wID = 0;
        mii.dwItemData = reinterpret_cast<ULONG_PTR>(item.get());
        g_headers.push_back(std::move(item));
        InsertMenuItemW(menu, static_cast<UINT>(position), TRUE, &mii);
        return;
    }
    if (hasDest && row.kind == PickerRowKind::Remembered) {
        if (HBITMAP icon = IconFor(dests[row.destIndex].exe)) {
            mii.fMask |= MIIM_BITMAP;
            mii.hbmpItem = icon;
        }
    }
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

    g_keys.clear();
    g_headers.clear();
    int position = 0;
    for (const PickerRow& row : model) {
        AddRow(menu, row, destinations, position);
        if (row.key > 0) g_keys.push_back({row.key, position});
        ++position;
    }
    g_menu = menu;

    SetForegroundWindow(owner);
    const UINT cmd = static_cast<UINT>(TrackPopupMenuEx(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, owner, nullptr));
    PostMessageW(owner, WM_NULL, 0, 0);

    g_menu = nullptr;
    g_keys.clear();
    DestroyMenu(menu);
    g_headers.clear();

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
    const auto* item = reinterpret_cast<const HeaderItem*>(mis->itemData);
    bool known = false;
    for (const auto& h : g_headers) known = known || h.get() == item;
    if (!known) return false;

    HDC dc = GetDC(nullptr);
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    HFONT font = CreateFontIndirectW(&ncm.lfMenuFont);
    HGDIOBJ old = SelectObject(dc, font);
    SIZE sz{};
    GetTextExtentPoint32W(dc, item->text.c_str(), static_cast<int>(item->text.size()), &sz);
    SelectObject(dc, old);
    DeleteObject(font);
    ReleaseDC(nullptr, dc);

    const int icon = GetSystemMetrics(SM_CXSMICON);
    mis->itemWidth = static_cast<UINT>(4 + icon + kHeaderGap + sz.cx + 4);
    mis->itemHeight = static_cast<UINT>(std::max<int>(icon, sz.cy) + 8);
    return true;
}

bool HandlePickerDrawItem(const DRAWITEMSTRUCT* dis)
{
    if (!dis || dis->CtlType != ODT_MENU || !g_menu) return false;
    const auto* item = reinterpret_cast<const HeaderItem*>(dis->itemData);
    bool known = false;
    for (const auto& h : g_headers) known = known || h.get() == item;
    if (!known) return false;

    const bool dark = IsAppDarkMode();
    HBRUSH bg = CreateSolidBrush(dark ? RGB(43, 43, 43) : GetSysColor(COLOR_MENU));
    FillRect(dis->hDC, &dis->rcItem, bg);
    DeleteObject(bg);

    const int icon = GetSystemMetrics(SM_CXSMICON);
    const int height = dis->rcItem.bottom - dis->rcItem.top;
    int x = dis->rcItem.left + 4;
    if (item->icon) {
        HDC mem = CreateCompatibleDC(dis->hDC);
        HGDIOBJ old = SelectObject(mem, item->icon);
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        AlphaBlend(dis->hDC, x, dis->rcItem.top + (height - icon) / 2, icon, icon, mem, 0, 0, icon, icon, bf);
        SelectObject(mem, old);
        DeleteDC(mem);
    }
    x += icon + kHeaderGap;

    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    HFONT font = CreateFontIndirectW(&ncm.lfMenuFont);
    HGDIOBJ oldFont = SelectObject(dis->hDC, font);
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, dark ? RGB(150, 150, 150) : GetSysColor(COLOR_GRAYTEXT));
    RECT tr = dis->rcItem;
    tr.left = x;
    DrawTextW(dis->hDC, item->text.c_str(), static_cast<int>(item->text.size()), &tr,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    SelectObject(dis->hDC, oldFont);
    DeleteObject(font);
    return true;
}
