#include "popup.h"

#include <commctrl.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "theme.h"

namespace {

constexpr wchar_t kClassName[] = L"ChooseBrowserPopup";
constexpr int kWidth = 420;
constexpr int kMargin = 12;
constexpr int kPad = 12;
constexpr int kGap = 8;
constexpr UINT_PTR kUrlToolId = 1;
constexpr COLORREF kAccent = RGB(14, 99, 156);
constexpr COLORREF kWhite = RGB(255, 255, 255);
constexpr COLORREF kBlack = RGB(0, 0, 0);

enum class Look { Primary, Secondary, Close };

struct Button {
    PopupAction action;
    Look look;
    std::wstring text;
    RECT rc{};
};

struct Popup {
    uint64_t id = 0;
    HWND hwnd = nullptr;
    HWND tip = nullptr;
    std::wstring header;
    std::wstring url;  // also the URL tooltip's text, alive as long as the tool
    bool message = false;
    bool dark = false;
    Palette palette{};
    std::vector<Button> buttons;
    RECT headerRc{}, urlRc{};
    int height = 0;
    int hot = -1;
    int pressed = -1;
    bool busy = false;
    bool tracking = false;
};

HINSTANCE g_instance = nullptr;
PopupHandler g_handler;
std::vector<std::unique_ptr<Popup>> g_popups;  // index 0 is the lowest on screen
HFONT g_font = nullptr;
HFONT g_glyphFont = nullptr;  // close glyph; alive while any popup is

bool EnsureFonts()
{
    if (g_font && g_glyphFont) return true;
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) return false;
    if (!g_font) g_font = CreateFontIndirectW(&ncm.lfMessageFont);
    LOGFONTW glyph = ncm.lfMessageFont;
    wcscpy_s(glyph.lfFaceName, L"Segoe MDL2 Assets");
    if (!g_glyphFont) g_glyphFont = CreateFontIndirectW(&glyph);
    return g_font && g_glyphFont;
}

void ReleaseFonts()
{
    if (g_font) DeleteObject(g_font);
    if (g_glyphFont) DeleteObject(g_glyphFont);
    g_font = g_glyphFont = nullptr;
}

Popup* Find(uint64_t id)
{
    for (const auto& p : g_popups)
        if (p->id == id) return p.get();
    return nullptr;
}

RECT WorkArea()
{
    RECT wa{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0))
        wa = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    return wa;
}

COLORREF Blend(COLORREF a, COLORREF b, int percentB)
{
    const auto mix = [percentB](int x, int y) { return (x * (100 - percentB) + y * percentB) / 100; };
    return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)), mix(GetBValue(a), GetBValue(b)));
}

COLORREF LinkColor(bool dark) { return dark ? RGB(138, 180, 248) : RGB(0, 95, 184); }

void Layout(Popup& p, int width)
{
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, g_font);
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    const int line = tm.tmHeight;
    const int pad = Scaled(kPad);

    const int closeSize = Scaled(24);
    RECT close{width - Scaled(8) - closeSize, Scaled(8), width - Scaled(8), Scaled(8) + closeSize};
    const int textLeft = pad;
    const int textRight = close.left - Scaled(4);
    const int top = Scaled(10);
    int bottom = 0;

    if (p.message) {
        RECT calc{textLeft, top, textRight, top};
        DrawTextW(dc, p.header.c_str(), static_cast<int>(p.header.size()), &calc,
                  DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        p.headerRc = {textLeft, top, textRight, std::max<LONG>(calc.bottom, top + line)};
        bottom = std::max(p.headerRc.bottom, close.bottom);
    } else {
        p.headerRc = {textLeft, top, textRight, top + line};
        p.urlRc = {textLeft, p.headerRc.bottom + Scaled(2), textRight, p.headerRc.bottom + Scaled(2) + line};
        const int buttonTop = std::max(p.urlRc.bottom, close.bottom) + Scaled(8);
        const int buttonBottom = buttonTop + line + Scaled(10);

        std::vector<int> widths;
        int fixed = 0;
        int count = 0;
        for (const Button& b : p.buttons) {
            if (b.look == Look::Close) {
                widths.push_back(0);
                continue;
            }
            SIZE sz{};
            GetTextExtentPoint32W(dc, b.text.c_str(), static_cast<int>(b.text.size()), &sz);
            widths.push_back(sz.cx + Scaled(24));
            if (b.look != Look::Primary) fixed += widths.back();
            ++count;
        }
        const int available = width - 2 * pad - std::max(0, count - 1) * Scaled(kGap);
        int x = pad;
        for (size_t i = 0; i < p.buttons.size(); ++i) {
            Button& b = p.buttons[i];
            if (b.look == Look::Close) continue;
            int w = widths[i];
            if (b.look == Look::Primary) w = std::max(Scaled(48), std::min(w, available - fixed));
            b.rc = {x, buttonTop, x + w, buttonBottom};
            x += w + Scaled(kGap);
        }
        bottom = buttonBottom;
    }
    for (Button& b : p.buttons)
        if (b.look == Look::Close) b.rc = close;
    p.height = bottom + pad;

    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
}

void Restack()
{
    const RECT wa = WorkArea();
    const int margin = Scaled(kMargin);
    int bottom = wa.bottom - margin;
    for (const auto& p : g_popups) {
        RECT rc{};
        GetWindowRect(p->hwnd, &rc);
        const int top = bottom - (rc.bottom - rc.top);
        SetWindowPos(p->hwnd, nullptr, wa.right - margin - (rc.right - rc.left), top, 0, 0,
                     SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE);
        bottom = top - margin;
    }
}

void FillColor(HDC dc, const RECT& rc, COLORREF color)
{
    HBRUSH br = CreateSolidBrush(color);
    FillRect(dc, &rc, br);
    DeleteObject(br);
}

void FillRounded(HDC dc, const RECT& rc, COLORREF color)
{
    HBRUSH br = CreateSolidBrush(color);
    HGDIOBJ oldBrush = SelectObject(dc, br);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, rc.left, rc.top, rc.right + 1, rc.bottom + 1, Scaled(6), Scaled(6));
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(br);
}

void PaintButton(const Popup& p, HDC dc, int index)
{
    const Button& b = p.buttons[static_cast<size_t>(index)];
    const Palette& pal = p.palette;
    const bool hot = !p.busy && p.hot == index;
    const bool down = hot && p.pressed == index;

    COLORREF fg = pal.text;
    if (p.busy) {
        fg = pal.dim;
        if (b.look != Look::Close) FillRounded(dc, b.rc, pal.hover);
    } else if (b.look == Look::Primary) {
        fg = kWhite;
        FillRounded(dc, b.rc, down ? Blend(kAccent, kBlack, 15) : hot ? Blend(kAccent, kWhite, 15) : kAccent);
    } else if (b.look == Look::Secondary) {
        FillRounded(dc, b.rc, down ? Blend(pal.hover, pal.text, 24) : hot ? Blend(pal.hover, pal.text, 12) : pal.hover);
    } else if (hot) {
        FillRounded(dc, b.rc, down ? Blend(pal.hover, pal.text, 12) : pal.hover);
    }

    SetTextColor(dc, fg);
    RECT tr = b.rc;
    if (b.look == Look::Close) {
        SelectObject(dc, g_glyphFont);
        DrawTextW(dc, L"\uE8BB", 1, &tr, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
        SelectObject(dc, g_font);
    } else {
        InflateRect(&tr, -Scaled(10), 0);
        DrawTextW(dc, b.text.c_str(), static_cast<int>(b.text.size()), &tr,
                  DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
}

void Paint(const Popup& p, HDC dc, const RECT& client)
{
    const Palette& pal = p.palette;
    FillColor(dc, client, pal.back);
    HBRUSH edge = CreateSolidBrush(pal.separator);
    FrameRect(dc, &client, edge);
    DeleteObject(edge);

    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(dc, g_font);
    SetTextColor(dc, pal.text);
    RECT hr = p.headerRc;
    DrawTextW(dc, p.header.c_str(), static_cast<int>(p.header.size()), &hr,
              DT_NOPREFIX | (p.message ? DT_WORDBREAK : DT_SINGLELINE | DT_END_ELLIPSIS));
    if (!p.message) {
        SetTextColor(dc, LinkColor(p.dark));
        RECT ur = p.urlRc;
        DrawTextW(dc, p.url.c_str(), static_cast<int>(p.url.size()), &ur, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    for (int i = 0; i < static_cast<int>(p.buttons.size()); ++i) PaintButton(p, dc, i);
    SelectObject(dc, oldFont);
}

void OnPaint(const Popup& p, HWND hwnd)
{
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT client{};
    GetClientRect(hwnd, &client);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = mem ? CreateCompatibleBitmap(dc, client.right, client.bottom) : nullptr;
    if (bmp) {
        HGDIOBJ old = SelectObject(mem, bmp);
        Paint(p, mem, client);
        BitBlt(dc, 0, 0, client.right, client.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
    } else {
        Paint(p, dc, client);
    }
    if (mem) DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

int ButtonAt(const Popup& p, LPARAM lParam)
{
    const POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
    for (int i = 0; i < static_cast<int>(p.buttons.size()); ++i)
        if (PtInRect(&p.buttons[static_cast<size_t>(i)].rc, pt)) return i;
    return -1;
}

void ClearPressed(Popup& p)
{
    if (p.pressed < 0) return;
    p.pressed = -1;
    if (GetCapture() == p.hwnd) ReleaseCapture();
    InvalidateRect(p.hwnd, nullptr, FALSE);
}

LRESULT CALLBACK PopupProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    auto* p = reinterpret_cast<Popup*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!p) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        OnPaint(*p, hwnd);
        return 0;
    case WM_MOUSEMOVE: {
        // A background window may never see the button-up of a drag that ended in another app.
        if (!(wParam & MK_LBUTTON)) ClearPressed(*p);
        if (!p->tracking) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            p->tracking = TrackMouseEvent(&tme) != FALSE;
        }
        const int hot = p->busy ? -1 : ButtonAt(*p, lParam);
        if (hot != p->hot) {
            p->hot = hot;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        p->tracking = false;
        if (p->hot >= 0) {
            p->hot = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (!p->busy) {
            p->pressed = ButtonAt(*p, lParam);
            if (p->pressed >= 0) {
                p->hot = p->pressed;
                SetCapture(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP: {
        if (p->pressed < 0) return 0;
        const int pressed = p->pressed;
        const int index = ButtonAt(*p, lParam);
        ClearPressed(*p);
        if (index != pressed || p->busy) return 0;
        const uint64_t id = p->id;
        const PopupAction action = p->buttons[static_cast<size_t>(index)].action;
        // The handler may destroy this popup: nothing below may touch p.
        const PopupHandler handler = g_handler;
        if (handler) handler(id, action);
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (p->pressed >= 0) {
            p->pressed = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_CANCELMODE:
        ClearPressed(*p);
        break;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

HWND CreateUrlTip(Popup& p)
{
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_WIN95_CLASSES};
    InitCommonControlsEx(&icc);
    HWND tip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                               WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                               CW_USEDEFAULT, p.hwnd, nullptr, g_instance, nullptr);
    if (!tip) return nullptr;
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_SUBCLASS;
    ti.hwnd = p.hwnd;
    ti.uId = kUrlToolId;
    ti.rect = p.urlRc;
    ti.lpszText = p.url.data();
    SendMessageW(tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    SendMessageW(tip, TTM_SETMAXTIPWIDTH, 0, Scaled(600));
    return tip;
}

void DestroyPopup(Popup& p)
{
    if (p.tip) {
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.hwnd = p.hwnd;
        ti.uId = kUrlToolId;
        SendMessageW(p.tip, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
        DestroyWindow(p.tip);
        p.tip = nullptr;
    }
    if (p.hwnd) DestroyWindow(p.hwnd);
    p.hwnd = nullptr;
}

PopupShowResult Show(std::unique_ptr<Popup> popup)
{
    if (g_popups.size() >= kMaxPopups) return PopupShowResult::Full;
    if (!EnsureFonts()) {
        if (g_popups.empty()) ReleaseFonts();
        return PopupShowResult::Failed;
    }
    Popup& p = *popup;
    p.dark = IsAppDarkMode();
    p.palette = PaletteFor(p.dark);
    const RECT wa = WorkArea();
    const int width = std::min(Scaled(kWidth), static_cast<int>(wa.right - wa.left) - 2 * Scaled(kMargin));
    Layout(p, width);

    p.hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClassName, L"Choose Browser",
                             WS_POPUP, 0, 0, width, p.height, nullptr, nullptr, g_instance, &p);
    if (!p.hwnd) {
        if (g_popups.empty()) ReleaseFonts();
        return PopupShowResult::Failed;
    }
    if (!p.message) p.tip = CreateUrlTip(p);
    g_popups.push_back(std::move(popup));
    Restack();
    ShowWindow(p.hwnd, SW_SHOWNOACTIVATE);
    return PopupShowResult::Shown;
}

}  // namespace

bool PopupRegisterClass(HINSTANCE instance)
{
    g_instance = instance;
    WNDCLASSW wc{};
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = PopupProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    return RegisterClassW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

void PopupSetHandler(PopupHandler handler) { g_handler = std::move(handler); }

PopupShowResult PopupShow(uint64_t linkId, const PopupModel& model, const std::wstring& url)
{
    auto p = std::make_unique<Popup>();
    p->id = linkId;
    p->header = model.header;
    p->url = url;
    if (model.main != PopupMain::None) p->buttons.push_back({PopupAction::Main, Look::Primary, model.mainText});
    p->buttons.push_back({PopupAction::Other, Look::Secondary, L"Other…"});
    if (model.showDiscard) p->buttons.push_back({PopupAction::Discard, Look::Secondary, L"Discard"});
    p->buttons.push_back({PopupAction::Close, Look::Close, std::wstring()});
    return Show(std::move(p));
}

PopupShowResult PopupShowMessage(uint64_t linkId, const std::wstring& text)
{
    auto p = std::make_unique<Popup>();
    p->id = linkId;
    p->header = text;
    p->message = true;
    p->buttons.push_back({PopupAction::Close, Look::Close, std::wstring()});
    return Show(std::move(p));
}

void PopupSetBusy(uint64_t linkId, bool busy)
{
    Popup* p = Find(linkId);
    if (!p || p->busy == busy) return;
    p->busy = busy;
    ClearPressed(*p);
    p->hot = -1;
    InvalidateRect(p->hwnd, nullptr, FALSE);
}

void PopupClose(uint64_t linkId)
{
    const auto it = std::find_if(g_popups.begin(), g_popups.end(), [linkId](const auto& p) { return p->id == linkId; });
    if (it == g_popups.end()) return;
    std::unique_ptr<Popup> popup = std::move(*it);
    g_popups.erase(it);
    DestroyPopup(*popup);
    Restack();
    if (g_popups.empty()) ReleaseFonts();
}

size_t PopupCount() { return g_popups.size(); }

std::optional<POINT> PopupAnchor(uint64_t linkId)
{
    const Popup* p = Find(linkId);
    RECT rc{};
    if (!p || !GetWindowRect(p->hwnd, &rc)) return std::nullopt;
    return POINT{rc.left, rc.top};
}
