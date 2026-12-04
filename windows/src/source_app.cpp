#include "source_app.h"

#include <tlhelp32.h>

#include <algorithm>
#include <memory>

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

std::wstring ExeNameOfProcess(DWORD pid) {
    UniqueHandle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!process) return {};
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        DWORD size = static_cast<DWORD>(path.size());
        if (QueryFullProcessImageNameW(process.get(), 0, path.data(), &size)) {
            path.resize(size);
            break;
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || path.size() >= 32768) return {};
        path.resize(path.size() * 2);
    }
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool CreationTime(HANDLE process, FILETIME& out) {
    FILETIME exitTime{}, kernel{}, user{};
    return GetProcessTimes(process, &out, &exitTime, &kernel, &user) != 0;
}

bool EarlierOrEqual(const FILETIME& a, const FILETIME& b) {
    ULARGE_INTEGER x{}, y{};
    x.LowPart = a.dwLowDateTime;
    x.HighPart = a.dwHighDateTime;
    y.LowPart = b.dwLowDateTime;
    y.HighPart = b.dwHighDateTime;
    return x.QuadPart <= y.QuadPart;
}

// Parent PID via toolhelp, or 0 when unknown or when the PID looks reused (parent created after us).
DWORD ParentPid() {
    DWORD self = GetCurrentProcessId();
    UniqueHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snap.get() == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    DWORD parent = 0;
    for (BOOL ok = Process32FirstW(snap.get(), &entry); ok; ok = Process32NextW(snap.get(), &entry)) {
        if (entry.th32ProcessID == self) {
            parent = entry.th32ParentProcessID;
            break;
        }
    }
    if (parent == 0) return 0;

    UniqueHandle parentProcess(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, parent));
    if (!parentProcess) return 0;
    FILETIME parentCreated{}, ownCreated{};
    if (!CreationTime(parentProcess.get(), parentCreated) || !CreationTime(GetCurrentProcess(), ownCreated)) return 0;
    return EarlierOrEqual(parentCreated, ownCreated) ? parent : 0;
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

}  // namespace

SourceContext SourceFromParentProcess() {
    SourceContext source;
    DWORD parent = ParentPid();
    if (parent == 0) return source;
    source.exe = ExeNameOfProcess(parent);

    HWND fg = GetForegroundWindow();
    if (fg) {
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        if (pid == parent) source.title = WindowTitle(fg);
    }
    if (source.title.empty()) {
        FindFirstData data{parent, {}};
        EnumWindows(FindFirstTitled, reinterpret_cast<LPARAM>(&data));
        source.title = std::move(data.title);
    }
    return source;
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
