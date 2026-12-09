#include "launch_kind.h"

#include <tlhelp32.h>

#include <memory>

#include "ipc.h"
#include "text.h"

namespace {

constexpr const wchar_t* kAgentMarkers[] = {L"CLAUDECODE", L"CLAUDE_CODE_ENTRYPOINT"};

struct HandleCloser {
    void operator()(HANDLE h) const {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
};
using UniqueHandle = std::unique_ptr<void, HandleCloser>;

bool EnvSet(const wchar_t* name) { return GetEnvironmentVariableW(name, nullptr, 0) > 0; }

bool AnyAgentMarker() {
    for (const wchar_t* name : kAgentMarkers) {
        if (EnvSet(name)) return true;
    }
    return false;
}

DWORD ParentPidFromSnapshot() {
    DWORD self = GetCurrentProcessId();
    UniqueHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snap.get() == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snap.get(), &entry); ok; ok = Process32NextW(snap.get(), &entry)) {
        if (entry.th32ProcessID == self) return entry.th32ParentProcessID;
    }
    return 0;
}

void FindParent(LaunchSignals& s) {
    DWORD pid = ParentPidFromSnapshot();
    if (pid == 0) return;
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return;
    if (!ProcessAliveFrom(WaitForSingleObject(h, 0), CreatedNoLaterThanSelf(h))) {
        CloseHandle(h);
        return;
    }
    s.parent = h;
    s.parentPid = pid;
    s.parentAlive = true;
}

bool SampleIdleGuard() {
    LASTINPUTINFO lii{};
    lii.cbSize = sizeof(lii);
    bool lastInputOk = GetLastInputInfo(&lii) != 0;
    DWORD idle = GetTickCount() - lii.dwTime;
    DWORD timeout = 0;
    bool timeoutOk = SystemParametersInfoW(SPI_GETFOREGROUNDLOCKTIMEOUT, 0, &timeout, 0) != 0;
    return IdleGuardFrom(lastInputOk, idle, timeoutOk, timeout);
}

}  // namespace

bool IsAutomatic(const LaunchSignals& s) {
    return s.agentMarker || !s.parentAlive || !s.foregroundRights || s.idleGuard;
}

unsigned LaunchFlags(const LaunchSignals& s) {
    return IsAutomatic(s) ? kIpcFlagAutomatic : (s.shift ? kIpcFlagShift : 0);
}

LaunchSignals SampleLaunchSignals() {
    LaunchSignals s;
    s.shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    s.foregroundRights = AllowSetForegroundWindow(GetCurrentProcessId()) != 0;
    s.agentMarker = AnyAgentMarker();
    FindParent(s);
    s.idleGuard = SampleIdleGuard();
    return s;
}

void CloseLaunchSignals(LaunchSignals& s) {
    if (s.parent) CloseHandle(s.parent);
    s.parent = nullptr;
}

bool CreatedNoLaterThanSelf(HANDLE process) {
    FILETIME created{}, own{}, exitTime{}, kernel{}, user{};
    if (!GetProcessTimes(process, &created, &exitTime, &kernel, &user)) return false;
    if (!GetProcessTimes(GetCurrentProcess(), &own, &exitTime, &kernel, &user)) return false;
    ULARGE_INTEGER a{}, b{};
    a.LowPart = created.dwLowDateTime;
    a.HighPart = created.dwHighDateTime;
    b.LowPart = own.dwLowDateTime;
    b.HighPart = own.dwHighDateTime;
    return a.QuadPart <= b.QuadPart;
}

bool IsClaudeImage(std::wstring_view path) {
    size_t slash = path.find_last_of(L"\\/");
    std::wstring_view name = slash == std::wstring_view::npos ? path : path.substr(slash + 1);
    return IEquals(name, L"claude.exe");
}

bool IdleGuardFrom(bool lastInputOk, DWORD idleMs, bool timeoutOk, DWORD lockTimeoutMs) {
    return lastInputOk && timeoutOk && lockTimeoutMs > 0 && idleMs >= lockTimeoutMs;
}

bool ProcessAliveFrom(DWORD waitResult, bool createdNoLaterThanSelf) {
    return waitResult == WAIT_TIMEOUT && createdNoLaterThanSelf;
}

bool ClaudeFallbackOk(DWORD waitResult, std::wstring_view imagePath, bool createdBeforeSelf) {
    return waitResult == WAIT_TIMEOUT && createdBeforeSelf && IsClaudeImage(imagePath);
}
