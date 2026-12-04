#include "registration.h"

#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

#include "text.h"

namespace {

std::wstring Join(const RegistryRoot& r, const wchar_t* sub) { return r.software + L"\\" + sub; }

bool SetString(HKEY hive, const std::wstring& key, const wchar_t* name, const std::wstring& value)
{
    HKEY k = nullptr;
    if (RegCreateKeyExW(hive, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    LSTATUS rc = RegSetValueExW(k, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return rc == ERROR_SUCCESS;
}

bool DeleteTree(HKEY hive, const std::wstring& key)
{
    LSTATUS rc = RegDeleteTreeW(hive, key.c_str());
    return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND;
}

bool DeleteValue(HKEY hive, const std::wstring& key, const wchar_t* name)
{
    HKEY k = nullptr;
    LSTATUS rc = RegOpenKeyExW(hive, key.c_str(), 0, KEY_SET_VALUE, &k);
    if (rc == ERROR_FILE_NOT_FOUND) return true;
    if (rc != ERROR_SUCCESS) return false;
    rc = RegDeleteValueW(k, name);
    RegCloseKey(k);
    return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND;
}

void Notify(const RegistryRoot& r)
{
    if (r.notifyShell) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

std::wstring QueryAssoc(ASSOCSTR what, const wchar_t* scheme)
{
    wchar_t buf[2048];
    DWORD len = ARRAYSIZE(buf);
    if (FAILED(AssocQueryStringW(ASSOCF_IS_PROTOCOL, what, scheme, nullptr, buf, &len))) return {};
    return buf;
}

}  // namespace

bool RegisterApp(const RegistryRoot& r, const std::wstring& exe)
{
    const std::wstring icon = exe + L",0";
    const std::wstring quoted = L"\"" + exe + L"\"";
    const HKEY h = r.hive;
    const std::wstring cls = Join(r, L"Classes\\ChooseBrowserURL");
    const std::wstring app = Join(r, L"Clients\\StartMenuInternet\\ChooseBrowser");
    const std::wstring cap = app + L"\\Capabilities";

    bool ok = true;
    ok &= SetString(h, cls, nullptr, L"Choose Browser URL");
    ok &= SetString(h, cls, L"URL Protocol", L"");
    ok &= SetString(h, cls + L"\\DefaultIcon", nullptr, icon);
    ok &= SetString(h, cls + L"\\shell\\open\\command", nullptr, quoted + L" --single-argument %1");

    ok &= SetString(h, app, nullptr, kRegisteredAppName);
    ok &= SetString(h, app + L"\\DefaultIcon", nullptr, icon);
    ok &= SetString(h, app + L"\\shell\\open\\command", nullptr, quoted);
    ok &= SetString(h, cap, L"ApplicationName", kRegisteredAppName);
    ok &= SetString(h, cap, L"ApplicationDescription", L"Pick which browser or profile opens each link.");
    ok &= SetString(h, cap, L"ApplicationIcon", icon);
    ok &= SetString(h, cap + L"\\URLAssociations", L"http", kProgId);
    ok &= SetString(h, cap + L"\\URLAssociations", L"https", kProgId);
    ok &= SetString(h, cap + L"\\StartMenu", L"StartMenuInternet", L"ChooseBrowser");

    ok &= SetString(h, Join(r, L"RegisteredApplications"), kRegisteredAppName,
        r.software + L"\\Clients\\StartMenuInternet\\ChooseBrowser\\Capabilities");
    Notify(r);
    return ok;
}

bool SetStartAtSignIn(const RegistryRoot& r, const std::wstring& exe, bool enabled)
{
    const std::wstring run = Join(r, L"Microsoft\\Windows\\CurrentVersion\\Run");
    if (enabled) return SetString(r.hive, run, kRegisteredAppName, L"\"" + exe + L"\" --background");
    return DeleteValue(r.hive, run, kRegisteredAppName);
}

bool UnregisterApp(const RegistryRoot& r)
{
    bool ok = true;
    ok &= DeleteTree(r.hive, Join(r, L"Classes\\ChooseBrowserURL"));
    ok &= DeleteTree(r.hive, Join(r, L"Clients\\StartMenuInternet\\ChooseBrowser"));
    ok &= DeleteValue(r.hive, Join(r, L"RegisteredApplications"), kRegisteredAppName);
    ok &= DeleteValue(r.hive, Join(r, L"Microsoft\\Windows\\CurrentVersion\\Run"), kRegisteredAppName);
    Notify(r);
    return ok;
}

bool IsDefaultBrowser(const std::wstring& exe)
{
    for (const wchar_t* scheme : { L"http", L"https" }) {
        const std::wstring progId = QueryAssoc(ASSOCSTR_PROGID, scheme);
        if (IEquals(progId, kProgId)) continue;
        const std::wstring owner = QueryAssoc(ASSOCSTR_EXECUTABLE, scheme);
        if (!owner.empty() && IEquals(owner, exe)) continue;
        return false;
    }
    return true;
}

bool OpenDefaultAppsSettings()
{
    auto rc = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open",
        L"ms-settings:defaultapps?registeredAppUser=Choose%20Browser", nullptr, nullptr, SW_SHOWNORMAL));
    return rc > 32;
}
