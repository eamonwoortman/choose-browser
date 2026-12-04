#include "browsers.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <map>

#include "text.h"

namespace fs = std::filesystem;

const wchar_t* BrowserName(Browser b)
{
    switch (b) {
    case Browser::Chrome: return L"Chrome";
    case Browser::Edge: return L"Edge";
    default: return L"Firefox";
    }
}

static const wchar_t* IdPrefix(Browser b)
{
    switch (b) {
    case Browser::Chrome: return L"chrome";
    case Browser::Edge: return L"edge";
    default: return L"firefox";
    }
}

static void ApplyDuplicateLabels(std::vector<Destination>& v)
{
    std::map<std::wstring, int> counts;
    for (auto& d : v) ++counts[d.name];
    for (auto& d : v) {
        d.duplicateName = counts[d.name] > 1;
        d.label = d.duplicateName ? d.name + L" — " + d.profileDir : d.name;
    }
}

std::vector<Destination> MakeDestinations(Browser b, const fs::path& exe, const std::vector<ChromiumProfile>& profiles)
{
    std::vector<Destination> out;
    for (const auto& p : profiles) {
        Destination d;
        d.browser = b;
        d.exe = exe;
        d.hasProfile = true;
        d.name = p.name;
        d.profileDir = p.directory;
        d.id = std::wstring(IdPrefix(b)) + L"/" + p.directory;
        out.push_back(std::move(d));
    }
    if (out.empty()) {
        Destination d;
        d.browser = b;
        d.exe = exe;
        d.name = d.label = BrowserName(b);
        d.id = IdPrefix(b);
        out.push_back(std::move(d));
    } else {
        ApplyDuplicateLabels(out);
    }
    return out;
}

static std::wstring FirefoxIdPath(const fs::path& iniDir, const fs::path& profile)
{
    fs::path rel = profile.lexically_relative(iniDir);
    if (!rel.empty() && *rel.begin() != L"..")
        return rel.generic_wstring();
    return profile.generic_wstring();
}

std::vector<Destination> MakeDestinations(const fs::path& exe, const fs::path& iniDir,
                                          const std::vector<FirefoxProfile>& profiles)
{
    std::vector<Destination> out;
    for (const auto& p : profiles) {
        Destination d;
        d.browser = Browser::Firefox;
        d.exe = exe;
        d.hasProfile = true;
        d.name = p.name;
        d.profilePath = p.path;
        d.profileDir = p.path.filename().wstring();
        d.id = L"firefox/" + FirefoxIdPath(iniDir, p.path);
        out.push_back(std::move(d));
    }
    if (out.empty()) {
        Destination d;
        d.browser = Browser::Firefox;
        d.exe = exe;
        d.name = d.label = L"Firefox";
        d.id = L"firefox";
        out.push_back(std::move(d));
    } else {
        ApplyDuplicateLabels(out);
    }
    return out;
}

std::wstring ParseCommandExe(std::wstring_view command)
{
    std::wstring c = Trim(command);
    if (c.empty()) return {};
    if (c[0] == L'"') {
        size_t end = c.find(L'"', 1);
        return c.substr(1, end == std::wstring::npos ? std::wstring::npos : end - 1);
    }
    size_t sp = c.find(L' ');
    return c.substr(0, sp);
}

static std::wstring Expand(const std::wstring& s)
{
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), nullptr, 0);
    if (n == 0) return s;
    std::wstring out(n, L'\0');
    n = ExpandEnvironmentStringsW(s.c_str(), out.data(), n);
    if (n == 0) return s;
    out.resize(n - 1);
    return out;
}

static bool ReadDefaultString(HKEY root, const std::wstring& subKey, REGSAM view, std::wstring& out)
{
    HKEY key;
    if (RegOpenKeyExW(root, subKey.c_str(), 0, KEY_READ | view, &key) != ERROR_SUCCESS) return false;
    DWORD type = 0, size = 0;
    bool ok = false;
    if (RegQueryValueExW(key, nullptr, nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ) && size >= sizeof(wchar_t)) {
        std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
        DWORD sz2 = size;
        if (RegQueryValueExW(key, nullptr, nullptr, nullptr, reinterpret_cast<BYTE*>(buf.data()), &sz2) == ERROR_SUCCESS) {
            buf.resize(wcslen(buf.c_str()));
            out = Expand(buf);
            ok = true;
        }
    }
    RegCloseKey(key);
    return ok;
}

static std::wstring KnownFolder(const KNOWNFOLDERID& id)
{
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) r = p;
    CoTaskMemFree(p);
    return r;
}

static const wchar_t* ExeName(Browser b)
{
    switch (b) {
    case Browser::Chrome: return L"chrome.exe";
    case Browser::Edge: return L"msedge.exe";
    default: return L"firefox.exe";
    }
}

static bool FileExists(const fs::path& p)
{
    std::error_code ec;
    return !p.empty() && fs::is_regular_file(p, ec);
}

static fs::path FromAppPaths(Browser b)
{
    std::wstring sub = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\") + ExeName(b);
    struct { HKEY root; REGSAM view; } order[] = {
        { HKEY_CURRENT_USER, 0 }, { HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY }, { HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY } };
    for (auto& o : order) {
        std::wstring v;
        if (ReadDefaultString(o.root, sub, o.view, v)) {
            std::wstring exe = ParseCommandExe(v);
            if (FileExists(exe)) return exe;
        }
    }
    return {};
}

static std::wstring FirefoxClientKey(HKEY root)
{
    HKEY key;
    if (RegOpenKeyExW(root, L"Software\\Clients\\StartMenuInternet", 0, KEY_READ, &key) != ERROR_SUCCESS) return {};
    std::wstring found;
    wchar_t name[256];
    for (DWORD i = 0;; ++i) {
        DWORD n = ARRAYSIZE(name);
        if (RegEnumKeyExW(key, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        if (n >= 8 && _wcsnicmp(name, L"Firefox-", 8) == 0) { found = name; break; }
    }
    RegCloseKey(key);
    return found;
}

static fs::path FromStartMenuInternet(Browser b)
{
    for (HKEY root : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE }) {
        std::wstring name;
        if (b == Browser::Chrome) name = L"Google Chrome";
        else if (b == Browser::Edge) name = L"Microsoft Edge";
        else name = FirefoxClientKey(root);
        if (name.empty()) continue;
        std::wstring v;
        if (ReadDefaultString(root, L"Software\\Clients\\StartMenuInternet\\" + name + L"\\shell\\open\\command", 0, v)) {
            std::wstring exe = ParseCommandExe(v);
            if (FileExists(exe)) return exe;
        }
    }
    return {};
}

static fs::path FromStandardPaths(Browser b)
{
    std::wstring pf = KnownFolder(FOLDERID_ProgramFiles), pf86 = KnownFolder(FOLDERID_ProgramFilesX86),
                 local = KnownFolder(FOLDERID_LocalAppData);
    std::vector<fs::path> c;
    auto add = [&](const std::wstring& base, const wchar_t* rel) { if (!base.empty()) c.push_back(fs::path(base) / rel); };
    switch (b) {
    case Browser::Chrome:
        add(pf, L"Google\\Chrome\\Application\\chrome.exe");
        add(pf86, L"Google\\Chrome\\Application\\chrome.exe");
        add(local, L"Google\\Chrome\\Application\\chrome.exe");
        break;
    case Browser::Edge:
        add(pf86, L"Microsoft\\Edge\\Application\\msedge.exe");
        add(pf, L"Microsoft\\Edge\\Application\\msedge.exe");
        break;
    default:
        add(pf, L"Mozilla Firefox\\firefox.exe");
        add(pf86, L"Mozilla Firefox\\firefox.exe");
        break;
    }
    for (auto& p : c) if (FileExists(p)) return p;
    return {};
}

fs::path FindBrowserExe(Browser b)
{
    if (auto p = FromAppPaths(b); !p.empty()) return p;
    if (auto p = FromStartMenuInternet(b); !p.empty()) return p;
    return FromStandardPaths(b);
}

std::vector<Destination> DiscoverDestinations()
{
    std::vector<Destination> all;
    auto append = [&](std::vector<Destination>&& v) { for (auto& d : v) all.push_back(std::move(d)); };

    std::wstring local = KnownFolder(FOLDERID_LocalAppData);
    if (auto exe = FindBrowserExe(Browser::Chrome); !exe.empty())
        append(MakeDestinations(Browser::Chrome, exe, ReadChromiumProfiles(fs::path(local) / L"Google\\Chrome\\User Data")));
    if (auto exe = FindBrowserExe(Browser::Edge); !exe.empty())
        append(MakeDestinations(Browser::Edge, exe, ReadChromiumProfiles(fs::path(local) / L"Microsoft\\Edge\\User Data")));
    if (auto exe = FindBrowserExe(Browser::Firefox); !exe.empty()) {
        fs::path dir = fs::path(KnownFolder(FOLDERID_RoamingAppData)) / L"Mozilla\\Firefox";
        append(MakeDestinations(exe, dir, ReadFirefoxProfiles(dir / L"profiles.ini")));
    }
    return all;
}

const Destination* FindDestination(const std::vector<Destination>& all, std::wstring_view id)
{
    for (auto& d : all) if (d.id == id) return &d;
    return nullptr;
}

std::wstring QuoteArg(std::wstring_view arg)
{
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { ++backslashes; continue; }
        if (c == L'"') out.append(backslashes * 2 + 1, L'\\');
        else out.append(backslashes, L'\\');
        backslashes = 0;
        out += c;
    }
    out.append(backslashes * 2, L'\\');
    out += L'"';
    return out;
}

std::wstring BuildCommandLine(const Destination& d, std::wstring_view url)
{
    std::wstring cmd = QuoteArg(d.exe.wstring());
    if (d.browser == Browser::Firefox) {
        if (!d.hasProfile) cmd += L" -url " + QuoteArg(url);
        else if (d.duplicateName) cmd += L" --profile " + QuoteArg(d.profilePath.wstring()) + L" -url " + QuoteArg(url);
        else cmd += L" -P " + QuoteArg(d.name) + L" -url " + QuoteArg(url);
    } else {
        if (d.hasProfile) cmd += L" --profile-directory=" + QuoteArg(d.profileDir);
        cmd += L" -- " + QuoteArg(url);
    }
    return cmd;
}

bool LaunchDestination(const Destination& d, std::wstring_view url, std::wstring* error)
{
    std::wstring cmd = BuildCommandLine(d, url);
    std::wstring dir = d.exe.parent_path().wstring();
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(d.exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        dir.empty() ? nullptr : dir.c_str(), &si, &pi)) {
        if (error) {
            DWORD e = GetLastError();
            wchar_t* msg = nullptr;
            FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                           nullptr, e, 0, reinterpret_cast<LPWSTR>(&msg), 0, nullptr);
            *error = msg ? Trim(msg) : L"Error " + std::to_wstring(e);
            LocalFree(msg);
        }
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
