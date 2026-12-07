#include "picker.h"

#include <shellapi.h>

#include <map>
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
    if (hasDest && (row.kind == PickerRowKind::GroupHeader || row.kind == PickerRowKind::Remembered)) {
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
