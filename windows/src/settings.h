#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "json.h"
#include "rules.h"

struct Settings {
    int version = 1;
    bool registered = true;
    bool startAtSignIn = false;
    bool didShowSetup = false;
    std::wstring lastChoice;
    std::vector<std::wstring> hiddenProfiles;
    std::vector<std::wstring> pickerApps;
    bool ctrlClick = false;
    std::vector<Rule> rules;
};

json::Value SettingsToJson(const Settings& s);
// Lenient: wrong-typed or unknown fields are ignored and keep their defaults.
Settings SettingsFromJson(const json::Value& root);

bool IsPickerApp(const Settings& s, std::wstring_view exe);

struct LoadResult {
    Settings settings;
    bool corrupt = false;
    std::wstring backupPath;  // set when a corrupt file was renamed aside
};

// %APPDATA%\Choose Browser\settings.json
std::wstring DefaultSettingsPath();
// Missing file gives defaults. A corrupt or unreadable file is renamed to settings.corrupt-<yyyyMMdd-HHmmss>.json
// next to it and defaults (registered true) are returned with corrupt = true.
LoadResult LoadSettings(const std::wstring& path);
// Writes <path>.tmp and replaces the target with MoveFileExW. Creates the directory when needed.
bool SaveSettings(const std::wstring& path, const Settings& s);
