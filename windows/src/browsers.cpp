#include "browsers.h"

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <algorithm>
#include <map>

#include "text.h"

namespace fs = std::filesystem;

namespace {

const wchar_t kAppPathsKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths";
const wchar_t kClientsKey[] = L"Software\\Clients\\StartMenuInternet";

std::vector<std::wstring> ThreeBases(const wchar_t* rel)
{
    return { std::wstring(L"{ProgramFiles}\\") + rel, std::wstring(L"{ProgramFilesX86}\\") + rel,
             std::wstring(L"{LocalAppData}\\") + rel };
}

BrowserDescriptor Chromium(const wchar_t* id, const wchar_t* name, const wchar_t* appPaths,
                           std::vector<std::wstring> clientKeys, std::vector<std::wstring> paths, const wchar_t* root)
{
    BrowserDescriptor d;
    d.id = id;
    d.name = name;
    d.family = BrowserFamily::Chromium;
    d.appPathsExe = appPaths;
    d.clientKeys = std::move(clientKeys);
    d.standardPaths = std::move(paths);
    d.userDataRoot = root;
    return d;
}

std::vector<BrowserDescriptor> MakeBuiltIns()
{
    std::vector<BrowserDescriptor> v;
    v.push_back(Chromium(L"chrome", L"Chrome", L"chrome.exe", { L"Google Chrome" }, ThreeBases(L"Google\\Chrome\\Application\\chrome.exe"),
                         L"{LocalAppData}\\Google\\Chrome\\User Data"));
    v.push_back(Chromium(L"edge", L"Edge", L"msedge.exe", { L"Microsoft Edge" },
                         { L"{ProgramFilesX86}\\Microsoft\\Edge\\Application\\msedge.exe", L"{ProgramFiles}\\Microsoft\\Edge\\Application\\msedge.exe" },
                         L"{LocalAppData}\\Microsoft\\Edge\\User Data"));
    BrowserDescriptor ff;
    ff.id = L"firefox";
    ff.name = L"Firefox";
    ff.family = BrowserFamily::Firefox;
    ff.appPathsExe = L"firefox.exe";
    ff.clientKeys = { L"Firefox-*" };
    ff.standardPaths = { L"{ProgramFiles}\\Mozilla Firefox\\firefox.exe", L"{ProgramFilesX86}\\Mozilla Firefox\\firefox.exe" };
    ff.profilesIni = L"{RoamingAppData}\\Mozilla\\Firefox\\profiles.ini";
    v.push_back(std::move(ff));

    v.push_back(Chromium(L"brave", L"Brave", L"brave.exe", { L"Brave", L"Brave.*" },
                         ThreeBases(L"BraveSoftware\\Brave-Browser\\Application\\brave.exe"),
                         L"{LocalAppData}\\BraveSoftware\\Brave-Browser\\User Data"));
    v.push_back(Chromium(L"brave-beta", L"Brave Beta", L"", { L"Brave Beta*", L"BraveBeta*" },
                         ThreeBases(L"BraveSoftware\\Brave-Browser-Beta\\Application\\brave.exe"),
                         L"{LocalAppData}\\BraveSoftware\\Brave-Browser-Beta\\User Data"));
    v.push_back(Chromium(L"brave-nightly", L"Brave Nightly", L"", { L"Brave Nightly*", L"BraveNightly*" },
                         ThreeBases(L"BraveSoftware\\Brave-Browser-Nightly\\Application\\brave.exe"),
                         L"{LocalAppData}\\BraveSoftware\\Brave-Browser-Nightly\\User Data"));
    v.push_back(Chromium(L"vivaldi", L"Vivaldi", L"vivaldi.exe", { L"Vivaldi", L"Vivaldi.*" },
                         { L"{LocalAppData}\\Vivaldi\\Application\\vivaldi.exe", L"{ProgramFiles}\\Vivaldi\\Application\\vivaldi.exe",
                           L"{ProgramFilesX86}\\Vivaldi\\Application\\vivaldi.exe" },
                         L"{LocalAppData}\\Vivaldi\\User Data"));
    v.push_back(Chromium(L"opera", L"Opera", L"", { L"OperaStable" },
                         { L"{LocalAppData}\\Programs\\Opera\\opera.exe", L"{ProgramFiles}\\Opera\\opera.exe" }, L""));
    v.push_back(Chromium(L"opera-gx", L"Opera GX", L"", { L"Opera GXStable" },
                         { L"{LocalAppData}\\Programs\\Opera GX\\opera.exe", L"{ProgramFiles}\\Opera GX\\opera.exe" }, L""));
    v.push_back(Chromium(L"chromium", L"Chromium", L"", { L"Chromium", L"Chromium.*" },
                         { L"{LocalAppData}\\Chromium\\Application\\chrome.exe", L"{ProgramFiles}\\Chromium\\Application\\chrome.exe" },
                         L"{LocalAppData}\\Chromium\\User Data"));
    v.push_back(Chromium(L"chrome-beta", L"Chrome Beta", L"", { L"Google Chrome Beta*" },
                         ThreeBases(L"Google\\Chrome Beta\\Application\\chrome.exe"), L"{LocalAppData}\\Google\\Chrome Beta\\User Data"));
    v.push_back(Chromium(L"chrome-dev", L"Chrome Dev", L"", { L"Google Chrome Dev*" },
                         ThreeBases(L"Google\\Chrome Dev\\Application\\chrome.exe"), L"{LocalAppData}\\Google\\Chrome Dev\\User Data"));
    v.push_back(Chromium(L"chrome-canary", L"Chrome Canary", L"", { L"Google Chrome Canary*", L"Google Chrome SxS*" },
                         { L"{LocalAppData}\\Google\\Chrome SxS\\Application\\chrome.exe" }, L"{LocalAppData}\\Google\\Chrome SxS\\User Data"));
    return v;
}

}  // namespace

const std::vector<BrowserDescriptor>& BuiltInBrowsers()
{
    static const std::vector<BrowserDescriptor> table = MakeBuiltIns();
    return table;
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

static Destination BaseDestination(const BrowserDescriptor& b, const fs::path& exe)
{
    Destination d;
    d.browserId = b.id;
    d.browserName = b.name;
    d.family = b.family;
    d.exe = exe;
    return d;
}

std::vector<Destination> MakeDestinations(const BrowserDescriptor& b, const fs::path& exe, const std::vector<ChromiumProfile>& profiles)
{
    std::vector<Destination> out;
    for (const auto& p : profiles) {
        Destination d = BaseDestination(b, exe);
        d.hasProfile = true;
        d.name = p.name;
        d.profileDir = p.directory;
        d.id = b.id + L"/" + p.directory;
        out.push_back(std::move(d));
    }
    if (out.empty()) {
        Destination d = BaseDestination(b, exe);
        d.name = d.label = b.name;
        d.id = b.id;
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

std::vector<Destination> MakeDestinations(const BrowserDescriptor& b, const fs::path& exe, const fs::path& iniDir,
                                          const std::vector<FirefoxProfile>& profiles)
{
    std::vector<Destination> out;
    for (const auto& p : profiles) {
        Destination d = BaseDestination(b, exe);
        d.hasProfile = true;
        d.name = p.name;
        d.profilePath = p.path;
        d.profileDir = p.path.filename().wstring();
        d.id = b.id + L"/" + FirefoxIdPath(iniDir, p.path);
        out.push_back(std::move(d));
    }
    if (out.empty()) {
        Destination d = BaseDestination(b, exe);
        d.name = d.label = b.name;
        d.id = b.id;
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

static bool FileExists(const fs::path& p)
{
    std::error_code ec;
    return !p.empty() && fs::is_regular_file(p, ec);
}

BrowserEnv BrowserEnv::System()
{
    BrowserEnv e;
    e.programFiles = KnownFolder(FOLDERID_ProgramFiles);
    e.programFilesX86 = KnownFolder(FOLDERID_ProgramFilesX86);
    e.localAppData = KnownFolder(FOLDERID_LocalAppData);
    e.roamingAppData = KnownFolder(FOLDERID_RoamingAppData);
    e.appPaths = { { HKEY_CURRENT_USER, kAppPathsKey, 0 },
                   { HKEY_LOCAL_MACHINE, kAppPathsKey, KEY_WOW64_64KEY },
                   { HKEY_LOCAL_MACHINE, kAppPathsKey, KEY_WOW64_32KEY } };
    e.clients = { { HKEY_CURRENT_USER, kClientsKey, 0 }, { HKEY_LOCAL_MACHINE, kClientsKey, 0 } };
    return e;
}

// Replaces a leading {Token}; returns empty when the token's folder is unknown.
static std::wstring ExpandTokens(const std::wstring& s, const BrowserEnv& env)
{
    struct { const wchar_t* token; const std::wstring* value; } tokens[] = {
        { L"{ProgramFiles}", &env.programFiles }, { L"{ProgramFilesX86}", &env.programFilesX86 },
        { L"{LocalAppData}", &env.localAppData }, { L"{RoamingAppData}", &env.roamingAppData } };
    for (auto& t : tokens) {
        size_t n = wcslen(t.token);
        if (s.compare(0, n, t.token) == 0) return t.value->empty() ? std::wstring() : *t.value + s.substr(n);
    }
    return s;
}

static fs::path FromAppPaths(const BrowserDescriptor& b, const BrowserEnv& env)
{
    if (b.appPathsExe.empty()) return {};
    for (const auto& loc : env.appPaths) {
        std::wstring v;
        if (ReadDefaultString(loc.root, loc.subKey + L"\\" + b.appPathsExe, loc.view, v)) {
            std::wstring exe = ParseCommandExe(v);
            if (FileExists(exe)) return exe;
        }
    }
    return {};
}

static bool ClientKeyMatches(const BrowserDescriptor& b, const wchar_t* name, DWORD length)
{
    for (const auto& pattern : b.clientKeys) {
        if (!pattern.empty() && pattern.back() == L'*') {
            size_t n = pattern.size() - 1;
            if (length >= n && _wcsnicmp(name, pattern.c_str(), n) == 0) return true;
        } else if (length == pattern.size() && _wcsnicmp(name, pattern.c_str(), length) == 0) {
            return true;
        }
    }
    return false;
}

static fs::path FromStartMenuInternet(const BrowserDescriptor& b, const BrowserEnv& env)
{
    if (b.clientKeys.empty()) return {};
    for (const auto& loc : env.clients) {
        HKEY key;
        if (RegOpenKeyExW(loc.root, loc.subKey.c_str(), 0, KEY_READ | loc.view, &key) != ERROR_SUCCESS) continue;
        fs::path found;
        wchar_t name[256];
        for (DWORD i = 0; found.empty(); ++i) {
            DWORD n = ARRAYSIZE(name);
            if (RegEnumKeyExW(key, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            if (!ClientKeyMatches(b, name, n)) continue;
            std::wstring v;
            if (ReadDefaultString(loc.root, loc.subKey + L"\\" + name + L"\\shell\\open\\command", loc.view, v)) {
                std::wstring exe = ParseCommandExe(v);
                if (FileExists(exe)) found = exe;
            }
        }
        RegCloseKey(key);
        if (!found.empty()) return found;
    }
    return {};
}

fs::path FindBrowserExe(const BrowserDescriptor& b, const BrowserEnv& env)
{
    if (!b.exe.empty()) return FileExists(b.exe) ? b.exe : fs::path();
    if (auto p = FromAppPaths(b, env); !p.empty()) return p;
    if (auto p = FromStartMenuInternet(b, env); !p.empty()) return p;
    for (const auto& s : b.standardPaths) {
        std::wstring expanded = ExpandTokens(s, env);
        if (!expanded.empty() && FileExists(expanded)) return expanded;
    }
    return {};
}

static std::wstring NormalizedKey(const fs::path& p)
{
    std::wstring s = p.lexically_normal().wstring();
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return s;
}

static std::wstring GenericSlug(const std::wstring& key)
{
    std::wstring slug;
    bool pendingDash = false;
    for (wchar_t c : key) {
        wchar_t l = (c < 128) ? static_cast<wchar_t>(towlower(c)) : c;
        if ((l >= L'a' && l <= L'z') || (l >= L'0' && l <= L'9')) {
            if (pendingDash && !slug.empty()) slug += L'-';
            pendingDash = false;
            slug += l;
        } else {
            pendingDash = true;
        }
    }
    return L"x-" + slug;
}

static std::wstring GenericName(HKEY root, const std::wstring& subKey, REGSAM view, const std::wstring& keyName)
{
    std::wstring v;
    if (ReadDefaultString(root, subKey, view, v)) {
        v = Trim(v);
        if (!v.empty() && v[0] == L'@') {
            wchar_t buf[512];
            if (SUCCEEDED(SHLoadIndirectString(v.c_str(), buf, ARRAYSIZE(buf), nullptr))) v = Trim(buf);
            else v.clear();
        }
        if (!v.empty()) return v;
    }
    return keyName;
}

std::vector<BrowserDescriptor> DiscoverRegisteredBrowsers(const BrowserEnv& env, const std::vector<fs::path>& knownExes)
{
    std::vector<std::wstring> excluded;
    if (!env.selfExe.empty()) excluded.push_back(NormalizedKey(env.selfExe));
    for (const auto& e : knownExes) excluded.push_back(NormalizedKey(e));

    std::vector<BrowserDescriptor> out;
    std::vector<std::wstring> seenSlugs;
    for (const auto& loc : env.clients) {
        HKEY key;
        if (RegOpenKeyExW(loc.root, loc.subKey.c_str(), 0, KEY_READ | loc.view, &key) != ERROR_SUCCESS) continue;
        wchar_t name[256];
        for (DWORD i = 0;; ++i) {
            DWORD n = ARRAYSIZE(name);
            if (RegEnumKeyExW(key, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            const std::wstring keyName(name, n);
            if (IEquals(keyName, L"IEXPLORE.EXE") || IEquals(keyName, L"ChooseBrowser")) continue;
            bool builtIn = false;
            for (const auto& b : BuiltInBrowsers())
                if (ClientKeyMatches(b, name, n)) { builtIn = true; break; }
            if (builtIn) continue;
            const std::wstring slug = GenericSlug(keyName);
            if (slug == L"x-" || std::find(seenSlugs.begin(), seenSlugs.end(), slug) != seenSlugs.end()) continue;

            const std::wstring sub = loc.subKey + L"\\" + keyName;
            std::wstring command;
            if (!ReadDefaultString(loc.root, sub + L"\\shell\\open\\command", loc.view, command)) continue;
            fs::path exe = ParseCommandExe(command);
            if (!FileExists(exe)) continue;
            const std::wstring norm = NormalizedKey(exe);
            if (std::find(excluded.begin(), excluded.end(), norm) != excluded.end()) continue;

            BrowserDescriptor d;
            d.id = slug;
            d.name = GenericName(loc.root, sub, loc.view, keyName);
            d.family = BrowserFamily::Other;
            d.exe = exe;
            seenSlugs.push_back(slug);
            excluded.push_back(norm);
            out.push_back(std::move(d));
        }
        RegCloseKey(key);
    }
    return out;
}

std::vector<Destination> DiscoverDestinations(const BrowserEnv& env)
{
    struct Group { std::wstring name, id; std::vector<Destination> rows; };
    std::vector<Group> groups;
    std::vector<std::wstring> seenExes;
    std::vector<fs::path> foundExes;
    for (const BrowserDescriptor& b : BuiltInBrowsers()) {
        fs::path exe = FindBrowserExe(b, env);
        if (exe.empty()) continue;
        const std::wstring key = NormalizedKey(exe);
        if (std::find(seenExes.begin(), seenExes.end(), key) != seenExes.end()) continue;
        seenExes.push_back(key);
        foundExes.push_back(exe);

        Group g{ b.name, b.id, {} };
        if (b.family == BrowserFamily::Firefox) {
            const std::wstring ini = ExpandTokens(b.profilesIni, env);
            const fs::path iniPath(ini);
            g.rows = MakeDestinations(b, exe, iniPath.parent_path(),
                                      ini.empty() ? std::vector<FirefoxProfile>{} : ReadFirefoxProfiles(iniPath));
        } else {
            const std::wstring root = ExpandTokens(b.userDataRoot, env);
            g.rows = MakeDestinations(b, exe, root.empty() ? std::vector<ChromiumProfile>{} : ReadChromiumProfiles(root));
        }
        groups.push_back(std::move(g));
    }

    for (const BrowserDescriptor& b : DiscoverRegisteredBrowsers(env, foundExes)) {
        Group g{ b.name, b.id, {} };
        g.rows = MakeDestinations(b, b.exe, std::vector<ChromiumProfile>{});
        groups.push_back(std::move(g));
    }

    // Chrome, Edge and Firefox keep their place; every other browser follows, sorted by name.
    auto pinnedEnd = std::stable_partition(groups.begin(), groups.end(), [](const Group& g) {
        return g.id == L"chrome" || g.id == L"edge" || g.id == L"firefox";
    });
    std::sort(pinnedEnd, groups.end(), [](const Group& x, const Group& y) {
        if (int c = NaturalCompare(x.name, y.name)) return c < 0;
        return x.id < y.id;
    });

    std::vector<Destination> all;
    for (auto& g : groups) for (auto& d : g.rows) all.push_back(std::move(d));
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
    if (d.family == BrowserFamily::Firefox) {
        if (!d.hasProfile) cmd += L" -url " + QuoteArg(url);
        else if (d.duplicateName) cmd += L" --profile " + QuoteArg(d.profilePath.wstring()) + L" -url " + QuoteArg(url);
        else cmd += L" -P " + QuoteArg(d.name) + L" -url " + QuoteArg(url);
    } else if (d.family == BrowserFamily::Chromium) {
        if (d.hasProfile) cmd += L" --profile-directory=" + QuoteArg(d.profileDir);
        cmd += L" -- " + QuoteArg(url);
    } else {
        cmd += L" " + QuoteArg(url);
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
