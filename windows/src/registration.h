#pragma once
#include <windows.h>

#include <string>

struct RegistryRoot {
    HKEY hive = HKEY_CURRENT_USER;
    std::wstring software = L"Software";  // the "Software" key; tests point it at a scratch key
    bool notifyShell = true;              // SHChangeNotify(SHCNE_ASSOCCHANGED) after changes
};

inline constexpr wchar_t kProgId[] = L"ChooseBrowserURL";
inline constexpr wchar_t kRegisteredAppName[] = L"Choose Browser";

// Writes every spec 5.1 key except the Run value. Idempotent.
bool RegisterApp(const RegistryRoot& root, const std::wstring& exePath);
// Adds or removes only the Run value.
bool SetStartAtSignIn(const RegistryRoot& root, const std::wstring& exePath, bool enabled);
// Deletes exactly the keys and values RegisterApp/SetStartAtSignIn wrote. A missing key is success.
bool UnregisterApp(const RegistryRoot& root);

// Both http and https resolve to ChooseBrowserURL (AssocQueryStringW), falling back to the executable.
bool IsDefaultBrowser(const std::wstring& exePath);
// ms-settings:defaultapps?registeredAppUser=Choose%20Browser
bool OpenDefaultAppsSettings();
