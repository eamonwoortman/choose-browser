#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

constexpr unsigned long kIpcMagic = 0x43420001;
constexpr size_t kIpcMaxBytes = 64 * 1024;
constexpr unsigned kIpcFlagShift = 1;
constexpr unsigned kIpcFlagAutomatic = 2;
constexpr wchar_t kReceiverClass[] = L"ChooseBrowser.Receiver";

enum class IpcCommand { Open, Settings };

struct IpcMessage {
    IpcCommand command = IpcCommand::Open;
    unsigned flags = 0;
    std::wstring url;
    std::wstring sourceExe;
    std::wstring sourceTitle;
};

// Returns nullopt when the payload would exceed kIpcMaxBytes. Embedded NULs in fields are replaced by spaces.
std::optional<std::wstring> EncodePayload(const IpcMessage& m);
std::optional<IpcMessage> DecodePayload(unsigned long dwData, const void* data, size_t cbData);

// Finds the resident receiver window (50 ms retry for up to 2 s), grants it foreground rights and sends the
// message with SendMessageTimeoutW (3 s, SMTO_ABORTIFHUNG). False means the caller must handle the link itself.
bool SendToResident(const IpcMessage& m);
