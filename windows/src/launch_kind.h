#pragma once
#include <windows.h>

#include <string_view>

struct LaunchSignals {
    bool shift = false;
    bool agentMarker = false;      // CLAUDECODE or CLAUDE_CODE_ENTRYPOINT set
    bool parentAlive = false;      // false: no parent, open failed, exited, WAIT_FAILED, or PID reused
    bool foregroundRights = false; // AllowSetForegroundWindow(GetCurrentProcessId())
    bool idleGuard = false;        // idle ms >= lock timeout; false when the timeout is 0 or either call fails
    DWORD parentPid = 0;           // set only when parentAlive
    HANDLE parent = nullptr;       // SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, kept open until the source is read
};

// Spec section 1 order: agent marker, parent gone, no foreground rights, idle guard.
bool IsAutomatic(const LaunchSignals& s);
// kIpcFlagAutomatic, or kIpcFlagShift only when not automatic.
unsigned LaunchFlags(const LaunchSignals& s);

// Win32; call as the first statement of wWinMain.
LaunchSignals SampleLaunchSignals();
void CloseLaunchSignals(LaunchSignals& s);

// True when the process was created no later than this process.
bool CreatedNoLaterThanSelf(HANDLE process);

bool IsClaudeImage(std::wstring_view path);

// Pure decisions over raw API outcomes.
bool IdleGuardFrom(bool lastInputOk, DWORD idleMs, bool timeoutOk, DWORD lockTimeoutMs);
bool ProcessAliveFrom(DWORD waitResult, bool createdNoLaterThanSelf);
bool ClaudeFallbackOk(DWORD waitResult, std::wstring_view imagePath, bool createdBeforeSelf);
