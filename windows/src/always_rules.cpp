#include "always_rules.h"

#include <cwctype>

#include "text.h"

namespace {

std::wstring Fold(std::wstring_view s)
{
    std::wstring out(s);
    for (auto& c : out) c = static_cast<wchar_t>(std::towlower(c));
    return out;
}

std::wstring EscapeAmp(std::wstring_view s)
{
    std::wstring out;
    for (wchar_t c : s) {
        out += c;
        if (c == L'&') out += L'&';
    }
    return out;
}

std::vector<std::wstring_view> Labels(std::wstring_view host)
{
    std::vector<std::wstring_view> out;
    size_t start = 0;
    while (true) {
        size_t dot = host.find(L'.', start);
        if (dot == std::wstring_view::npos) {
            out.push_back(host.substr(start));
            return out;
        }
        out.push_back(host.substr(start, dot - start));
        start = dot + 1;
    }
}

bool AllDigits(std::wstring_view s)
{
    if (s.empty()) return false;
    for (wchar_t c : s)
        if (c < L'0' || c > L'9') return false;
    return true;
}

bool IsIpv4(std::wstring_view host)
{
    for (auto label : Labels(host))
        if (!AllDigits(label)) return false;
    return true;
}

bool AppKnown(const SourceContext& s)
{
    std::wstring exe = Trim(s.exe);
    return exe.size() > 4 && IEquals(std::wstring_view(exe).substr(exe.size() - 4), L".exe");
}

bool ConditionsEqual(const Rule& a, const Rule& b)
{
    if (a.url.has_value() != b.url.has_value()) return false;
    if (a.url && (a.url->type != b.url->type || Fold(Trim(a.url->pattern)) != Fold(Trim(b.url->pattern)))) return false;
    if (a.app.has_value() != b.app.has_value()) return false;
    if (a.app && !IEquals(Trim(*a.app), Trim(*b.app))) return false;
    if (a.title.has_value() != b.title.has_value()) return false;
    if (a.title && !IEquals(Trim(*a.title), Trim(*b.title))) return false;
    return true;
}

bool UsesHost(AlwaysKind k)
{
    return k == AlwaysKind::Host || k == AlwaysKind::HostApp || k == AlwaysKind::HostWindow;
}

bool UsesSubdomains(AlwaysKind k)
{
    return k == AlwaysKind::Subdomains || k == AlwaysKind::SubdomainsApp || k == AlwaysKind::SubdomainsWindow;
}

bool UsesApp(AlwaysKind k)
{
    return k != AlwaysKind::Host && k != AlwaysKind::Subdomains;
}

bool UsesTitle(AlwaysKind k)
{
    return k == AlwaysKind::Window || k == AlwaysKind::WindowFirst || k == AlwaysKind::HostWindow || k == AlwaysKind::SubdomainsWindow;
}

std::vector<std::wstring> TitleSegments(const std::wstring& title)
{
    std::vector<std::wstring> out;
    size_t start = 0;
    while (true) {
        size_t at = title.find(L" - ", start);
        if (at == std::wstring::npos) {
            out.push_back(Trim(title.substr(start)));
            return out;
        }
        out.push_back(Trim(title.substr(start, at - start)));
        start = at + 3;
    }
}

}

std::wstring DefaultWindowTitle(AlwaysKind kind, const SourceContext& source)
{
    const std::wstring title = Trim(source.title);
    auto segments = TitleSegments(title);
    if (segments.size() < 3) return title;
    const std::wstring& pick = kind == AlwaysKind::WindowFirst ? segments[0] : segments[1];
    return pick.empty() ? title : pick;
}

std::optional<std::wstring> SubdomainPattern(std::wstring_view host)
{
    while (!host.empty() && host.back() == L'.') host.remove_suffix(1);
    if (host.empty() || host.front() == L'[' || IsIpv4(host)) return std::nullopt;
    auto labels = Labels(host);
    if (labels.size() < 3) return std::nullopt;
    for (auto l : labels)
        if (l.empty()) return std::nullopt;
    return L"*" + std::wstring(host.substr(labels[0].size()));
}

std::wstring TitlePreview(std::wstring_view title, size_t maxUnits)
{
    if (title.size() <= maxUnits) return std::wstring(title);
    size_t cut = maxUnits;
    if (cut > 0 && title[cut - 1] >= 0xD800 && title[cut - 1] <= 0xDBFF) --cut;
    return std::wstring(title.substr(0, cut)) + L"…";
}

std::vector<AlwaysOption> BuildAlwaysOptions(const WebUrl& url, const SourceContext& source)
{
    const bool hostUsable = !url.host.empty() && url.host.front() != L'[';
    const auto subPattern = hostUsable ? SubdomainPattern(url.host) : std::nullopt;
    const bool appKnown = AppKnown(source);
    const std::wstring title = DefaultWindowTitle(AlwaysKind::Window, source);
    const std::wstring firstTitle = DefaultWindowTitle(AlwaysKind::WindowFirst, source);
    const bool windowKnown = appKnown && !title.empty();
    const bool hasFirst = windowKnown && firstTitle != title;

    const std::wstring exe = appKnown ? EscapeAmp(Trim(source.exe)) : L"this app (unknown)";
    const std::wstring host = EscapeAmp(url.host);
    const std::wstring sub = subPattern ? EscapeAmp(*subPattern) : std::wstring();
    auto win = [&](const std::wstring& t, size_t maxUnits) {
        return L"window \"" + EscapeAmp(maxUnits ? TitlePreview(t, maxUnits) : t) + L"\"";
    };
    const std::wstring unknownWin = L"this window (unknown)";
    const std::wstring win30 = windowKnown ? win(title, 30) : unknownWin;
    const std::wstring winFirst30 = hasFirst ? win(firstTitle, 30) : std::wstring();
    const std::wstring win12 = windowKnown ? win(title, 12) : unknownWin;
    const std::wstring winFull = windowKnown ? win(title, 0) : unknownWin;
    const std::wstring winFirstFull = hasFirst ? win(firstTitle, 0) : std::wstring();

    auto make = [](AlwaysKind kind, wchar_t letter, std::wstring text, std::wstring full, bool enabled) {
        AlwaysOption o;
        o.kind = kind;
        o.letter = letter;
        if (full != text) o.fullText = std::move(full);
        o.text = std::move(text);
        o.enabled = enabled;
        o.needsTitle = UsesTitle(kind);
        return o;
    };

    std::vector<AlwaysOption> first, second;
    if (hostUsable) first.push_back(make(AlwaysKind::Host, L'D', L"Always for " + host, L"Always for " + host, true));
    if (subPattern) first.push_back(make(AlwaysKind::Subdomains, L'S', L"Always for " + sub, L"Always for " + sub, true));
    first.push_back(make(AlwaysKind::App, L'A', L"Always for " + exe, L"Always for " + exe, appKnown));
    first.push_back(make(AlwaysKind::Window, L'W', L"Always for " + win30, L"Always for " + winFull, windowKnown));
    if (hostUsable) second.push_back(make(AlwaysKind::HostApp, L'E', host + L" from " + exe, host + L" from " + exe, appKnown));
    if (subPattern) second.push_back(make(AlwaysKind::SubdomainsApp, L'R', sub + L" from " + exe, sub + L" from " + exe, appKnown));
    if (hostUsable) second.push_back(make(AlwaysKind::HostWindow, L'Q', host + L" in " + win12, host + L" in " + winFull, windowKnown));
    if (subPattern) second.push_back(make(AlwaysKind::SubdomainsWindow, L'F', sub + L" in " + win12, sub + L" in " + winFull, windowKnown));

    if (hasFirst) second.push_back(make(AlwaysKind::WindowFirst, L'T', L"Always for " + winFirst30, L"Always for " + winFirstFull, true));

    std::vector<AlwaysOption> out = std::move(first);
    if (!out.empty() && !second.empty()) out.push_back(AlwaysOption{});
    for (auto& o : second) out.push_back(std::move(o));
    return out;
}

Rule MakeAlwaysRule(AlwaysKind kind, const WebUrl& url, const SourceContext& source, std::wstring_view title)
{
    Rule r;
    if (UsesHost(kind)) r.url = UrlCondition{ UrlMatchType::Host, url.host };
    if (UsesSubdomains(kind)) {
        auto p = SubdomainPattern(url.host);
        r.url = UrlCondition{ UrlMatchType::Wildcard, p ? *p + L"/*" : std::wstring() };
    }
    if (UsesApp(kind)) r.app = Trim(source.exe);
    if (UsesTitle(kind)) {
        std::wstring t = Trim(title);
        if (t.empty()) t = DefaultWindowTitle(kind, source);
        r.title = std::move(t);
    }
    return r;
}

size_t UpsertRule(std::vector<Rule>& rules, const Rule& rule)
{
    for (size_t i = 0; i < rules.size(); ++i) {
        if (ConditionsEqual(rules[i], rule)) {
            rules[i].target = rule.target;
            return i;
        }
    }
    rules.insert(rules.begin(), rule);
    return 0;
}
