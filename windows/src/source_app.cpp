#include "source_app.h"

#include <algorithm>
#include <memory>

#include "launch_kind.h"
#include "text.h"

namespace {

struct HandleCloser {
    void operator()(HANDLE h) const {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
};
using UniqueHandle = std::unique_ptr<void, HandleCloser>;

std::wstring WindowTitle(HWND hwnd) {
    int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) return {};
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    int n = GetWindowTextW(hwnd, buf.data(), len + 1);
    buf.resize(n > 0 ? static_cast<size_t>(n) : 0);
    return Trim(buf);
}

std::wstring ImagePathOfProcess(HANDLE process) {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        DWORD size = static_cast<DWORD>(path.size());
        if (QueryFullProcessImageNameW(process, 0, path.data(), &size)) {
            path.resize(size);
            return path;
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || path.size() >= 32768) return {};
        path.resize(path.size() * 2);
    }
}

std::wstring FileNameOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring ExeNameOfProcess(DWORD pid) {
    UniqueHandle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!process) return {};
    std::wstring path = ImagePathOfProcess(process.get());
    return FileNameOf(path);
}

bool IsTitledTopLevel(HWND hwnd) {
    return IsWindowVisible(hwnd) && GetWindow(hwnd, GW_OWNER) == nullptr && GetWindowTextLengthW(hwnd) > 0;
}

struct FindFirstData {
    DWORD pid;
    std::wstring title;
};

BOOL CALLBACK FindFirstTitled(HWND hwnd, LPARAM lp) {
    auto* data = reinterpret_cast<FindFirstData*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != data->pid || !IsTitledTopLevel(hwnd)) return TRUE;
    std::wstring title = WindowTitle(hwnd);
    if (title.empty()) return TRUE;
    data->title = std::move(title);
    return FALSE;
}

bool IsTaskbarWindow(HWND hwnd) {
    wchar_t cls[64]{};
    GetClassNameW(hwnd, cls, static_cast<int>(std::size(cls)));
    return IEquals(cls, L"Shell_TrayWnd") || IEquals(cls, L"Shell_SecondaryTrayWnd") ||
           IEquals(cls, L"NotifyIconOverflowWindow") || IEquals(cls, L"TopLevelWindowForOverflowXamlIsland");
}

BOOL CALLBACK CollectExeNames(HWND hwnd, LPARAM lp) {
    if (!IsTitledTopLevel(hwnd)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId()) return TRUE;
    std::wstring exe = ExeNameOfProcess(pid);
    if (!exe.empty()) reinterpret_cast<std::vector<std::wstring>*>(lp)->push_back(std::move(exe));
    return TRUE;
}

// Title of the terminal hosting the process's console, or empty. Only for the launcher, which has no console of
// its own; AttachConsole fails (and we skip) if it somehow does.
std::wstring ConsoleHostTitle(DWORD pid) {
    if (!AttachConsole(pid)) return {};
    std::wstring title;
    HWND console = GetConsoleWindow();
    if (console) {
        HWND owner = GetAncestor(console, GA_ROOTOWNER);
        title = WindowTitle(owner ? owner : console);
    }
    FreeConsole();
    return title;
}

SourceContext ClaudeFallbackSource() {
    SourceContext source;
    wchar_t buf[32]{};
    DWORD n = GetEnvironmentVariableW(L"CLAUDE_PID", buf, static_cast<DWORD>(std::size(buf)));
    if (n == 0 || n >= std::size(buf)) return source;
    wchar_t* end = nullptr;
    unsigned long pid = wcstoul(buf, &end, 10);
    if (pid == 0 || *end != L'\0') return source;
    UniqueHandle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid)));
    if (!process) return source;
    if (!ClaudeFallbackOk(WaitForSingleObject(process.get(), 0), ImagePathOfProcess(process.get()),
                          CreatedNoLaterThanSelf(process.get())))
        return source;
    source.exe = L"claude.exe";
    source.title = ConsoleHostTitle(static_cast<DWORD>(pid));
    return source;
}

}  // namespace

SourceContext SourceFromLaunch(const LaunchSignals& s) {
    SourceContext source;
    if (s.parentAlive && s.parent) {
        source.exe = FileNameOf(ImagePathOfProcess(s.parent));
        HWND fg = GetForegroundWindow();
        if (fg) {
            DWORD pid = 0;
            GetWindowThreadProcessId(fg, &pid);
            if (pid == s.parentPid) source.title = WindowTitle(fg);
        }
        if (source.title.empty()) {
            FindFirstData data{s.parentPid, {}};
            EnumWindows(FindFirstTitled, reinterpret_cast<LPARAM>(&data));
            source.title = std::move(data.title);
        }
        return source;
    }
    return ClaudeFallbackSource();
}

SourceContext SourceFromWindow(HWND hwnd) {
    SourceContext source;
    if (!hwnd) return source;
    HWND root = GetAncestor(hwnd, GA_ROOT);
    if (root) hwnd = root;
    if (IsTaskbarWindow(hwnd)) return source;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) return source;
    source.exe = ExeNameOfProcess(pid);
    source.title = WindowTitle(hwnd);
    return source;
}

std::vector<std::wstring> RunningAppExeNames() {
    std::vector<std::wstring> names;
    EnumWindows(CollectExeNames, reinterpret_cast<LPARAM>(&names));
    std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) {
        return NaturalCompare(a, b) < 0;
    });
    names.erase(std::unique(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) {
                    return IEquals(a, b);
                }),
                names.end());
    return names;
}
