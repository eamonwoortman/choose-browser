#pragma once
#include <windows.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "chromium_profiles.h"
#include "firefox_profiles.h"

enum class BrowserFamily { Chromium, Firefox, Other };

struct BrowserDescriptor {
    std::wstring id;                          // slug used in selection IDs: "chrome", "brave"
    std::wstring name;                        // display name
    BrowserFamily family = BrowserFamily::Other;
    std::wstring appPathsExe;                 // App Paths key name; empty = skip App Paths
    std::vector<std::wstring> clientKeys;     // StartMenuInternet key names; a trailing '*' is a prefix match
    std::vector<std::wstring> standardPaths;  // "{ProgramFiles}\...", "{ProgramFilesX86}\...", "{LocalAppData}\..."
    std::wstring userDataRoot;                // Chromium "User Data" folder with tokens; empty = no profiles
    std::wstring profilesIni;                 // Firefox profiles.ini with tokens
    std::filesystem::path exe;                // preset exe (generic registry-discovered browsers)
};

struct RegLocation {
    HKEY root = HKEY_CURRENT_USER;
    std::wstring subKey;
    REGSAM view = 0;
};

// Everything discovery reads from the machine, so tests can redirect it.
struct BrowserEnv {
    std::wstring programFiles, programFilesX86, localAppData, roamingAppData;
    std::vector<RegLocation> appPaths;  // ...\App Paths: HKCU, HKLM 64-bit, HKLM 32-bit
    std::vector<RegLocation> clients;   // ...\Clients\StartMenuInternet: HKCU, then HKLM
    std::filesystem::path selfExe;      // this app's exe, excluded from generic discovery
    static BrowserEnv System();
};

struct Destination {
    std::wstring browserId;             // descriptor id
    std::wstring browserName;           // descriptor display name
    BrowserFamily family = BrowserFamily::Chromium;
    std::wstring id;                    // selection ID (spec 6.4)
    std::wstring name;                  // profile name, or browser name when there is no profile
    std::wstring label;                 // name, with " — <folder>" appended when the name is not unique
    std::wstring profileDir;            // Chromium directory name; Firefox folder name
    std::filesystem::path profilePath;  // Firefox absolute profile path
    bool hasProfile = false;
    bool duplicateName = false;
    std::filesystem::path exe;
};

// Chrome, Edge, Firefox first, then the other built-in browsers.
const std::vector<BrowserDescriptor>& BuiltInBrowsers();

// Pure construction from already-read profile lists (spec 6.4 selection IDs, duplicate labels).
std::vector<Destination> MakeDestinations(const BrowserDescriptor& b, const std::filesystem::path& exe,
                                          const std::vector<ChromiumProfile>& profiles);
std::vector<Destination> MakeDestinations(const BrowserDescriptor& b, const std::filesystem::path& exe,
                                          const std::filesystem::path& iniDir,
                                          const std::vector<FirefoxProfile>& profiles);

// Registry, StartMenuInternet, then standard paths (spec 6.4). Empty when not found.
std::filesystem::path FindBrowserExe(const BrowserDescriptor& b, const BrowserEnv& env = BrowserEnv::System());
// First token of a shell\open\command value, quoted or unquoted.
std::wstring ParseCommandExe(std::wstring_view command);

// Browsers registered under StartMenuInternet that no built-in descriptor or known exe covers.
// Each result has family Other and its exe preset; the id is "x-<sanitized key>".
std::vector<BrowserDescriptor> DiscoverRegisteredBrowsers(const BrowserEnv& env,
                                                          const std::vector<std::filesystem::path>& knownExes);

// Chrome, Edge, Firefox first, then the other browsers sorted by name; profiles read fresh.
std::vector<Destination> DiscoverDestinations(const BrowserEnv& env = BrowserEnv::System());
const Destination* FindDestination(const std::vector<Destination>& all, std::wstring_view id);

std::wstring QuoteArg(std::wstring_view arg);
std::wstring BuildCommandLine(const Destination& d, std::wstring_view url);
// CreateProcessW, never waits. On failure returns false and sets *error to the system message.
bool LaunchDestination(const Destination& d, std::wstring_view url, std::wstring* error = nullptr);
