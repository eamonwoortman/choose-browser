#include "settings.h"

#include <windows.h>
#include <shlobj.h>

#include <cstdio>

#include "text.h"

namespace {

json::Value StringArray(const std::vector<std::wstring>& v)
{
    json::Value a = json::Value::Array();
    for (const auto& s : v) a.Push(json::Value::String(WideToUtf8(s)));
    return a;
}

json::Value RuleToJson(const Rule& r)
{
    json::Value cond = json::Value::Object();
    if (r.url) {
        const char* type = r.url->type == UrlMatchType::Wildcard ? "wildcard"
                         : r.url->type == UrlMatchType::Regex    ? "regex" : "host";
        json::Value u = json::Value::Object();
        u.Set("type", json::Value::String(type));
        u.Set("pattern", json::Value::String(WideToUtf8(r.url->pattern)));
        cond.Set("url", std::move(u));
    }
    if (r.app) cond.Set("app", json::Value::String(WideToUtf8(*r.app)));
    if (r.title) cond.Set("title", json::Value::String(WideToUtf8(*r.title)));
    json::Value o = json::Value::Object();
    o.Set("conditions", std::move(cond));
    o.Set("target", json::Value::String(WideToUtf8(r.target)));
    return o;
}

Rule RuleFromJson(const json::Value& o)
{
    Rule r;
    if (const json::Value* t = o.Find("target")) r.target = Utf8ToWide(t->AsString());
    const json::Value* c = o.Find("conditions");
    if (!c || !c->IsObject()) return r;
    if (const json::Value* u = c->Find("url"); u && u->IsObject()) {
        const json::Value* type = u->Find("type");
        const json::Value* pattern = u->Find("pattern");
        if (type && type->IsString() && pattern && pattern->IsString()) {
            const std::string& ts = type->AsString();
            UrlCondition uc;
            bool known = true;
            if (ts == "host") uc.type = UrlMatchType::Host;
            else if (ts == "wildcard") uc.type = UrlMatchType::Wildcard;
            else if (ts == "regex") uc.type = UrlMatchType::Regex;
            else known = false;
            if (known) { uc.pattern = Utf8ToWide(pattern->AsString()); r.url = std::move(uc); }
        }
    }
    if (const json::Value* a = c->Find("app"); a && a->IsString()) r.app = Utf8ToWide(a->AsString());
    if (const json::Value* t = c->Find("title"); t && t->IsString()) r.title = Utf8ToWide(t->AsString());
    return r;
}

bool ReadWholeFile(const std::wstring& path, std::string& out)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart <= (16 << 20);
    if (ok) {
        out.resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        ok = out.empty() || (ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size());
    }
    CloseHandle(h);
    return ok;
}

std::wstring Parent(const std::wstring& path)
{
    size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? std::wstring() : path.substr(0, p);
}

}  // namespace

json::Value SettingsToJson(const Settings& s)
{
    json::Value o = json::Value::Object();
    o.Set("version", json::Value::Number(s.version));
    o.Set("registered", json::Value::Bool(s.registered));
    o.Set("startAtSignIn", json::Value::Bool(s.startAtSignIn));
    o.Set("didShowSetup", json::Value::Bool(s.didShowSetup));
    o.Set("lastChoice", json::Value::String(WideToUtf8(s.lastChoice)));
    o.Set("hiddenProfiles", StringArray(s.hiddenProfiles));
    o.Set("pickerApps", StringArray(s.pickerApps));
    o.Set("ctrlClick", json::Value::Bool(s.ctrlClick));
    json::Value rules = json::Value::Array();
    for (const Rule& r : s.rules) rules.Push(RuleToJson(r));
    o.Set("rules", std::move(rules));
    return o;
}

Settings SettingsFromJson(const json::Value& root)
{
    Settings s;
    if (!root.IsObject()) return s;
    if (const json::Value* v = root.Find("version"); v && v->IsNumber()) s.version = static_cast<int>(v->AsNumber(1));
    if (const json::Value* v = root.Find("registered"); v && v->IsBool()) s.registered = v->AsBool();
    if (const json::Value* v = root.Find("startAtSignIn"); v && v->IsBool()) s.startAtSignIn = v->AsBool();
    if (const json::Value* v = root.Find("didShowSetup"); v && v->IsBool()) s.didShowSetup = v->AsBool();
    if (const json::Value* v = root.Find("ctrlClick"); v && v->IsBool()) s.ctrlClick = v->AsBool();
    if (const json::Value* v = root.Find("lastChoice"); v && v->IsString()) s.lastChoice = Utf8ToWide(v->AsString());
    if (const json::Value* v = root.Find("hiddenProfiles"); v && v->IsArray())
        for (const auto& it : v->items())
            if (it.IsString()) s.hiddenProfiles.push_back(Utf8ToWide(it.AsString()));
    if (const json::Value* v = root.Find("pickerApps"); v && v->IsArray())
        for (const auto& it : v->items())
            if (it.IsString()) s.pickerApps.push_back(Utf8ToWide(it.AsString()));
    if (const json::Value* v = root.Find("rules"); v && v->IsArray())
        for (const auto& it : v->items())
            if (it.IsObject()) s.rules.push_back(RuleFromJson(it));
    return s;
}

bool IsPickerApp(const Settings& s, std::wstring_view exe)
{
    if (exe.empty()) return false;
    for (const auto& app : s.pickerApps)
        if (IEquals(app, exe)) return true;
    return false;
}

std::wstring DefaultSettingsPath()
{
    wchar_t* appData = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData))) {
        CoTaskMemFree(appData);
        return L"";
    }
    std::wstring p = appData;
    CoTaskMemFree(appData);
    return p + L"\\Choose Browser\\settings.json";
}

LoadResult LoadSettings(const std::wstring& path)
{
    LoadResult r;
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return r;

    std::string text;
    std::optional<json::Value> root;
    if (ReadWholeFile(path, text)) {
        if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
        root = json::Parse(text);
    }
    if (root && root->IsObject()) {
        r.settings = SettingsFromJson(*root);
        return r;
    }

    r.corrupt = true;
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stamp[32];
    std::swprintf(stamp, 32, L"%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::wstring dir = Parent(path);
    std::wstring prefix = dir.empty() ? L"" : dir + L"\\";
    std::wstring backup = prefix + L"settings.corrupt-" + stamp + L".json";
    for (int n = 1; GetFileAttributesW(backup.c_str()) != INVALID_FILE_ATTRIBUTES && n < 100; ++n)
        backup = prefix + L"settings.corrupt-" + stamp + L"-" + std::to_wstring(n) + L".json";
    if (MoveFileExW(path.c_str(), backup.c_str(), 0)) r.backupPath = backup;
    return r;
}

bool SaveSettings(const std::wstring& path, const Settings& s)
{
    std::wstring dir = Parent(path);
    if (!dir.empty()) {
        int rc = SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
        if (rc != ERROR_SUCCESS && rc != ERROR_ALREADY_EXISTS && rc != ERROR_FILE_EXISTS) return false;
    }
    std::string data = json::Write(SettingsToJson(s));
    data += '\n';
    std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size();
    ok = ok && FlushFileBuffers(h);
    CloseHandle(h);
    if (ok) ok = MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    if (!ok) DeleteFileW(tmp.c_str());
    return ok;
}
