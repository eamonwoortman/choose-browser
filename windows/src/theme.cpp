#include "theme.h"

#include <dwmapi.h>

namespace {

constexpr DWORD kMinDarkMenuBuild = 18362;
constexpr DWORD kDwmUseImmersiveDarkMode = 20;  // DWMWA_USE_IMMERSIVE_DARK_MODE
constexpr int kAllowDark = 1;                   // PreferredAppMode::AllowDark

using SetPreferredAppModeFn = int(WINAPI*)(int);
using FlushMenuThemesFn = void(WINAPI*)();

DWORD OsBuildNumber()
{
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    auto fn = ntdll ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion")) : nullptr;
    if (!fn) return 0;
    OSVERSIONINFOW vi{};
    vi.dwOSVersionInfoSize = sizeof(vi);
    return fn(&vi) == 0 ? vi.dwBuildNumber : 0;
}

}  // namespace

void EnableDarkMenus()
{
    static bool done = false;
    if (done) return;
    done = true;
    if (OsBuildNumber() < kMinDarkMenuBuild) return;
    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) return;
    auto setMode = reinterpret_cast<SetPreferredAppModeFn>(GetProcAddress(ux, MAKEINTRESOURCEA(135)));
    auto flush = reinterpret_cast<FlushMenuThemesFn>(GetProcAddress(ux, MAKEINTRESOURCEA(136)));
    if (!setMode || !flush) return;
    setMode(kAllowDark);
    flush();
}

bool IsAppDarkMode()
{
    DWORD value = 1, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return false;
    return value == 0;
}

void ApplyDarkTitleBar(HWND hwnd)
{
    if (OsBuildNumber() < kMinDarkMenuBuild) return;
    BOOL dark = IsAppDarkMode() ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, kDwmUseImmersiveDarkMode, &dark, sizeof(dark));
}

Palette PaletteFor(bool dark)
{
    if (dark) return {RGB(43, 43, 43), RGB(65, 65, 65), RGB(255, 255, 255), RGB(150, 150, 150), RGB(80, 80, 80)};
    return {GetSysColor(COLOR_MENU), RGB(218, 218, 218), GetSysColor(COLOR_MENUTEXT), GetSysColor(COLOR_GRAYTEXT),
            RGB(200, 200, 200)};
}

int Scaled(int px) { return MulDiv(px, GetSystemMetrics(SM_CXSMICON), 16); }
