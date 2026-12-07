#include "rules.h"

#include <cwctype>

#include "text.h"

namespace {

std::wstring Fold(std::wstring_view s)
{
    std::wstring out(s);
    for (auto& c : out) c = static_cast<wchar_t>(std::towlower(c));
    return out;
}

std::wstring_view StripTrailingDot(std::wstring_view s)
{
    while (!s.empty() && s.back() == L'.') s.remove_suffix(1);
    return s;
}

std::wstring_view FileName(std::wstring_view s)
{
    size_t p = s.find_last_of(L"\\/");
    return p == std::wstring_view::npos ? s : s.substr(p + 1);
}

// Greedy single-star backtracking: no exponential blow-up, O(pattern * text) worst case.
bool FoldedWildcard(std::wstring_view p, std::wstring_view t)
{
    size_t pi = 0, ti = 0, star = std::wstring_view::npos, mark = 0;
    while (ti < t.size()) {
        if (pi < p.size() && p[pi] == L'*') {
            star = pi++;
            mark = ti;
        } else if (pi < p.size() && (p[pi] == L'?' || p[pi] == t[ti])) {
            ++pi;
            ++ti;
        } else if (star != std::wstring_view::npos) {
            pi = star + 1;
            ti = ++mark;
        } else {
            return false;
        }
    }
    while (pi < p.size() && p[pi] == L'*') ++pi;
    return pi == p.size();
}

bool HostMatches(const std::wstring& pattern, const WebUrl& url)
{
    std::wstring p = Fold(StripTrailingDot(Trim(pattern)));
    if (p.empty()) return false;
    return p == Fold(StripTrailingDot(url.host));
}

bool UrlWildcardMatches(const std::wstring& pattern, const WebUrl& url)
{
    std::wstring p = Fold(Trim(pattern));
    if (p.empty()) return false;
    std::wstring full = Fold(url.full);
    std::wstring_view target = full;
    std::wstring schemeless;
    bool hasNormalized = false;
    if (p.find(L"://") == std::wstring::npos) {
        size_t s = target.find(L"://");
        if (s != std::wstring_view::npos) target.remove_prefix(s + 3);
        size_t authEnd = target.find_first_of(L"/?#");
        if (authEnd == std::wstring_view::npos || target[authEnd] != L'/') {
            schemeless.assign(target.substr(0, authEnd));
            schemeless += L'/';
            if (authEnd != std::wstring_view::npos) schemeless.append(target.substr(authEnd));
            hasNormalized = true;
        }
    }
    auto matches = [&](std::wstring_view t) {
        if (FoldedWildcard(p, t)) return true;
        return p.size() > 2 && p[0] == L'*' && p[1] == L'.' && FoldedWildcard(std::wstring_view(p).substr(2), t);
    };
    return matches(target) || (hasNormalized && matches(schemeless));
}

bool ContainsAny(std::wstring_view s, std::wstring_view chars)
{
    return s.find_first_of(chars) != std::wstring_view::npos;
}

bool HasSpace(std::wstring_view s)
{
    for (wchar_t c : s)
        if (std::iswspace(c)) return true;
    return false;
}

}

bool WildcardMatch(std::wstring_view pattern, std::wstring_view text)
{
    return FoldedWildcard(Fold(pattern), Fold(text));
}

std::wstring ValidateRule(const Rule& rule)
{
    if (!rule.HasConditions()) return L"Enable at least one condition.";

    if (rule.url) {
        std::wstring p = Trim(rule.url->pattern);
        if (p.empty()) return L"Enter a value for the URL condition.";
        if (rule.url->type == UrlMatchType::Host && (ContainsAny(p, L"/:") || HasSpace(p)))
            return L"An exact host must not contain '/', ':' or spaces.";
        if (rule.url->type == UrlMatchType::Regex) {
            try {
                std::wregex re(rule.url->pattern, std::regex::ECMAScript | std::regex::icase);
            } catch (const std::regex_error&) {
                return L"The regular expression is not valid.";
            }
        }
    }
    if (rule.app) {
        std::wstring a = Trim(*rule.app);
        if (a.empty()) return L"Enter an app name for the source app condition.";
        if (ContainsAny(a, L"\\/") || a.size() <= 4 || !IEquals(a.substr(a.size() - 4), L".exe"))
            return L"The app name must end in .exe and contain no path separators.";
    }
    if (rule.title && Trim(*rule.title).empty()) return L"Enter text for the window title condition.";
    return L"";
}

std::wstring SummarizeConditions(const Rule& rule)
{
    if (!rule.HasConditions()) return L"⚠ no conditions";
    std::wstring out;
    auto add = [&](const std::wstring& part) {
        if (!out.empty()) out += L" · ";
        out += part;
    };
    if (rule.url) {
        switch (rule.url->type) {
        case UrlMatchType::Host: add(L"host = " + rule.url->pattern); break;
        case UrlMatchType::Wildcard: add(L"url ~ " + rule.url->pattern); break;
        case UrlMatchType::Regex: add(L"url regex " + rule.url->pattern); break;
        }
    }
    if (rule.app) add(L"app = " + *rule.app);
    if (rule.title) add(L"title ∋ \"" + *rule.title + L"\"");
    return out;
}

RuleSet::RuleSet(std::vector<Rule> rules) : rules_(std::move(rules)), compiled_(rules_.size())
{
    for (size_t i = 0; i < rules_.size(); ++i) {
        const Rule& r = rules_[i];
        if (!r.url || r.url->type != UrlMatchType::Regex) continue;
        try {
            compiled_[i].regex = std::make_shared<std::wregex>(r.url->pattern, std::regex::ECMAScript | std::regex::icase);
        } catch (const std::exception&) {
            compiled_[i].invalid = true;
        }
    }
}

bool RuleSet::RuleMatches(size_t i, const WebUrl& url, const SourceContext& source) const
{
    const Rule& r = rules_[i];
    if (!r.HasConditions() || compiled_[i].invalid) return false;

    if (r.url) {
        bool ok = false;
        switch (r.url->type) {
        case UrlMatchType::Host: ok = HostMatches(r.url->pattern, url); break;
        case UrlMatchType::Wildcard: ok = UrlWildcardMatches(r.url->pattern, url); break;
        case UrlMatchType::Regex:
            try {
                ok = compiled_[i].regex && std::regex_search(url.full, *compiled_[i].regex);
            } catch (const std::exception&) {
                ok = false;
            }
            break;
        }
        if (!ok) return false;
    }
    if (r.app) {
        const std::wstring trimmed = Trim(*r.app);
        const std::wstring_view want = FileName(trimmed);
        if (want.empty() || source.exe.empty() || !IEquals(FileName(source.exe), want)) return false;
    }
    if (r.title) {
        if (r.title->empty() || source.title.empty() || !IContains(source.title, *r.title)) return false;
    }
    return true;
}

std::optional<size_t> RuleSet::Match(const WebUrl& url, const SourceContext& source) const
{
    for (size_t i = 0; i < rules_.size(); ++i)
        if (RuleMatches(i, url, source)) return i;
    return std::nullopt;
}

std::optional<size_t> MatchRules(const std::vector<Rule>& rules, const WebUrl& url, const SourceContext& source)
{
    return RuleSet(rules).Match(url, source);
}
