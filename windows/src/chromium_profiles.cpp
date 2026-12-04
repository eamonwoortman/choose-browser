#include "chromium_profiles.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <system_error>

#include "json.h"
#include "text.h"

namespace fs = std::filesystem;

namespace {

std::optional<json::Value> ReadJson(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto value = json::Parse(data);
    if (!value || !value->IsObject()) return std::nullopt;
    return value;
}

bool IsDirectory(const fs::path& p)
{
    std::error_code ec;
    return fs::is_directory(p, ec);
}

bool IsStandardDirectory(const std::wstring& name)
{
    if (name == L"Default") return true;
    constexpr std::wstring_view prefix = L"Profile ";
    if (name.size() <= prefix.size() || name.compare(0, prefix.size(), prefix) != 0) return false;
    return std::all_of(name.begin() + prefix.size(), name.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
}

}  // namespace

std::vector<ChromiumProfile> ReadChromiumProfiles(const fs::path& root)
{
    std::map<std::string, const json::Value*> cache;
    auto state = ReadJson(root / L"Local State");
    if (state) {
        const json::Value* profile = state->Find("profile");
        const json::Value* info = profile ? profile->Find("info_cache") : nullptr;
        if (info && info->IsObject())
            for (const auto& [key, value] : info->members())
                if (value.IsObject()) cache.emplace(key, &value);
    }

    std::set<std::wstring> known;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code dirEc;
        if (it->is_directory(dirEc)) known.insert(it->path().filename().wstring());
    }

    std::set<std::wstring> candidates;
    for (const auto& [key, value] : cache) candidates.insert(Utf8ToWide(key));
    for (const auto& dir : known)
        if (IsStandardDirectory(dir)) candidates.insert(dir);

    std::vector<ChromiumProfile> result;
    for (const auto& dir : candidates) {
        if (!known.count(dir) || dir == L"System Profile" || dir == L"Guest Profile") continue;
        auto cached = cache.find(WideToUtf8(dir));
        const json::Value* entry = cached == cache.end() ? nullptr : cached->second;
        if (entry) {
            const json::Value* omitted = entry->Find("is_omitted_from_profile_list");
            if (omitted && omitted->IsBool() && omitted->AsBool()) continue;
        }

        fs::path preferences = root / dir / L"Preferences";
        std::error_code fileEc;
        if (!entry && !fs::exists(preferences, fileEc)) continue;

        std::wstring name;
        const json::Value* saved = entry ? entry->Find("name") : nullptr;
        if (saved && saved->IsString()) {
            name = Trim(Utf8ToWide(saved->AsString()));
        } else if (auto prefs = ReadJson(preferences)) {
            const json::Value* p = prefs->Find("profile");
            const json::Value* n = p ? p->Find("name") : nullptr;
            if (n && n->IsString()) name = Trim(Utf8ToWide(n->AsString()));
        }
        if (name.empty()) name = dir;
        result.push_back({ dir, name });
    }

    std::stable_sort(result.begin(), result.end(), [](const ChromiumProfile& a, const ChromiumProfile& b) {
        int order = NaturalCompare(a.name, b.name);
        if (order == 0) order = NaturalCompare(a.directory, b.directory);
        return order < 0;
    });
    return result;
}
