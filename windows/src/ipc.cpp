#include "ipc.h"

#include <windows.h>

#include <vector>

namespace {

constexpr size_t kFieldCount = 5;
constexpr DWORD kRetryIntervalMs = 50;
constexpr DWORD kRetryWindowMs = 2000;
constexpr UINT kSendTimeoutMs = 3000;

std::wstring Sanitize(const std::wstring& s)
{
    std::wstring r = s;
    for (auto& c : r)
        if (c == L'\0') c = L' ';
    return r;
}

bool ParseFlags(const std::wstring& s, unsigned& out)
{
    if (s.empty() || s.size() > 10) return false;
    unsigned long long v = 0;
    for (wchar_t c : s) {
        if (c < L'0' || c > L'9') return false;
        v = v * 10 + (c - L'0');
    }
    if (v > 0xFFFFFFFFull) return false;
    out = static_cast<unsigned>(v);
    return true;
}

HWND FindResident()
{
    DWORD waited = 0;
    for (;;) {
        HWND h = FindWindowExW(HWND_MESSAGE, nullptr, kReceiverClass, nullptr);
        if (h) return h;
        if (waited >= kRetryWindowMs) return nullptr;
        Sleep(kRetryIntervalMs);
        waited += kRetryIntervalMs;
    }
}

} // namespace

std::optional<std::wstring> EncodePayload(const IpcMessage& m)
{
    std::wstring out = m.command == IpcCommand::Settings ? L"settings" : L"open";
    out += L'\0';
    out += std::to_wstring(m.flags);
    out += L'\0';
    out += Sanitize(m.url);
    out += L'\0';
    out += Sanitize(m.sourceExe);
    out += L'\0';
    out += Sanitize(m.sourceTitle);
    if (out.size() * sizeof(wchar_t) > kIpcMaxBytes) return std::nullopt;
    return out;
}

std::optional<IpcMessage> DecodePayload(unsigned long dwData, const void* data, size_t cbData)
{
    if (dwData != kIpcMagic) return std::nullopt;
    if (!data || cbData == 0 || (cbData & 1) != 0 || cbData > kIpcMaxBytes) return std::nullopt;

    const wchar_t* p = static_cast<const wchar_t*>(data);
    size_t n = cbData / sizeof(wchar_t);
    std::vector<std::wstring> fields(1);
    for (size_t i = 0; i < n; ++i) {
        if (p[i] == L'\0') fields.emplace_back();
        else fields.back() += p[i];
    }
    if (fields.size() != kFieldCount) return std::nullopt;

    IpcMessage m;
    if (fields[0] == L"open") m.command = IpcCommand::Open;
    else if (fields[0] == L"settings") m.command = IpcCommand::Settings;
    else return std::nullopt;
    if (!ParseFlags(fields[1], m.flags)) return std::nullopt;
    m.url = std::move(fields[2]);
    m.sourceExe = std::move(fields[3]);
    m.sourceTitle = std::move(fields[4]);
    return m;
}

bool SendToResident(const IpcMessage& m)
{
    auto payload = EncodePayload(m);
    if (!payload) return false;

    HWND target = FindResident();
    if (!target) return false;

    DWORD pid = 0;
    GetWindowThreadProcessId(target, &pid);
    if (pid) AllowSetForegroundWindow(pid);

    COPYDATASTRUCT cds{};
    cds.dwData = kIpcMagic;
    cds.cbData = static_cast<DWORD>(payload->size() * sizeof(wchar_t));
    cds.lpData = payload->data();

    DWORD_PTR result = 0;
    LRESULT ok = SendMessageTimeoutW(target, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds),
                                     SMTO_ABORTIFHUNG, kSendTimeoutMs, &result);
    return ok != 0;
}
