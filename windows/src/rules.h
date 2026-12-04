#pragma once
#include <memory>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

#include "url.h"

struct SourceContext {
    std::wstring exe;    // file name of the source process image; empty = unknown
    std::wstring title;  // source window title; empty = unknown
};

enum class UrlMatchType { Host, Wildcard, Regex };

struct UrlCondition {
    UrlMatchType type = UrlMatchType::Host;
    std::wstring pattern;
};

struct Rule {
    std::optional<UrlCondition> url;
    std::optional<std::wstring> app;
    std::optional<std::wstring> title;
    std::wstring target;  // any selection ID, including "discard"

    bool HasConditions() const { return url || app || title; }
};

// Case-insensitive glob: '*' matches any run (including '/'), '?' matches one character. Iterative.
bool WildcardMatch(std::wstring_view pattern, std::wstring_view text);

// Empty string when the rule is valid, otherwise the message for the editor's error label.
std::wstring ValidateRule(const Rule& rule);

// Example: host = github.com · app = slack.exe · title ∋ "Workspace A". "⚠ no conditions" when none.
std::wstring SummarizeConditions(const Rule& rule);

// Regexes are compiled once at construction.
class RuleSet {
public:
    RuleSet() = default;
    explicit RuleSet(std::vector<Rule> rules);

    const std::vector<Rule>& Rules() const { return rules_; }
    // True when the rule has a regex condition that failed to compile; such a rule never matches.
    bool IsInvalid(size_t index) const { return index < compiled_.size() && compiled_[index].invalid; }
    // Index of the first rule whose conditions all match.
    std::optional<size_t> Match(const WebUrl& url, const SourceContext& source) const;

private:
    struct Compiled {
        std::shared_ptr<std::wregex> regex;
        bool invalid = false;
    };
    bool RuleMatches(size_t i, const WebUrl& url, const SourceContext& source) const;

    std::vector<Rule> rules_;
    std::vector<Compiled> compiled_;
};

std::optional<size_t> MatchRules(const std::vector<Rule>& rules, const WebUrl& url, const SourceContext& source);
