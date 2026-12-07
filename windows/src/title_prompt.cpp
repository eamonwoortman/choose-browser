#include "title_prompt.h"

#include "resource.h"
#include "text.h"
#include "theme.h"

namespace {

struct PromptState {
    std::wstring text;
};

void UpdateOk(HWND hwnd)
{
    wchar_t buf[1024];
    GetDlgItemTextW(hwnd, IDC_TP_TITLE, buf, 1024);
    EnableWindow(GetDlgItem(hwnd, IDOK), !Trim(buf).empty());
}

INT_PTR CALLBACK PromptProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    auto* state = reinterpret_cast<PromptState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_INITDIALOG:
        state = reinterpret_cast<PromptState*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        ApplyDarkTitleBar(hwnd);
        SetDlgItemTextW(hwnd, IDC_TP_TITLE, state->text.c_str());
        SendDlgItemMessageW(hwnd, IDC_TP_TITLE, EM_SETSEL, 0, -1);
        UpdateOk(hwnd);
        SetFocus(GetDlgItem(hwnd, IDC_TP_TITLE));
        return FALSE;
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_TP_TITLE:
            if (HIWORD(wParam) == EN_CHANGE) UpdateOk(hwnd);
            return TRUE;
        case IDOK: {
            wchar_t buf[1024];
            GetDlgItemTextW(hwnd, IDC_TP_TITLE, buf, 1024);
            const std::wstring trimmed = Trim(buf);
            if (trimmed.empty()) return TRUE;
            state->text = trimmed;
            EndDialog(hwnd, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

} // namespace

std::optional<std::wstring> PromptWindowTitle(HWND owner, const std::wstring& title)
{
    PromptState state{title};
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_TITLE_PROMPT), owner, PromptProc,
                        reinterpret_cast<LPARAM>(&state)) != IDOK)
        return std::nullopt;
    return state.text;
}
