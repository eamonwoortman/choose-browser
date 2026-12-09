#include <windows.h>
#include <shellapi.h>

#include <string>

#include "app.h"
#include "launch_kind.h"
#include "registration.h"
#include "settings.h"
#include "source_app.h"
#include "url.h"

namespace {

constexpr wchar_t kInstanceMutex[] = L"Local\\ChooseBrowser.Instance";
constexpr wchar_t kSingleArgument[] = L"--single-argument";

enum class Mode { Resident, Background, Open, Unregister };

struct Command {
    Mode mode = Mode::Resident;
    std::wstring url;  // Open: raw text, validated later
};

bool IsSpace(wchar_t c) { return c == L' ' || c == L'\t'; }

// The part of the command line after the program name (quoted or not).
std::wstring_view ArgumentTail(std::wstring_view line)
{
    size_t i = 0;
    while (i < line.size() && IsSpace(line[i])) ++i;
    if (i < line.size() && line[i] == L'"') {
        size_t end = line.find(L'"', i + 1);
        i = end == std::wstring_view::npos ? line.size() : end + 1;
    } else {
        while (i < line.size() && !IsSpace(line[i])) ++i;
    }
    while (i < line.size() && IsSpace(line[i])) ++i;
    return line.substr(i);
}

Command ParseCommandLine()
{
    Command cmd;
    std::wstring_view tail = ArgumentTail(GetCommandLineW());
    if (tail.empty()) return cmd;

    const std::wstring_view flag = kSingleArgument;
    if (tail.substr(0, flag.size()) == flag && (tail.size() == flag.size() || IsSpace(tail[flag.size()]))) {
        std::wstring_view rest = tail.substr(flag.size());
        if (!rest.empty()) rest.remove_prefix(1);  // exactly one separator; the rest is verbatim
        cmd.mode = Mode::Open;
        cmd.url.assign(rest);
        return cmd;
    }

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        if (argc >= 2) {
            const std::wstring first = argv[1];
            if (first == L"--background") cmd.mode = Mode::Background;
            else if (first == L"--unregister") cmd.mode = Mode::Unregister;
            else {
                cmd.mode = Mode::Open;
                cmd.url = first;
            }
        }
        LocalFree(argv);
    }
    return cmd;
}

IpcMessage BuildOpenMessage(const std::wstring& url, const LaunchSignals& signals)
{
    IpcMessage m;
    m.command = IpcCommand::Open;
    m.flags = LaunchFlags(signals);
    m.url = url;
    SourceContext source = SourceFromLaunch(signals);
    m.sourceExe = std::move(source.exe);
    m.sourceTitle = std::move(source.title);
    return m;
}

int Unregister()
{
    RegistryRoot root;
    UnregisterApp(root);
    const std::wstring path = DefaultSettingsPath();
    LoadResult loaded = LoadSettings(path);
    loaded.settings.registered = false;
    SaveSettings(path, loaded.settings);
    return 0;
}

int RunOneShot(HINSTANCE instance, IpcMessage message)
{
    AppOptions options;
    options.resident = false;
    if (!AppInit(instance, options)) return 1;
    AppEnqueueLink(std::move(message));
    int code = AppRun();
    AppShutdown();
    return code;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    LaunchSignals signals = SampleLaunchSignals();
    Command cmd = ParseCommandLine();
    if (cmd.mode != Mode::Open) CloseLaunchSignals(signals);
    if (cmd.mode == Mode::Unregister) return Unregister();

    IpcMessage link;
    if (cmd.mode == Mode::Open) {
        if (!ParseWebUrl(cmd.url)) {
            CloseLaunchSignals(signals);
            return 0;  // dropped silently
        }
        link = BuildOpenMessage(cmd.url, signals);
        CloseLaunchSignals(signals);
    }

    HANDLE mutex = CreateMutexW(nullptr, FALSE, kInstanceMutex);
    const bool alreadyRunning = mutex && GetLastError() == ERROR_ALREADY_EXISTS;

    if (alreadyRunning) {
        int code = 0;
        if (cmd.mode == Mode::Open) {
            if (!SendToResident(link)) code = RunOneShot(instance, std::move(link));
        } else if (cmd.mode == Mode::Resident) {
            IpcMessage settings;
            settings.command = IpcCommand::Settings;
            SendToResident(settings);
        }
        CloseHandle(mutex);
        return code;
    }

    AppOptions options;
    options.background = cmd.mode == Mode::Background;
    options.automaticLink = cmd.mode == Mode::Open && (link.flags & kIpcFlagAutomatic);
    if (!AppInit(instance, options)) {
        if (mutex) CloseHandle(mutex);
        return 1;
    }
    if (cmd.mode == Mode::Open) AppEnqueueLink(std::move(link));
    int code = AppRun();
    AppShutdown();
    if (mutex) CloseHandle(mutex);
    return code;
}
