#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "chromium_profiles.h"
#include "firefox_profiles.h"

enum class Browser { Chrome, Edge, Firefox };

struct Destination {
    Browser browser = Browser::Chrome;
    std::wstring id;                    // selection ID (spec 6.4)
    std::wstring name;                  // profile name, or browser name when there is no profile
    std::wstring label;                 // name, with " — <folder>" appended when the name is not unique
    std::wstring profileDir;            // Chromium directory name; Firefox folder name
    std::filesystem::path profilePath;  // Firefox absolute profile path
    bool hasProfile = false;
    bool duplicateName = false;
    std::filesystem::path exe;
};

const wchar_t* BrowserName(Browser b);

// Pure construction from already-read profile lists (spec 6.4 selection IDs, duplicate labels).
std::vector<Destination> MakeDestinations(Browser b, const std::filesystem::path& exe,
                                          const std::vector<ChromiumProfile>& profiles);
std::vector<Destination> MakeDestinations(const std::filesystem::path& exe, const std::filesystem::path& iniDir,
                                          const std::vector<FirefoxProfile>& profiles);

// Registry, StartMenuInternet, then standard paths (spec 6.4). Empty when not found.
std::filesystem::path FindBrowserExe(Browser b);
// First token of a shell\open\command value, quoted or unquoted.
std::wstring ParseCommandExe(std::wstring_view command);

// Chrome, Edge, Firefox in that order, with profiles read fresh.
std::vector<Destination> DiscoverDestinations();
const Destination* FindDestination(const std::vector<Destination>& all, std::wstring_view id);

std::wstring QuoteArg(std::wstring_view arg);
std::wstring BuildCommandLine(const Destination& d, std::wstring_view url);
// CreateProcessW, never waits. On failure returns false and sets *error to the system message.
bool LaunchDestination(const Destination& d, std::wstring_view url, std::wstring* error = nullptr);
