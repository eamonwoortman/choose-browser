#pragma once
#include <filesystem>
#include <string>
#include <vector>

struct FirefoxProfile {
    std::wstring name;
    std::filesystem::path path;
};

// Parses profiles.ini (spec 6.3). Sorted by name, then path. Skips unnamed profiles and missing directories.
std::vector<FirefoxProfile> ReadFirefoxProfiles(const std::filesystem::path& iniPath);
