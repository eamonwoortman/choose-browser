#pragma once
#include <filesystem>
#include <string>
#include <vector>

struct ChromiumProfile {
    std::wstring directory;
    std::wstring name;
};

// Port of ChromeProfile.installed(in:) (spec 6.2). `root` is the "User Data" folder.
std::vector<ChromiumProfile> ReadChromiumProfiles(const std::filesystem::path& root);
