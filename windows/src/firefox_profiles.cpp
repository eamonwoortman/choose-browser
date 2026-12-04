#include "firefox_profiles.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

#include "text.h"

namespace fs = std::filesystem;

namespace {

struct Section {
    std::wstring name;
    std::wstring profileName;
    std::wstring path;
    bool isRelative = false;
};

bool IsProfileSection(std::wstring_view name)
{
    constexpr std::wstring_view prefix = L"Profile";
    if (name.size() <= prefix.size() || !IEquals(name.substr(0, prefix.size()), prefix)) return false;
    return std::all_of(name.begin() + prefix.size(), name.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
}

std::vector<Section> ParseSections(const std::wstring& text)
{
    std::vector<Section> sections;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find_first_of(L"\r\n", pos);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = Trim(std::wstring_view(text).substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;
        if (line[0] == L'[') {
            size_t close = line.find(L']');
            Section s;
            s.name = Trim(std::wstring_view(line).substr(1, close == std::wstring::npos ? std::wstring::npos : close - 1));
            sections.push_back(std::move(s));
            continue;
        }
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos || sections.empty()) continue;
        std::wstring key = Trim(std::wstring_view(line).substr(0, eq));
        std::wstring value = Trim(std::wstring_view(line).substr(eq + 1));
        Section& s = sections.back();
        if (IEquals(key, L"Name")) s.profileName = value;
        else if (IEquals(key, L"Path")) s.path = value;
        else if (IEquals(key, L"IsRelative")) s.isRelative = value == L"1";
    }
    return sections;
}

}  // namespace

std::vector<FirefoxProfile> ReadFirefoxProfiles(const fs::path& iniPath)
{
    std::ifstream in(iniPath, std::ios::binary);
    if (!in) return {};
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (data.compare(0, 3, "\xEF\xBB\xBF") == 0) data.erase(0, 3);

    std::vector<FirefoxProfile> result;
    for (const Section& s : ParseSections(Utf8ToWide(data))) {
        if (!IsProfileSection(s.name) || s.profileName.empty() || s.path.empty()) continue;
        std::wstring raw = s.path;
        std::replace(raw.begin(), raw.end(), L'/', L'\\');
        fs::path dir = s.isRelative ? iniPath.parent_path() / raw : fs::path(raw);
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) continue;
        result.push_back({ s.profileName, dir.lexically_normal() });
    }
    std::sort(result.begin(), result.end(), [](const FirefoxProfile& a, const FirefoxProfile& b) {
        int c = NaturalCompare(a.name, b.name);
        if (c != 0) return c < 0;
        return a.path.native() < b.path.native();
    });
    return result;
}
